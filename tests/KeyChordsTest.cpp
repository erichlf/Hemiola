#include "KeyChords.h"
#include "KeyTable.h"

#include <gtest/gtest.h>

#include <memory>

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
