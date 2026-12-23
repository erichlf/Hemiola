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
#pragma once

#include <linux/input.h>

#include <array>
#include <cstdint>

namespace hemiola
{
    /*!
     * @brief struct describing the current key press
     */
    struct KeyReport
    {
        /*!
         * @brief set the bit for a HID usage in the key report
         */
        void setKey ( const uint8_t scanHex )
        {
            m_Bitmap [scanHex >> 3] |= static_cast<uint8_t> ( 1u << ( scanHex & 7u ) );
            if ( scanHex >= 0xE0 && scanHex <= 0xE7 ) {
                m_Modifiers |= static_cast<uint8_t> ( 1u << ( scanHex - 0xE0 ) );
            }
        }

        /*!
         * @brief clear the bit for a HID usage in the key report
         */
        void unsetKey ( const uint8_t scanHex )
        {
            m_Bitmap [scanHex >> 3] &= static_cast<uint8_t> ( ~( 1u << ( scanHex & 7u ) ) );
            if ( scanHex >= 0xE0 && scanHex <= 0xE7 ) {
                m_Modifiers &= static_cast<uint8_t> ( ~( 1u << ( scanHex - 0xE0 ) ) );
            }
        }

        /*!
         * @brief check whether a HID usage is set in the key report
         */
        bool isKeySet ( const uint8_t scanHex ) const
        {
            return ( m_Bitmap [scanHex >> 3] & ( 1u << ( scanHex & 7u ) ) ) != 0;
        }

        /*!
         * @brief read the modifier byte
         */
        uint8_t modifiers() const { return m_Modifiers; }

        /*!
         * @brief read the 32 key bitmap bytes
         */
        const std::array<uint8_t, 32>& bytes() const { return m_Bitmap; }

        void setModifier ( const uint8_t scanHex )
        {
            m_Modifiers |= scanHex;
            for ( uint8_t bit = 0; bit < 8; ++bit ) {
                if ( ( scanHex & ( 1u << bit ) ) != 0 ) {
                    setKey ( static_cast<uint8_t> ( 0xE0 + bit ) );
                }
            }
        }

        void unsetModifier ( const uint8_t scanHex )
        {
            m_Modifiers &= static_cast<uint8_t> ( ~scanHex );
            for ( uint8_t bit = 0; bit < 8; ++bit ) {
                if ( ( scanHex & ( 1u << bit ) ) != 0 ) {
                    unsetKey ( static_cast<uint8_t> ( 0xE0 + bit ) );
                }
            }
        }

    private:
        // Modifier usages 0xE0-0xE7 appear in both fields; change them through the setters so the
        // two stay consistent.
        /*!
         * @modifier hex codes (bit 0 is L CTRL, bit 1 is L SHIFT, bit 2 is L ALT, bit 3 is L GUI,
         *                      bit 4 is R CTRL, bit 5 is R SHIFT, bit 6 is R ALT, and bit 7 is R
         *                      GUI).
         */
        uint8_t m_Modifiers {};
        /*!
         * @brief 256-bit NKRO bitmap covering HID usages 0x00 to 0xFF
         */
        std::array<uint8_t, 32> m_Bitmap {};
    };

    /*!
     * @brief comparison operator for KeyReport
     */
    inline bool operator== ( const KeyReport& lhs, const KeyReport& rhs )
    {
        return lhs.modifiers() == rhs.modifiers() && lhs.bytes() == rhs.bytes();
    }
}
