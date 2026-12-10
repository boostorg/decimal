// Copyright 2020-2023 Daniel Lemire
// Copyright 2023 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_FAST_FLOAT_COMPUTE_FLOAT64_HPP
#define BOOST_DECIMAL_DETAIL_FAST_FLOAT_COMPUTE_FLOAT64_HPP

#include <boost/decimal/detail/fast_float/significand_tables.hpp>
#include <boost/decimal/detail/config.hpp>
#include <boost/decimal/detail/bit_cast.hpp>
#include <boost/decimal/detail/big_uint.hpp>
#include <boost/decimal/detail/shrink_significand.hpp>
#include <boost/decimal/detail/countl.hpp>
#include "../int128.hpp"

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <cstdint>
#include <cfloat>
#include <cstring>
#include <cmath>
#endif

namespace boost {
namespace decimal {
namespace detail {
namespace fast_float {

BOOST_DECIMAL_INLINE_CONSTEXPR_VARIABLE double double_powers_of_ten[] = {
    1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
    1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22
};

constexpr auto umul128(const std::uint64_t x, const std::uint64_t y) noexcept
{
    return static_cast<int128::uint128_t>(x) * y;
}

// Round coefficient * 10^power once, including when the result is subnormal.
BOOST_DECIMAL_CXX20_CONSTEXPR auto exact_float64(const int128::uint128_t coefficient, const std::int64_t power,
                                                 const bool negative) noexcept -> double
{
    if (coefficient == 0U || power < -363)
    {
        return negative ? -0.0 : 0.0;
    }
    if (power > 308)
    {
        return negative ? -HUGE_VAL : HUGE_VAL;
    }

    big_uint value {coefficient};
    int binary_power {static_cast<int>(power)};
    bool sticky {};
    const int fives {binary_power < 0 ? -binary_power : binary_power};
    if (power < 0)
    {
        // Shift before dividing by 5^k to retain at least 54 quotient bits.
        // log2(5) < 7/3, so even the largest intermediate fits in 36 limbs.
        const int shift {55 + (7 * fives + 2) / 3 - value.bit_length()};
        if (shift > 0)
        {
            value.shift_left(shift);
            binary_power -= shift;
        }
    }
    int remaining {fives};
    constexpr std::uint32_t pow5_13 {UINT32_C(1220703125)};
    for (; remaining >= 13; remaining -= 13)
    {
        if (power < 0)
        {
            sticky = value.divide(pow5_13) != 0U || sticky;
        }
        else
        {
            value.multiply(pow5_13);
        }
    }
    std::uint32_t factor {1U};
    for (int i {}; i < remaining; ++i)
    {
        factor *= 5U;
    }
    if (power < 0)
    {
        sticky = value.divide(factor) != 0U || sticky;
    }
    else
    {
        value.multiply(factor);
    }

    // The normal significand has 53 bits; subnormals have a fixed quantum of 2^-1074.
    const int normal_shift {value.bit_length() - 53};
    const int subnormal_shift {-1074 - binary_power};
    const int shift {normal_shift > subnormal_shift ? normal_shift : subnormal_shift};
    binary_power += shift;
    std::uint64_t significand {};
    if (shift > 0)
    {
        sticky = value.shift_right(shift - 1) || sticky;
        const auto guarded {static_cast<std::uint64_t>(value.to_uint128())};
        significand = guarded >> 1U;
        if ((guarded & 1U) != 0U && (sticky || (significand & 1U) != 0U))
        {
            ++significand;
        }
    }
    else
    {
        value.shift_left(-shift);
        significand = static_cast<std::uint64_t>(value.to_uint128());
    }
    if (binary_power > 971)
    {
        return negative ? -HUGE_VAL : HUGE_VAL;
    }
    // Addition carries a rounded significand into the next binade, including infinity.
    const auto bits {significand + (static_cast<std::uint64_t>(binary_power + 1074) << 52U)};
    return bit_cast<double>(bits | (static_cast<std::uint64_t>(negative) << 63U));
}

BOOST_DECIMAL_CXX20_CONSTEXPR auto compute_float64(std::int64_t power, std::uint64_t i, bool negative, bool& success) noexcept -> double
{
    constexpr auto smallest_power = -325;
    constexpr auto largest_power = 308;

    success = true;

    // We start with a fast path
    // It was described in Clinger WD. 
    // How to read floating point numbers accurately.
    // ACM SIGPLAN Notices. 1990
#if (FLT_EVAL_METHOD != 1) && (FLT_EVAL_METHOD != 0)
    if (0 <= power && power <= 22 && i <= UINT64_C(9007199254740991))
#else
    if (-22 <= power && power <= 22 && i <= UINT64_C(9007199254740991))
#endif
    {
        // The general idea is as follows.
        // If 0 <= s < 2^53 and if 10^0 <= p <= 10^22 then
        // 1) Both s and p can be represented exactly as 64-bit floating-point
        // values
        // (binary64).
        // 2) Because s and p can be represented exactly as floating-point values,
        // then s * p
        // and s / p will produce correctly rounded values.
        
        auto d = static_cast<double>(i);
        
        if (power < 0) 
        {
            d = d / double_powers_of_ten[-power];
        } 
        else 
        {
            d = d * double_powers_of_ten[power];
        }
        
        if (negative) 
        {
            d = -d;
        }

        return d;
    }

    // When 22 < power && power <  22 + 16, we could
    // hope for another, secondary fast path.  It was
    // described by David M. Gay in  "Correctly rounded
    // binary-decimal and decimal-binary conversions." (1990)
    // If you need to compute i * 10^(22 + x) for x < 16,
    // first compute i * 10^x, if you know that result is exact
    // (e.g., when i * 10^x < 2^53),
    // then you can still proceed and do (i * 10^x) * 10^22.
    // Is this worth your time?
    // You need  22 < power *and* power <  22 + 16 *and* (i * 10^(x-22) < 2^53)
    // for this second fast path to work.
    // If you have 22 < power *and* power <  22 + 16, and then you
    // optimistically compute "i * 10^(x-22)", there is still a chance that you
    // have wasted your time if i * 10^(x-22) >= 2^53. It makes the use cases of
    // this optimization maybe less common than we would like. Source:
    // http://www.exploringbinary.com/fast-path-decimal-to-floating-point-conversion/
    // also used in RapidJSON: https://rapidjson.org/strtod_8h_source.html

    if (power < smallest_power || i == 0)
    {
        return exact_float64(i, power, negative);
    }
    else if (power > largest_power)
    {
        return negative ? -HUGE_VAL : HUGE_VAL;
    }

    const std::uint64_t factor_significand = significand_64[power - smallest_power];
    const std::int64_t exponent = (((152170 + 65536) * power) >> 16) + 1024 + 63;

    #ifdef BOOST_DECIMAL_HAS_STDBIT
    int leading_zeros = std::countl_zero(i);
    #else
    int leading_zeros = countl_zero(i);
    #endif

    const auto normalized {i << static_cast<unsigned>(leading_zeros)};
    const auto product {umul128(normalized, factor_significand)};
    auto high {product.high};
    auto low {product.low};

    // Refine the high word if the omitted part of the cached power could carry
    // into the bits used for rounding.
    if ((high & 0x1FFU) == 0x1FFU && low + normalized < low)
    {
        const auto extra {umul128(normalized, significand_128[power - smallest_power])};
        low += extra.high;
        high += static_cast<std::uint64_t>(low < extra.high);
    }

    // The final significand should be 53 bits with a leading 1
    // We shift it so that it occupies 54 bits with a leading 1
    const std::uint64_t upper_bit = high >> 63;
    std::uint64_t significand = high >> (upper_bit + 9);
    leading_zeros += static_cast<int>(1 ^ upper_bit);

    // A truncated product on a midpoint (or just below it with a possible
    // carry) needs the original coefficient to distinguish a tie from a round-up.
    const auto half {UINT64_C(1) << (upper_bit + 9)};
    const auto remainder {high & (2 * half - 1)};
    if ((remainder == half && low == 0U) || (remainder == half - 1 && low + normalized < low))
    {
        return exact_float64(i, power, negative);
    }

    significand += significand & 1;
    significand >>= 1;

    // Here the significand < (1<<53), unless there is an overflow
    if (significand >= (UINT64_C(1) << 53))
    {
        significand = (UINT64_C(1) << 52);
        leading_zeros--;
    }

    significand &= ~(UINT64_C(1) << 52);
    const auto real_exponent = static_cast<std::uint64_t>(exponent - leading_zeros);

    // Subnormals need a different rounding position.
    if (BOOST_DECIMAL_UNLIKELY((real_exponent < 1) || (real_exponent > 2046)))
    {
        return exact_float64(i, power, negative);
    }

    significand |= real_exponent << 52;
    significand |= ((static_cast<std::uint64_t>(negative) << 63));

    return bit_cast<double>(significand);
}

BOOST_DECIMAL_CXX20_CONSTEXPR auto compute_float64(const std::int64_t power, const int128::uint128_t coefficient,
                                                   const bool negative, bool& success) noexcept -> double
{
    if (coefficient.high == 0U)
    {
        return compute_float64(power, coefficient.low, negative, success);
    }

    // The two adjacent shortened coefficients bound the input. When both round to
    // the same double, the omitted digits cannot affect the result.
    auto short_power {power};
    const auto lower {shrink_significand<std::uint64_t>(coefficient, short_power)};
    const auto lo {compute_float64(short_power, lower, negative, success)};
    const auto hi {compute_float64(short_power, lower + 1U, negative, success)};
    return bit_cast<std::uint64_t>(lo) == bit_cast<std::uint64_t>(hi) ? lo : exact_float64(coefficient, power, negative);
}

} // namespace fast_float
} // namespace detail
} // namespace decimal
} // namespace boost

#endif // BOOST_DECIMAL_DETAIL_FAST_FLOAT_COMPUTE_FLOAT64_HPP
