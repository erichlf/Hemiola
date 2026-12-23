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
#include "Logger.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>

TEST ( LoggerTest, backtraceDumpsLast32Messages )
{
    const std::filesystem::path logPath
        = std::filesystem::temp_directory_path()
          / ( "hemiola_logger_test_" + std::to_string ( getpid() ) + ".log" );
    std::filesystem::remove ( logPath );

    {
        hemiola::Logger logger ( logPath.string(), 10 * 1024 * 1024, 3 );
        for ( int i = 1; i <= 40; ++i ) {
            LOG ( DEBUG, "backtrace test message #{}", i );
        }
        spdlog::dump_backtrace();
        spdlog::default_logger()->flush();
    }

    std::ifstream file ( logPath );
    std::ostringstream buffer;
    buffer << file.rdbuf();
    const std::string content = buffer.str();

    const std::string startMarker = "****************** Backtrace Start ******************";
    const std::string endMarker = "****************** Backtrace End ********************";
    const auto startPos = content.find ( startMarker );
    const auto endPos = content.find ( endMarker );
    ASSERT_NE ( startPos, std::string::npos );
    ASSERT_NE ( endPos, std::string::npos );
    ASSERT_LT ( startPos, endPos );

    const std::string block = content.substr ( startPos, endPos - startPos );
    std::size_t pos = 0;
    for ( int i = 9; i <= 40; ++i ) {
        const std::string message = "backtrace test message #" + std::to_string ( i ) + "\n";
        const auto found = block.find ( message, pos );
        EXPECT_NE ( found, std::string::npos ) << "missing " << message;
        if ( found != std::string::npos ) {
            pos = found + message.size();
        }
    }
    for ( int i = 1; i <= 8; ++i ) {
        const std::string message = "backtrace test message #" + std::to_string ( i ) + "\n";
        EXPECT_EQ ( block.find ( message ), std::string::npos ) << "unexpected " << message;
    }

    std::filesystem::remove ( logPath );
}
