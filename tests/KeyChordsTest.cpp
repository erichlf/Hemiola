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
#include "KeyChords.h"
#include "KeyTable.h"
#include "TempConfig.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <memory>
#include <string>

class KeyChordsTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_KeyTable = std::make_shared<hemiola::KeyTable>();
        m_KeyChords = std::make_shared<hemiola::KeyChords> ( m_KeyTable );
        m_KeyChords->buildMap();
    }

    std::shared_ptr<hemiola::KeyTable> m_KeyTable;
    std::shared_ptr<hemiola::KeyChords> m_KeyChords;
};

TEST_F ( KeyChordsTest, pastEntryNameResolvesToComma )
{
    EXPECT_EQ ( m_KeyChords->getWord ( "bg," ), "began" );
    EXPECT_EQ ( m_KeyChords->getWord ( "bg" ), "begin" );
    EXPECT_EQ ( m_KeyChords->getWord ( "bg+past" ), "began" );
}

TEST_F ( KeyChordsTest, pluralEntryNameIsCaseInsensitive )
{
    EXPECT_EQ ( m_KeyChords->getWord ( "do;" ), "does" );
    EXPECT_EQ ( m_KeyChords->getWord ( "do+plural" ), "does" );
    EXPECT_EQ ( m_KeyChords->getWord ( "do+PLURAL" ), "does" );
}

TEST_F ( KeyChordsTest, multipleSeparatorsKeepFinalSegment )
{
    EXPECT_EQ ( m_KeyChords->getWord ( "bg+past+dup" ), "bg+past+dup" );
}

TEST_F ( KeyChordsTest, unknownSegmentIsSkipped )
{
    EXPECT_EQ ( m_KeyChords->getWord ( "bg+foo" ), "begin" );
}

TEST_F ( KeyChordsTest, specialNameMapsConfiguredKeys )
{
    EXPECT_EQ ( m_KeyChords->specialName ( KEY_COMMA ), "past" );
    EXPECT_EQ ( m_KeyChords->specialName ( KEY_EQUAL ), "dup" );
    EXPECT_EQ ( m_KeyChords->specialName ( KEY_SEMICOLON ), "plural" );
    EXPECT_TRUE ( m_KeyChords->specialName ( KEY_A ).empty() );
}

TEST ( KeyChordsFallbackTest, defaultSpecialsUseKeyCodes )
{
    TempConfig config { "chords:\n  ab: \"ab+past\"\n" };
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    hemiola::KeyChords chords { keyTable };
    chords.buildMap();

    EXPECT_EQ ( chords.specialName ( KEY_EQUAL ), "dup" );
    EXPECT_EQ ( chords.specialName ( KEY_SEMICOLON ), "plural" );
    EXPECT_EQ ( chords.specialName ( KEY_COMMA ), "past" );
    EXPECT_TRUE ( chords.specialName ( KEY_A ).empty() );
    EXPECT_EQ ( chords.getWord ( "ab," ), "ab" );
    EXPECT_EQ ( chords.getWord ( "ab+past" ), "ab" );
}

TEST ( KeyChordsSharedSpecialTest, sharedKeyKeepsConfiguredNamesDistinct )
{
    TempConfig config {
        "dup: \",\"\npast: \",\"\nchords:\n  begin: bg\n  began: \"bg+past\"\n  begdup: "
        "\"bg+dup\"\n"
    };
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    hemiola::KeyChords chords { keyTable };
    chords.buildMap();

    EXPECT_EQ ( chords.getWord ( "bg+past" ), "began" );
    EXPECT_EQ ( chords.getWord ( "bg+dup" ), "begdup" );
}

TEST_F ( KeyChordsTest, loadsSettingsFromRelativeFallback )
{
    struct RestoreCwd
    {
        std::filesystem::path original { std::filesystem::current_path() };
        ~RestoreCwd() { std::filesystem::current_path ( original ); }
    } restore;

    std::filesystem::current_path ( HEMIOLA_SOURCE_DIR );

    auto keyTable = std::make_shared<hemiola::KeyTable>();
    hemiola::KeyChords chords ( keyTable );
    chords.buildMap();

    EXPECT_EQ ( chords.getWord ( "hem" ), "hemiola" );
}
