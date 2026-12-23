/*
  MIT License
  Copyright (c) 2021-2022 Erich L Foster
  Permission is hereby granted, free of charge, to any person obtaining a copy
  of this software and associated documentation files (the "Software"), to deal
  in the Software without restriction, including without limitation the rights
  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
  copies of the Software, and to permit persons to whom the Software is
  furnished to do so, subject to the following conditions:
  The above copyright notice and this permission notice shall be included in all
  copies or substantial portions of the Software.
  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
  SOFTWARE.
*/
#include "Dashboard.h"

#include "DashboardInternal.h"
#include "InternalHelpers.h"
#include "KeyChords.h"
#include "Logger.h"
#include "Settings.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <yaml-cpp/yaml.h>

#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
    std::string hexEncode ( const std::string& bytes )
    {
        static constexpr char digits [] = "0123456789abcdef";
        std::string out;
        out.reserve ( bytes.size() * 2 );
        for ( const auto c : bytes ) {
            const auto uc = static_cast<unsigned char> ( c );
            out.push_back ( digits [uc >> 4] );
            out.push_back ( digits [uc & 0x0f] );
        }
        return out;
    }

    void appendLengthPrefixed ( std::string& out, const std::string& bytes )
    {
        const auto length = static_cast<std::uint64_t> ( bytes.size() );
        for ( int shift = 56; shift >= 0; shift -= 8 ) {
            out.push_back ( static_cast<char> ( ( length >> shift ) & 0xffu ) );
        }
        out += bytes;
    }

    bool readFileBytes ( const std::string& path, std::string& bytes )
    {
        std::ifstream in ( path, std::ios::binary );
        if ( !in ) {
            return false;
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        if ( in.bad() ) {
            return false;
        }
        bytes = buffer.str();
        return true;
    }

    int writeAll ( int fd, const std::string& contents )
    {
        const char* data = contents.data();
        std::size_t remaining = contents.size();
        while ( remaining > 0 ) {
            const auto written = ::write ( fd, data, remaining );
            if ( written < 0 ) {
                if ( errno == EINTR ) {
                    continue;
                }
                return -1;
            }
            data += written;
            remaining -= static_cast<std::size_t> ( written );
        }
        return 0;
    }
}  // namespace

hemiola::dashboard::Dashboard::Dashboard ( std::shared_ptr<KeyTable> keyTable,
                                           PathProvider pathProvider )
    : m_KeyTable ( std::move ( keyTable ) )
    , m_PathProvider ( std::move ( pathProvider ) )
{
    if ( !m_PathProvider ) {
        m_PathProvider = [] {
            return SettingsPaths { hemiola::settings::path(), hemiola::settings::savePath() };
        };
    }
}

hemiola::dashboard::SettingsPaths hemiola::dashboard::Dashboard::resolvePaths() const
{
    return m_PathProvider();
}

hemiola::dashboard::Dashboard::LoadedPage hemiola::dashboard::Dashboard::loadPage()
{
    LoadedPage page;
    const auto paths = resolvePaths();
    page.effectivePath = paths.effectivePath;
    page.targetPath = paths.targetPath;

    if ( !readFileBytes ( page.effectivePath, page.effectiveBytes ) ) {
        page.error = "Unable to read effective settings file " + page.effectivePath;
        return page;
    }

    YAML::Node node;
    try {
        node = YAML::Load ( page.effectiveBytes );
    } catch ( const std::exception& exc ) {
        page.error = "Invalid YAML in " + page.effectivePath + ": " + exc.what();
        return page;
    }
    if ( !node || !node.IsMap() ) {
        page.error = "Effective settings file " + page.effectivePath + " is not a YAML map";
        return page;
    }

    const auto logNode = node ["log_level"];
    if ( logNode && logNode.IsScalar() ) {
        page.form.logLevel = logNode.as<std::string>();
    } else {
        page.form.logLevel = kDefaultLogLevel;
    }

    const auto thresholdNode = node ["chord_threshold_ms"];
    page.form.threshold = std::to_string ( kDefaultChordThreshold.count() );
    if ( thresholdNode && thresholdNode.IsScalar() ) {
        const auto raw = thresholdNode.as<std::string>();
        if ( const auto parsed = parseChordThresholdMs ( raw ) ) {
            page.form.threshold = std::to_string ( parsed->count() );
        }
    }

    std::array<std::string, 3> specialValues;
    for ( std::size_t i = 0; i < kSpecialDefinitions.size(); ++i ) {
        specialValues [i] = kSpecialDefinitions [i].defaultMarker;
        const auto specialNode = node [kSpecialDefinitions [i].name];
        if ( specialNode && specialNode.IsScalar() ) {
            specialValues [i] = specialNode.as<std::string>();
        }
    }
    page.form.dup = specialValues [0];
    page.form.plural = specialValues [1];
    page.form.past = specialValues [2];

    const auto chordsNode = node ["chords"];
    if ( chordsNode ) {
        if ( !chordsNode.IsMap() ) {
            page.error = "Invalid chords in " + page.effectivePath + ": expected a map";
            return page;
        }
        for ( auto it = chordsNode.begin(); it != chordsNode.end(); ++it ) {
            const auto key = it->first;
            const auto value = it->second;
            if ( !key.IsScalar() || !value.IsScalar() ) {
                page.error
                    = "Invalid chords in " + page.effectivePath
                      + ": nested or non-scalar chord entries are not supported";
                return page;
            }
            try {
                page.form.chords.push_back ( { key.as<std::string>(), value.as<std::string>() } );
            } catch ( const std::exception& exc ) {
                page.error = "Invalid chords in " + page.effectivePath + ": " + exc.what();
                return page;
            }
        }
    }

    for ( auto it = node.begin(); it != node.end(); ++it ) {
        if ( !it->first.IsScalar() ) {
            continue;
        }
        const auto key = it->first.as<std::string>();
        if ( isKnownSettingKey ( key ) ) {
            continue;
        }
        UnknownSetting unknown;
        unknown.key = key;
        unknown.renderedValue = yamlScalarOrDump ( it->second );
        page.unknownKeys.push_back ( std::move ( unknown ) );
    }

    const auto token = makeToken ( page.effectiveBytes, page.targetPath );
    if ( !token ) {
        page.error = "Unable to read the save target state " + page.targetPath;
        return page;
    }
    page.token = *token;
    page.ok = true;
    return page;
}

std::optional<std::string> hemiola::dashboard::Dashboard::makeToken (
    const std::string& effectiveBytes,
    const std::string& targetPath ) const
{
    std::string snapshot;
    appendLengthPrefixed ( snapshot, "hemiola-settings-v1" );
    appendLengthPrefixed ( snapshot, effectiveBytes );
    const bool targetExists = hemiola::detail::fileExists ( targetPath );
    snapshot.push_back ( targetExists ? '\x01' : '\x00' );
    if ( targetExists ) {
        std::string targetBytes;
        if ( !readFileBytes ( targetPath, targetBytes ) ) {
            return std::nullopt;
        }
        appendLengthPrefixed ( snapshot, targetBytes );
    }
    return hexEncode ( snapshot );
}

std::optional<hemiola::dashboard::Dashboard::DiskSnapshot>
    hemiola::dashboard::Dashboard::currentDiskSnapshot() const
{
    DiskSnapshot snapshot;
    const auto paths = resolvePaths();
    snapshot.targetPath = paths.targetPath;
    if ( !readFileBytes ( paths.effectivePath, snapshot.effectiveBytes ) ) {
        return std::nullopt;
    }
    const auto token = makeToken ( snapshot.effectiveBytes, snapshot.targetPath );
    if ( !token ) {
        return std::nullopt;
    }
    snapshot.token = *token;
    return snapshot;
}

hemiola::dashboard::Dashboard::SaveOutcome
    hemiola::dashboard::Dashboard::saveAtomically ( const std::string& targetPath,
                                                    const std::string& contents,
                                                    const std::string& expectedToken,
                                                    std::string& error ) const
{
    const auto path = std::filesystem::path ( targetPath );
    const auto directory = path.parent_path();
    if ( directory.empty() ) {
        error = "Save directory is missing: " + targetPath;
        return SaveOutcome::Error;
    }
    std::error_code ec;
    if ( !std::filesystem::is_directory ( directory, ec ) ) {
        error = "Save directory is missing: " + directory.string();
        return SaveOutcome::Error;
    }

    const int dirFd = ::open ( directory.c_str(), O_RDONLY | O_DIRECTORY );
    if ( dirFd < 0 ) {
        error = "Cannot open save directory " + directory.string() + ": "
                + std::strerror ( errno );
        return SaveOutcome::Error;
    }

    const auto base = path.filename().string().empty() ? std::string ( "settings.yml" )
                                                       : path.filename().string();
    const auto pid = static_cast<long long> ( ::getpid() );
    std::string tempPath;
    int fd = -1;
    for ( int attempt = 0; attempt < 100 && fd < 0; ++attempt ) {
        static std::atomic<unsigned long> sequence { 0 };
        const auto seq = sequence.fetch_add ( 1, std::memory_order_relaxed );
        tempPath
            = ( directory
                / ( "." + base + ".tmp." + std::to_string ( pid ) + "." + std::to_string ( seq ) ) )
                  .string();
        fd = ::open ( tempPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_TRUNC, 0660 );
    }
    if ( fd < 0 ) {
        error = "Cannot write to save directory " + directory.string() + ": "
                + std::strerror ( errno );
        ::close ( dirFd );
        return SaveOutcome::Error;
    }

    auto fail = [&] ( const std::string& reason ) {
        error = "Failed to write " + targetPath + " in " + directory.string() + ": " + reason;
        if ( fd >= 0 ) {
            ::close ( fd );
            fd = -1;
        }
        ::unlink ( tempPath.c_str() );
        ::close ( dirFd );
        return SaveOutcome::Error;
    };

    if ( ::fchmod ( fd, 0660 ) != 0 ) {
        return fail ( std::strerror ( errno ) );
    }
    if ( writeAll ( fd, contents ) != 0 ) {
        return fail ( std::strerror ( errno ) );
    }
    if ( ::fsync ( fd ) != 0 ) {
        return fail ( std::strerror ( errno ) );
    }
    if ( ::close ( fd ) != 0 ) {
        const auto reason = std::strerror ( errno );
        fd = -1;
        return fail ( reason );
    }
    fd = -1;

    // Recheck the expected snapshot immediately before the rename so a hand edit or
    // another tab save that lands after the initial token check is not overwritten.
    const auto latest = currentDiskSnapshot();
    if ( !latest || latest->targetPath != targetPath || latest->token != expectedToken ) {
        ::unlink ( tempPath.c_str() );
        ::close ( dirFd );
        error = "Settings changed on disk. Reload the page before saving.";
        return SaveOutcome::Stale;
    }
    if ( ::rename ( tempPath.c_str(), targetPath.c_str() ) != 0 ) {
        return fail ( std::strerror ( errno ) );
    }
    if ( ::fsync ( dirFd ) != 0 ) {
        const auto reason = std::strerror ( errno );
        ::close ( dirFd );
        error = "Failed to write " + targetPath + " in " + directory.string() + ": " + reason;
        return SaveOutcome::Error;
    }
    if ( ::close ( dirFd ) != 0 ) {
        error = "Failed to write " + targetPath + " in " + directory.string() + ": "
                + std::strerror ( errno );
        return SaveOutcome::Error;
    }
    return SaveOutcome::Saved;
}

hemiola::dashboard::Response hemiola::dashboard::Dashboard::handleGet()
{
    std::lock_guard<std::mutex> lock { m_Mutex };
    const auto page = loadPage();
    if ( !page.ok ) {
        Response response;
        response.status = 500;
        response.body = buildResultPage ( "Hemiola Settings Error", {}, page.error );
        return response;
    }
    Response response;
    response.body = buildPage ( page.form,
                                page.unknownKeys,
                                page.token,
                                page.effectivePath,
                                page.targetPath );
    return response;
}

hemiola::dashboard::Response hemiola::dashboard::Dashboard::handlePost (
    const std::string& formBody )
{
    std::lock_guard<std::mutex> lock { m_Mutex };
    const auto parsed = parseFormFields ( formBody );
    if ( !parsed.rowsComplete ) {
        Response response;
        response.status = 400;
        response.body
            = buildResultPage ( "Invalid Submission",
                                {},
                                "Chord row fields are incomplete. Reload the page and retry." );
        return response;
    }

    // Version token check before any validation or write.
    const auto current = currentDiskSnapshot();
    if ( !current || parsed.token != current->token ) {
        Response response;
        response.status = 409;
        response.body
            = buildResultPage ( "Settings Changed",
                                {},
                                "Settings changed on disk. Reload the page before saving." );
        LOG ( WARN, "Settings save refused: stale version token" );
        return response;
    }

    YAML::Node effectiveNode;
    try {
        effectiveNode = YAML::Load ( current->effectiveBytes );
    } catch ( const std::exception& exc ) {
        Response response;
        response.status = 409;
        response.body
            = buildResultPage ( "Settings Changed",
                                {},
                                "Settings cannot be parsed. Reload the page before saving." );
        LOG ( WARN, "Settings save refused: invalid effective settings: {}", exc.what() );
        return response;
    }

    const auto validation = validateForm ( parsed, m_KeyTable );
    if ( !validation.errors.empty() ) {
        std::ostringstream message;
        for ( const auto& error : validation.errors ) {
            message << error << "\n";
        }
        Response response;
        response.status = 400;
        response.body = buildResultPage ( "Invalid Settings", validation.warnings, message.str() );
        LOG ( WARN, "Settings validation refused: {}", validation.errors.front() );
        return response;
    }

    auto warnings = validation.warnings;
    const auto loadedLogNode
        = effectiveNode && effectiveNode.IsMap() ? effectiveNode ["log_level"] : YAML::Node {};
    std::string loadedLog = kDefaultLogLevel;
    if ( loadedLogNode && loadedLogNode.IsScalar() ) {
        loadedLog = normalizeLogLevel ( loadedLogNode.as<std::string>() );
    }
    if ( validation.logLevel != loadedLog ) {
        warnings.push_back (
            "log_level changed; it takes effect only after a hemiola restart. Run: "
            "sudo systemctl restart hemiola.service" );
    }

    const auto contents = writeSettingsFile ( parsed.form, effectiveNode );
    std::string saveError;
    const auto outcome
        = saveAtomically ( current->targetPath, contents, current->token, saveError );
    if ( outcome == SaveOutcome::Stale ) {
        Response response;
        response.status = 409;
        response.body = buildResultPage ( "Settings Changed", warnings, saveError );
        LOG ( WARN, "Settings save refused: stale version token at commit" );
        return response;
    }
    if ( outcome != SaveOutcome::Saved ) {
        Response response;
        response.status = 500;
        response.body = buildResultPage ( "Settings Save Failed", warnings, saveError );
        LOG ( ERROR, "Settings save failed: {}", saveError );
        return response;
    }

    Response response;
    response.body = buildResultPage ( "Settings Saved",
                                      warnings,
                                      "Saved settings to " + current->targetPath );
    LOG ( INFO, "Saved settings to {}", current->targetPath );
    return response;
}
