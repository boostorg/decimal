// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_CMATH_IMPL_ASINH_IMPL_HPP
#define BOOST_DECIMAL_DETAIL_CMATH_IMPL_ASINH_IMPL_HPP

// ln(x + sqrt(x^2 +- 1)) in fixed point, for asinh and acosh

#include <boost/decimal/fwd.hpp>
#include <boost/decimal/detail/config.hpp>
#include <boost/decimal/detail/int128.hpp>
#include <boost/decimal/detail/countl.hpp>
#include <boost/decimal/detail/power_tables.hpp>
#include <boost/decimal/detail/cmath/impl/fixed_point.hpp>
#include <boost/decimal/detail/cmath/impl/fixed_point_log.hpp>

namespace boost {
namespace decimal {
namespace detail {
namespace log_detail {

// ln(v * 2^n2 * 10^n10) for 0.1 <= v < 4: v * 2^s is in [1, 2), from the s that puts the top bit of v at bit 62 of
// the top word, and n2 - s keeps the value
template <int N>
constexpr auto log_wide_normalized(fx<N> v, int n2, const int n10) noexcept -> fx_wide<N>
{
    const int s {countl_zero(v.w[N - 1]) - 1};
    if (s < 0)
    {
        v = fx_shr(v, 1U);
        ++n2;
    }
    else if (s > 0)
    {
        v = fx_shl(v, static_cast<unsigned>(s));
        n2 -= s;
    }
    return log_wide_of(v, n2, n10, log_base::e);
}

// The s with sig * 2^s in [0.5, 1) * 10^p, for sig of p digits
constexpr auto log_root_shift(const boost::int128::uint128_t& sig, const int p) noexcept -> unsigned
{
    const auto q {pow10(static_cast<boost::int128::uint128_t>(p - 1))};
    return static_cast<unsigned>(sig < q * 5U) + static_cast<unsigned>(sig * 2U < q * 5U) + static_cast<unsigned>(sig * 4U < q * 5U);
}

// ln(x + sqrt(x^2 + 1)), or - 1 for Minus, for x = sig * 10^(n10 - p) >= 1 of p digits: with x = u * 2^-s * 10^n10 and
// u in [0.5, 1), it is ln((u + sqrt(u^2 +- 4^s * 10^(-2 n10))) * 2^-s * 10^n10), with the Steps of fx_sqrt
template <int N, bool Minus, int Steps = 2>
constexpr auto log_root_sum(const boost::int128::uint128_t& sig, const int p, const int n10) noexcept -> fx_wide<N>
{
    const unsigned s {log_root_shift(sig, p)};
    const auto u {log_from_decimal<N>(sig << s, p)};
    const auto c {log_from_decimal<N>(1U << (2U * s), 2 * n10)};
    // Where c is 0 in N words, sqrt(u^2 +- c) is u less than one unit of the last bit off. Only the first tries in one
    // and two words take this path, which keeps one copy of log_wide_of for more words.
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(N <= 2))
    {
        if (fx_is_zero(c))
        {
            return log_wide_normalized(fx_shl(u, 1U), -static_cast<int>(s), n10);
        }
    }
    const auto uu {fx_mul(u, u)};
    return log_wide_normalized(fx_add(u, fx_sqrt<N, Steps>(fx_is(Minus) ? fx_sub(uu, c) : fx_add(uu, c))), -static_cast<int>(s), n10);
}

} // namespace log_detail
} // namespace detail
} // namespace decimal
} // namespace boost

#endif // BOOST_DECIMAL_DETAIL_CMATH_IMPL_ASINH_IMPL_HPP
