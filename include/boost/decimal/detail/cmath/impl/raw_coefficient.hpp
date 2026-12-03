// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_CMATH_IMPL_RAW_COEFFICIENT_HPP
#define BOOST_DECIMAL_DETAIL_CMATH_IMPL_RAW_COEFFICIENT_HPP

#include <boost/decimal/bid_conversion.hpp>
#include <boost/decimal/detail/config.hpp>
#include <boost/decimal/detail/int128.hpp>

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <cstdint>
#endif

namespace boost {
namespace decimal {
namespace detail {

// Only the raw bits of an IEEE type can store a coefficient above 10^p - 1, with p + 1 digits, which frexp10 rounds to
// p digits. Where that rounding is inexact, as the coefficient does not end in 0, these give the coefficient in sig and
// its exponent in e. Else they return false and do not change sig and e.
constexpr auto raw_coefficient(const decimal32_t x, boost::int128::uint128_t& sig, int& e) noexcept -> bool
{
    const auto bits {to_bid_d32(x)};
    if ((bits & d32_inf_mask) == d32_inf_mask || (bits & d32_comb_11_mask) != d32_comb_11_mask)
    {
        return false;
    }
    const std::uint32_t coefficient {UINT32_C(0x800000) | (bits & d32_11_significand_mask)};
    if (coefficient <= d32_max_significand_value || coefficient % 10U == 0U)
    {
        return false;
    }
    sig = coefficient;
    e = static_cast<int>((bits & d32_11_exp_mask) >> d32_11_exp_shift) - static_cast<int>(bias_v<decimal32_t>);
    return true;
}

constexpr auto raw_coefficient(const decimal64_t x, boost::int128::uint128_t& sig, int& e) noexcept -> bool
{
    const auto bits {to_bid_d64(x)};
    if ((bits & d64_inf_mask) == d64_inf_mask || (bits & d64_combination_field_mask) != d64_combination_field_mask)
    {
        return false;
    }
    const std::uint64_t coefficient {UINT64_C(0x20000000000000) | (bits & d64_11_significand_mask)};
    if (coefficient <= d64_max_significand_value || coefficient % 10U == 0U)
    {
        return false;
    }
    sig = coefficient;
    e = static_cast<int>((bits & d64_11_exp_mask) >> d64_11_exp_shift) - static_cast<int>(bias_v<decimal64_t>);
    return true;
}

// decimal128_t stores such a coefficient in both forms: the other form holds 113 bits, and 2^113 - 1 is above 10^34 - 1
constexpr auto raw_coefficient(const decimal128_t x, boost::int128::uint128_t& sig, int& e) noexcept -> bool
{
    const auto bits {to_bid_d128(x)};
    if ((bits.high & d128_inf_mask.high) == d128_inf_mask.high)
    {
        return false;
    }
    const bool comb_11 {(bits.high & d128_combination_field_mask) == d128_combination_field_mask};
    constexpr boost::int128::uint128_t implied_bit {UINT64_C(0x2000000000000), 0};
    const auto coefficient {comb_11 ? (implied_bit | (bits & d128_11_significand_mask)) : (bits & d128_not_11_significand_mask)};
    if (coefficient <= d128_max_significand_value || coefficient % 10U == 0U)
    {
        return false;
    }
    const auto biased_exp {comb_11 ? ((bits.high & d128_11_exp_mask) >> d128_11_exp_high_word_shift)
                                   : ((bits.high & d128_not_11_exp_mask) >> d128_not_11_exp_high_word_shift)};
    sig = coefficient;
    e = static_cast<int>(biased_exp) - static_cast<int>(bias_v<decimal128_t>);
    return true;
}

// The fast types store a canonical coefficient
template <typename T>
constexpr auto raw_coefficient(const T&, boost::int128::uint128_t&, int&) noexcept -> bool
{
    return false;
}

// Whether raw_coefficient gives a coefficient for x, a cheap test for the hot paths: the remainder by 10 runs only for a
// coefficient above 10^p - 1
constexpr auto raw_inexact(const decimal32_t x) noexcept -> bool
{
    const auto bits {to_bid_d32(x)};
    const std::uint32_t coefficient {UINT32_C(0x800000) | (bits & d32_11_significand_mask)};
    return (bits & d32_comb_11_mask) == d32_comb_11_mask && (bits & d32_inf_mask) != d32_inf_mask &&
           coefficient > d32_max_significand_value && coefficient % 10U != 0U;
}

constexpr auto raw_inexact(const decimal64_t x) noexcept -> bool
{
    const auto bits {to_bid_d64(x)};
    const std::uint64_t coefficient {UINT64_C(0x20000000000000) | (bits & d64_11_significand_mask)};
    return (bits & d64_combination_field_mask) == d64_combination_field_mask && (bits & d64_inf_mask) != d64_inf_mask &&
           coefficient > d64_max_significand_value && coefficient % 10U != 0U;
}

// In the other form, a coefficient with a high word below that of 10^34 - 1 is canonical, which one compare tells
constexpr auto raw_inexact(const decimal128_t x) noexcept -> bool
{
    const auto high {to_bid_d128(x).high};
    if ((high & d128_combination_field_mask) != d128_combination_field_mask && (high & d128_not_11_significand_mask.high) < d128_max_significand_value.high)
    {
        return false;
    }
    boost::int128::uint128_t sig {};
    int e {};
    return raw_coefficient(x, sig, e);
}

template <typename T>
constexpr auto raw_inexact(const T&) noexcept -> bool
{
    return false;
}

} // namespace detail
} // namespace decimal
} // namespace boost

#endif // BOOST_DECIMAL_DETAIL_CMATH_IMPL_RAW_COEFFICIENT_HPP
