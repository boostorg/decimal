// Copyright 2026 Pavel P
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_BIG_UINT_HPP
#define BOOST_DECIMAL_DETAIL_BIG_UINT_HPP

#include <boost/decimal/detail/countl.hpp>
#include <boost/decimal/detail/int128.hpp>

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <cstdint>
#endif

namespace boost {
namespace decimal {
namespace detail {

// Fixed storage for the exact decimal/binary conversion paths.
struct big_uint
{
    std::uint32_t limbs[36] {};
    int size {};

    explicit constexpr big_uint(const std::uint64_t value) noexcept
        : limbs {static_cast<std::uint32_t>(value), static_cast<std::uint32_t>(value >> 32U)},
          size {(value >> 32U) != 0U ? 2 : 1}
    {
    }

    explicit constexpr big_uint(const int128::uint128_t value) noexcept
        : limbs {static_cast<std::uint32_t>(value.low), static_cast<std::uint32_t>(value.low >> 32U),
                 static_cast<std::uint32_t>(value.high), static_cast<std::uint32_t>(value.high >> 32U)},
          size {4}
    {
        while (size > 1 && limbs[size - 1] == 0U)
        {
            --size;
        }
    }

    constexpr auto bit_length() const noexcept -> int
    {
        return 32 * size - countl_zero(limbs[size - 1]);
    }

    constexpr auto multiply(const std::uint32_t factor) noexcept -> void
    {
        std::uint64_t carry {};
        for (int i {}; i < size; ++i)
        {
            const auto product {std::uint64_t {limbs[i]} * factor + carry};
            limbs[i] = static_cast<std::uint32_t>(product);
            carry = product >> 32U;
        }
        if (carry != 0U)
        {
            limbs[size++] = static_cast<std::uint32_t>(carry);
        }
    }

    // Returns the remainder
    constexpr auto divide(const std::uint32_t divisor) noexcept -> std::uint32_t
    {
        std::uint64_t remainder {};
        for (int i {size - 1}; i >= 0; --i)
        {
            const auto current {(remainder << 32U) | limbs[i]};
            limbs[i] = static_cast<std::uint32_t>(current / divisor);
            remainder = current % divisor;
        }
        while (size > 1 && limbs[size - 1] == 0U)
        {
            --size;
        }
        return static_cast<std::uint32_t>(remainder);
    }

    constexpr auto shift_left(const int bits) noexcept -> void
    {
        const auto words {bits / 32};
        const auto rest {bits % 32};
        for (int i {size - 1}; i >= 0; --i)
        {
            limbs[i + words] = limbs[i];
        }
        for (int i {}; i < words; ++i)
        {
            limbs[i] = 0U;
        }
        size += words;
        if (rest != 0)
        {
            std::uint32_t carry {};
            for (int i {words}; i < size; ++i)
            {
                const auto shifted {limbs[i] >> (32 - rest)};
                limbs[i] = (limbs[i] << rest) | carry;
                carry = shifted;
            }
            if (carry != 0U)
            {
                limbs[size++] = carry;
            }
        }
    }

    // Returns whether any of the bits shifted out was set
    constexpr auto shift_right(const int bits) noexcept -> bool
    {
        const auto words {bits / 32};
        const auto rest {bits % 32};
        bool lost {};
        for (int i {}; i < words && i < size; ++i)
        {
            lost = lost || limbs[i] != 0U;
        }
        if (words >= size)
        {
            limbs[0] = 0U;
            size = 1;
            return lost;
        }
        if (rest != 0)
        {
            lost = lost || (limbs[words] << (32 - rest)) != 0U;
        }
        for (int i {words}; i < size; ++i)
        {
            const auto next {i + 1 < size ? limbs[i + 1] : 0U};
            limbs[i - words] = rest == 0 ? limbs[i] : (limbs[i] >> rest) | (next << (32 - rest));
        }
        size -= words;
        while (size > 1 && limbs[size - 1] == 0U)
        {
            --size;
        }
        return lost;
    }

    constexpr auto to_uint128() const noexcept -> int128::uint128_t
    {
        int128::uint128_t result {};
        for (int i {size - 1}; i >= 0; --i)
        {
            result = (result << 32U) | limbs[i];
        }
        return result;
    }
};

} // namespace detail
} // namespace decimal
} // namespace boost

#endif // BOOST_DECIMAL_DETAIL_BIG_UINT_HPP
