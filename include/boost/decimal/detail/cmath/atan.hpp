// Copyright 2023 - 2024 Matt Borland
// Copyright 2023 - 2024 Christopher Kormanyos
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_CMATH_ATAN_HPP
#define BOOST_DECIMAL_DETAIL_CMATH_ATAN_HPP

#include <boost/decimal/fwd.hpp> // NOLINT(llvm-include-order)
#include <boost/decimal/detail/cmath/frexp10.hpp>
#include <boost/decimal/detail/cmath/impl/fixed_point.hpp>
#include <boost/decimal/detail/concepts.hpp>
#include <boost/decimal/detail/config.hpp>
#include <boost/decimal/detail/type_traits.hpp>
#include <boost/decimal/detail/u256.hpp>

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#endif

namespace boost {
namespace decimal {

namespace detail {

namespace atan_detail {

// atan(q) / q = 1 - t/3 + t^2/5 - ... for t = q^2 <= 2^-12, to below 2^-75, 2^-136 and 2^-197 in one, two
// and three words. The terms from t^6 and t^11 on are below 2^-72 and 2^-132.
template <int N>
constexpr auto atan_series(const fx<N>& t) noexcept -> fx<N>
{
    return fx_series<true, N == 1 ? 6U : N == 2 ? 11U : 16U, 6U, 11U>(t, fx_table::inv_odd);
}

// atan(z) for 0 <= z <= 1. With c = i/32 next to z, atan(z) = atan(c) + atan(q) for
// q = (z - c) / (1 + z c), and |q| <= 1/64.
template <int N>
constexpr auto atan_of(const fx<N>& z) noexcept -> fx<N>
{
    const auto i {static_cast<std::size_t>((z.w[N - 1] + (UINT64_C(1) << 56U)) >> 57U)};
    fx<N> c {};
    c.w[N - 1] = static_cast<std::uint64_t>(i) << 57U;
    const bool below {fx_less(z, c)};
    const auto q {fx_div(below ? fx_sub(c, z) : fx_sub(z, c), fx_add(fx_one<N>(), fx_mul_shr(z, i, 5U)))};
    const auto s {fx_mul(q, atan_series(fx_mul(q, q)))};
    const auto a {fx_top<N>(fx_table::atan_c[i])};
    return below ? fx_sub(a, s) : fx_add(a, s);
}

// i with i/32 next to a / b <= 1 + 1/64, by a short division of the top words
template <int N>
constexpr auto atan_index(const fx<N>& a, const fx<N>& b) noexcept -> std::size_t
{
    const auto ta {a.w[N - 1] >> 8U};
    const auto tb {b.w[N - 1] >> 8U};
    return static_cast<std::size_t>((64U * ta + tb) / (2U * tb));
}

// atan(a / b) for 0 <= a <= b < 1 with b > 2^-54, with one reciprocal: c = i/32 next to a / b comes from a short
// division of the top words, and atan(a / b) = atan(c) + atan(q) for q = (a - c b) / (b + c a), with |q| <= 1/64
template <int N>
constexpr auto atan_quotient(fx<N> a, fx<N> b) noexcept -> fx<N>
{
    // b in [1/2, 1), and b + c a in [1/2, 2)
    const auto s {static_cast<unsigned>(countl_zero(b.w[N - 1]) - 2)};
    if (s != 0U)
    {
        a = fx_shl(a, s);
        b = fx_shl(b, s);
    }
    const auto i {atan_index(a, b)};
    const auto cb {fx_mul_shr(b, i, 5U)};
    const bool below {fx_less(a, cb)};
    const auto num {below ? fx_sub(cb, a) : fx_sub(a, cb)};
    const auto den {fx_add(b, fx_mul_shr(a, i, 5U))};
    const auto d {static_cast<unsigned>(countl_zero(den.w[N - 1]) - 1)};
    const auto q {d == 0U ? fx_div(num, den) : fx_div(fx_shl(num, d), fx_shl(den, d))};
    const auto r {fx_mul(q, atan_series(fx_mul(q, q)))};
    const auto c {fx_top<N>(fx_table::atan_c[i])};
    return below ? fx_sub(c, r) : fx_add(c, r);
}

// a / b for a = sa * 10^-ka < b = sb * 10^-p, with sb of p digits
template <int N>
constexpr auto decimal_ratio(const boost::int128::uint128_t& sa, const int ka, const boost::int128::uint128_t& sb, const int p) noexcept -> fx<N>
{
    unsigned s {};
    const auto v {fx_normalize(fx_from_decimal<N>(sb, p), s)};
    return fx_div(fx_shl(fx_from_decimal<N>(sa, ka), s), v);
}

// floor((pi/2 - c) * 10^37), with twice pi instead of pi/2 and with add + c, for c = g * 10^-s > 0 in its own precision
// and s >= 1. For a small c, the values of an argument next to each other give results closer than three words
// tell apart, so pi/2 * 10^37 is an integer and a fraction of three words.
constexpr auto pi_digits(const bool twice, const fx<3>& g, const int s, const bool add) noexcept -> boost::int128::uint128_t
{
    using u128 = boost::int128::uint128_t;
    constexpr u128 half {UINT64_C(0x0BD13E61F6B67BF7), UINT64_C(0x5573DABEC6445EB4)};
    const auto f2 {fx_add(fx_table::half_pi_frac, fx_table::half_pi_frac)};
    const auto m {twice ? half * 2U + (f2.w[2] >> 62U) : half};
    auto f {twice ? f2 : fx_table::half_pi_frac};
    f.w[2] &= (UINT64_C(1) << 62U) - 1U;

    // c * 10^37 = whole + frac
    u128 whole {};
    fx<3> frac {};
    if (s <= 37)
    {
        const auto d {pow10(static_cast<u128>(37 - s))};
        std::uint64_t b[5] {};
        const auto carry_low {fx_mul_add(fx_make_span<3>(b), fx_make_span(g.w), d.low)};
        b[3] = carry_low;
        const auto carry_high {fx_mul_add(fx_make_span<3>(b, 1), fx_make_span(g.w), d.high)};
        b[4] = carry_high;
        whole = (u128 {b[4], b[3]} << 2U) | u128 {b[2] >> 62U};
        frac = fx_frac<3>(b);
    }
    else
    {
        frac = fx_mul(g, fx_from_decimal<3>(1U, s - 37));
    }
    return add ? m + whole + (fx_add(f, frac).w[2] >> 62U) : m - whole - (fx_less(f, frac) ? 1U : 0U);
}

// atan(q) / q = 1 - q^2 / 3 + q^4 / 5 for q = g * 10^-s below 10^-11, and the 16 terms of atan_series for q <= 1/64,
// times g
constexpr auto atan_small_factor(const fx<3>& g, const int s) noexcept -> fx<3>
{
    const auto q {fx_mul(g, fx_from_decimal<3>(1U, s))};
    return fx_mul(g, fx_horner_range<true>(fx_mul(q, q), fx_table::inv_odd, 0U, s >= 11 ? 3U : 16U, fx<3> {}));
}

// k * pi / 4 for k = 1 to 4, rounded once in the current mode with the sign neg
template <typename T>
constexpr auto pi_quarters(const int k, const bool neg) noexcept -> T
{
    constexpr int p {std::numeric_limits<T>::digits10};
    constexpr int words {fx_words(p)};
    const auto half_pi {fx_top<words>(fx_table::half_pi)};
    const auto pi {fx_top<words>(fx_table::pi)};
    const auto v {k == 1 ? fx_shr(half_pi, 1U) : k == 2 ? half_pi : k == 3 ? fx_sub(pi, fx_shr(half_pi, 1U)) : pi};
    return fx_wide_round<T, words>(fx_widen(v), neg);
}

// atan(|x|) for x = sig * 10^e with |x| >= 1/256: atan_of below 1, else pi/2 - atan(1 / |x|) with 1 / |x| =
// 10^-(e + p) / u and u = sig * 10^-p
template <int N>
constexpr auto atan_value(const boost::int128::uint128_t& sig, const int e, const int p) noexcept -> fx<N>
{
    return e + p <= 0 ? atan_of(fx_from_decimal<N>(sig, -e))
                      : fx_sub(fx_top<N>(fx_table::half_pi), atan_quotient(fx_from_decimal<N>(1U, e + p), fx_from_decimal<N>(sig, p)));
}

// A table value in six words from its three words top and the three words low below them
constexpr auto atan2_join(const fx<3>& top, const fx<3>& low) noexcept -> fx<6>
{
    return {{low.w[0], low.w[1], low.w[2], top.w[0], top.w[1], top.w[2]}};
}

// atan(a / b) in six words for 0 <= a <= b: atan_quotient with 32 terms of the series, enough for q^2 <= 2^-12
BOOST_DECIMAL_NO_INLINE constexpr auto atan_wide_quotient(fx<6> a, fx<6> b) noexcept -> fx<6>
{
    const int s {fx_countl_zero(b) - 2};
    b = fx_shift(b, s);
    a = fx_shift(a, s);

    const auto i {atan_index(a, b)};
    const auto cb {fx_mul_shr(b, i, 5U)};
    const bool under {fx_less(a, cb)};
    const auto n {under ? fx_sub(cb, a) : fx_sub(a, cb)};
    const auto den {fx_add(b, fx_mul_shr(a, i, 5U))};
    const auto d {static_cast<unsigned>(countl_zero(den.w[5]) - 1)};
    const auto q {d == 0U ? fx_div(n, den) : fx_div(fx_shl(n, d), fx_shl(den, d))};

    const auto t {fx_mul(q, q)};
    fx<6> series {};
    for (std::uint64_t j {32U}; j-- > 0U;)
    {
        series = fx_sub(fx_div_small(fx_one<6>(), 2U * j + 1U), fx_mul(t, series));
    }
    const auto r {fx_mul(q, series)};
    const auto c {atan2_join(fx_table::atan_c[i], fx_table::atan_c_low[i])};
    return under ? fx_sub(c, r) : fx_add(c, r);
}

// atan2 in six words, rounded once, for decimal128_t where three words leave the digits next to a rounding boundary:
// two free significands put y / x that close to it. q = num / (den * 10^j) <= 1 with j <= 38, as in atan_quotient.
template <typename T>
BOOST_DECIMAL_NO_INLINE constexpr auto atan2_wide(const boost::int128::uint128_t& sy, const boost::int128::uint128_t& sx, const int k, const bool xneg, const bool yneg) noexcept -> T
{
    const bool flat {k < 0 || (k == 0 && sy <= sx)};
    const auto& num {flat ? sy : sx};
    const auto wide_den {umul256(flat ? sx : sy, pow10(static_cast<boost::int128::uint128_t>(flat ? -k : k)))};
    auto theta {atan_wide_quotient(fx<6> {{num.low, num.high, 0U, 0U, 0U, 0U}}, fx<6> {{wide_den.bytes[0], wide_den.bytes[1], wide_den.bytes[2], wide_den.bytes[3], 0U, 0U}})};
    if (!flat)
    {
        theta = fx_sub(atan2_join(fx_table::half_pi, fx_table::half_pi_low), theta);
    }
    if (xneg)
    {
        theta = fx_sub(atan2_join(fx_table::pi, fx_table::pi_low), theta);
    }
    return fx_wide_round<T, 6>(fx_widen(theta), yneg);
}

// atan of a finite x != 0, rounded once in the current mode
template <typename T>
constexpr auto atan_fixed(const T x) noexcept -> T
{
    constexpr int p {std::numeric_limits<T>::digits10};
    constexpr int words {fx_words(p)};

    int e {};
    const auto sig {static_cast<boost::int128::uint128_t>(frexp10(x, &e))};
    const bool neg {signbit(x)};

    // A tiny x: atan(x) is next below |x|
    if (e + p <= -fx_tiny_digits(p))
    {
        return fx_round_next_to_x<T>(sig, e, neg, false);
    }

    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words <= 2))
    {
        // A first try in one word for |x| < 0.11, from 10 terms above 1/256: the series is 2 units of 2^-62 off
        if (!decimal_at_least(sig, e, p, 11U, 0) && (words == 2 || !decimal_tiny(sig, e)))
        {
            const auto u {fx_from_decimal<1>(sig, -e)};
            const auto t {fx_mul(u, u)};
            const auto s {decimal_tiny(sig, e) ? atan_series(t) : fx_series<true, 10U, 6U, 11U>(t, fx_table::inv_odd)};
            T r {};
            if (fx_try_scale1(sig, e, s, neg, 3U, r))
            {
                return r;
            }
        }
    }
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words == 3))
    {
        // The same in two words for |x| < 1/64, with 16 units for an error of 2 units of 2^-126 in the series
        if (decimal_tiny(sig, e, 64U))
        {
            const auto u {fx_from_decimal<2>(sig, -e)};
            T r {};
            if (fx_try_scale2(sig, e, atan_series(fx_mul(u, u)), neg, 16U, r))
            {
                return r;
            }
        }
    }
    // For |x| < 1/256, atan(x) = x * atan(x) / x < |x|, also where the series rounds to 1
    if (decimal_tiny(sig, e))
    {
        const auto u {fx_from_decimal<words>(sig, -e)};
        const auto z {fx_mul(u, u)};
        const auto s {atan_series(z)};
        BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words == 3))
        {
            // Next to a rounding boundary, atan(x) = m (1 - x^2 R) with R = 1/3 - x^2/5 + ..., and the rest t^2 R
            // 10^-2a takes its own precision
            constexpr int shift {fx_scale10(words) + 1 - p};
            const auto m {sig * pow10(static_cast<boost::int128::uint128_t>(shift))};
            if (fx_near_boundary(fx_scale(m, s), 2U))
            {
                int a {};
                const auto t {fx_lead_t<words>(sig, -e, a)};
                const auto g {fx_mul(fx_mul(t, t), fx_horner_range<true>(z, fx_table::inv_odd, 1U, 16U, fx<words> {}))};
                return fx_round<T>(static_cast<fx_digits_t<words>>(fx_lead_digits(m, g, 2 * a, true)), e - shift, neg);
            }
        }
        return fx_round_below_x<T>(sig, e, s, neg);
    }
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words > 1))
    {
        // A first try in one word fewer for |x| >= 1/64 in two words and |x| >= 1.6 in one word, below 64 units of its
        // last bit. One word has 8 units for 0.11 <= |x| < 1, and two words 32 units for |x| < 0.1.
        T r {};
        const bool below_one {words == 2 && e + p == 0 && decimal_at_least(sig, e, p, 11U, 0)};
        if ((words == 3 ? !decimal_tiny(sig, e, 64U) : below_one || decimal_at_least(sig, e, p, 16U, 1))
            && fx_unsigned_try_round(atan_value<words == 3 ? 2 : 1>(sig, e, p), neg, r, below_one ? 3U : e + p < 0 ? 5U : 6U))
        {
            return r;
        }
    }
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words == 3))
    {
        // For |x| >= 100, atan(|x|) = pi/2 - atan(q) with q = 1 / |x| = (0.01 / u) * 10^-(e + p - 2), u = sig * 10^-p
        // Next to a rounding boundary six words decide, as in atan2 with y / x = sig / 10^(p - 1) * 10^(e + p - 1). A
        // quotient below 10^-38 leaves the digits of pi/2, which are not next to a rounding boundary.
        if (e + p >= 3)
        {
            const auto g {atan_small_factor(decimal_ratio<3>(1U, 2, sig, p), e + p - 2)};
            const auto digits {pi_digits(false, g, e + p - 2, false)};
            return fx_near_boundary(digits, 2U) && e + p <= 39 ? atan2_wide<T>(sig, pow10(static_cast<boost::int128::uint128_t>(p - 1)), e + p - 1, false, neg)
                                                                 : fx_round<T>(digits, -37, neg);
        }
        bool neg3 {neg};
        int exp10 {};
        std::uint64_t rest {};
        const auto digits {fx_wide_digits(fx_widen(atan_value<words>(sig, e, p)), neg3, exp10, rest)};
        return fx_near_rounding(digits, rest, fx_wide_window) ? atan2_wide<T>(sig, pow10(static_cast<boost::int128::uint128_t>(p - 1)), e + p - 1, false, neg)
                                                              : fx_round<T>(digits, exp10, neg3);
    }
    else
    {
        return fx_wide_round<T, words>(fx_widen(atan_value<words>(sig, e, p)), neg);
    }
}

} // namespace atan_detail

template <typename T>
constexpr auto atan_impl(const T x) noexcept
    BOOST_DECIMAL_REQUIRES(detail::is_decimal_floating_point_v, T)
{
    const auto fpc { fpclassify(x) };

    T result { };

    if (fpc == FP_ZERO
        #ifndef BOOST_DECIMAL_FAST_MATH
        || fpc == FP_NAN
        #endif
        )
    {
        result = issignaling(x) ? nan_conversion(x) : x;
    }
    #ifndef BOOST_DECIMAL_FAST_MATH
    else if (fpc == FP_INFINITE)
    {
        result = atan_detail::pi_quarters<T>(2, signbit(x));
    }
    #endif
    else
    {
        result = atan_detail::atan_fixed(x);
    }

    return result;
}

} //namespace detail

BOOST_DECIMAL_EXPORT template <typename T>
constexpr auto atan(const T x) noexcept
    BOOST_DECIMAL_REQUIRES(detail::is_decimal_floating_point_v, T)
{
    using evaluation_type = detail::evaluation_type_t<T>;

    return static_cast<T>(detail::atan_impl(static_cast<evaluation_type>(x)));
}

} //namespace decimal
} //namespace boost

#endif //BOOST_DECIMAL_DETAIL_CMATH_ATAN_HPP
