#pragma once

#include <type_traits>

namespace hemiola::detail
{
    template <typename T>
    T overrunDelta ( T current, T previous )
    {
        static_assert ( std::is_unsigned<T>::value, "overrun counters are unsigned" );
        return static_cast<T> ( current - previous );
    }
}
