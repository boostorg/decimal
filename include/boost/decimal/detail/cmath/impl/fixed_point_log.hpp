// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_CMATH_IMPL_FIXED_POINT_LOG_HPP
#define BOOST_DECIMAL_DETAIL_CMATH_IMPL_FIXED_POINT_LOG_HPP

// The logarithm of a value in fixed point, for log, log10, log2, log1p and the inverse hyperbolic functions

#include <boost/decimal/fwd.hpp>
#include <boost/decimal/detail/config.hpp>
#include <boost/decimal/detail/int128.hpp>
#include <boost/decimal/detail/integer_search_trees.hpp>
#include <boost/decimal/detail/power_tables.hpp>
#include <boost/decimal/detail/cmath/impl/fixed_point.hpp>

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <cstddef>
#include <cstdint>
#include <type_traits>
#endif

namespace boost {
namespace decimal {
namespace detail {
namespace log_detail {

enum class log_base { e, ten, two };

// n * c, with the top N + 1 words of c
template <int N, int M>
constexpr auto log_mul(const fx<M>& c, const std::uint64_t n) noexcept -> fx_wide<N>
{
    static_assert(N < M, "c has N + 1 words");
    std::uint64_t p[static_cast<std::size_t>(N + 2)] {};
    const auto carry {fx_mul_add(fx_make_span<N + 1>(p), fx_make_span<N + 1>(c.w, M - 1 - N), n)};
    p[N + 1] = carry;
    fx_wide<N> r {};
    for (int i {}; i <= N; ++i)
    {
        r.w[i] = p[i + 1];
    }
    return r;
}

// r plus c units of its last bit, which centers a one-sided error for fx_wide_try_round
template <int N>
constexpr auto log_center(const fx_wide<N>& r, const std::uint64_t c) noexcept -> fx_wide<N>
{
    fx_wide<N> d {};
    d.w[0] = c;
    return fx_wide_add(r, d);
}

// n * c for a small n, with the top N words of c
template <int N, int M>
constexpr auto log_mul_small(const fx<M>& c, const std::uint64_t n) noexcept -> fx_wide<N>
{
    fx_wide<N> r {};
    const auto t {fx_top<N>(c)};
    const auto carry {fx_mul_add(fx_make_span<N>(r.w), fx_make_span(t.w), n)};
    r.w[N] = carry;
    return r;
}

// atanh(z) / z = 1 + t/3 + t^2/5 + ... for t = z^2 < 2^-16. The first term left out is below 2^-67, 2^-132 and
// 2^-196 for one, two and three words, and the terms from t^4 and t^8 on are below 2^-64 and 2^-128.
template <int N, std::enable_if_t<(N <= 3), bool> = true>
constexpr auto atanh_series(const fx<N>& t) noexcept -> fx<N>
{
    return fx_series<false, N == 1 ? 4U : N == 2 ? 8U : 12U, 4U, 8U>(t, fx_table::inv_odd);
}

// The same in more words, to t^(4N)/(8N + 1) with the coefficients 1/(2k + 1) from a division each
template <int N, std::enable_if_t<(N > 3), bool> = true>
constexpr auto atanh_series(const fx<N>& t) noexcept -> fx<N>
{
    constexpr auto n {static_cast<std::uint64_t>(4 * N)};
    auto s {fx_ratio<N>(1U, 2U * n + 1U)};
    for (std::uint64_t k {n - 1U}; k > 0U; --k)
    {
        s = fx_add(fx_ratio<N>(1U, 2U * k + 1U), fx_mul(t, s));
    }
    return fx_add(fx_one<N>(), fx_mul(t, s));
}

// |z| for z = w / (2 + w), with w = m, or w = -m for neg, where 0 <= m < 1/256
template <int N>
constexpr auto atanh_arg(const fx<N>& m, const bool neg) noexcept -> fx<N>
{
    if (!neg)
    {
        const auto h {fx_shr(m, 1U)};
        return fx_div(h, fx_add(fx_one<N>(), h));
    }
    return fx_div(m, fx_sub(fx_int<N>(2U), m));
}

// ln(1 + w) for 0 <= w < 1.004 * 2^-16: the series w - w^2/2 + ... to w^4/4, w^9/9 or w^12/12, without a division.
// The first term left out is below 2^-66, 2^-147 and 2^-195 of the sum.
template <int N, std::enable_if_t<(N <= 3), bool> = true>
constexpr auto log_one_plus(const fx<N>& w) noexcept -> fx<N>
{
    return fx_mul(w, fx_series<true, N == 1 ? 4U : N == 2 ? 9U : 12U, 4U, 8U>(w, fx_table::log_inv));
}

// The same in more words, to w^(4N)/(4N) with the coefficients 1/k from a division each. The first term left out is
// below 2^-(64N + 15), or 2^-17 units of the last bit: the error of the sum is that of its products and divisions.
template <int N, std::enable_if_t<(N > 3), bool> = true>
constexpr auto log_one_plus(const fx<N>& w) noexcept -> fx<N>
{
    constexpr auto n {static_cast<std::uint64_t>(4 * N)};
    auto s {fx_ratio<N>(1U, n)};
    for (std::uint64_t k {n - 1U}; k > 1U; --k)
    {
        s = fx_sub(fx_ratio<N>(1U, k), fx_mul(w, s));
    }
    return fx_mul(w, fx_sub(fx_one<N>(), fx_mul(w, s)));
}

// ln((d + n) / (d - n)) = 2 atanh(z) for z = n / d <= 1/3 and d < 2^32: the series 2 (z + z^3/3 + z^5/5 + ...) to its
// last power of z that is not zero in N words
template <int N>
constexpr auto log_atanh_ratio(const std::uint64_t n, const std::uint64_t d) noexcept -> fx<N>
{
    const auto z2 {fx_ratio<N>(n * n, d * d)};
    auto t {fx_ratio<N>(n, d)};
    auto s {t};
    for (std::uint64_t k {3U}; ; k += 2U)
    {
        t = fx_mul(t, z2);
        if (fx_is_zero(t))
        {
            return fx_shl(s, 1U);
        }
        s = fx_add(s, fx_div_small(t, k));
    }
}

// log10(e) or log2(e) for the base: from the tables, or in more words from ln 10 and ln 2 in log_scale
template <int N, std::enable_if_t<(N <= 3), bool> = true>
constexpr auto log_factor(const log_base base) noexcept -> fx<N>
{
    return base == log_base::ten ? fx_top<N>(fx_table::log10_e) : fx_top<N>(fx_table::log2_e);
}

// In five words, the top words of the six-word values
template <int N, std::enable_if_t<(N > 3), bool> = true>
constexpr auto log_factor(const log_base base) noexcept -> fx<N>
{
    static_assert(N == 5, "the table holds six words");
    return base == log_base::ten ? fx_top<N>(fx_table::log10_e_wide) : fx_top<N>(fx_table::log2_e_wide);
}

// sig * 10^-k for sig < 2^127 and sig * 10^-k < 1: from fx_from_decimal, or in N > 3 words as sig * 2^(64N - 2)
// divided by 10^k in steps of at most 10^19, whose floors give the floor of the whole quotient. For k > 133, 10^k is
// above sig * 2^(64N - 2) < 2^445 and the floor is 0.
template <int N, std::enable_if_t<(N <= 3), bool> = true>
constexpr auto log_from_decimal(const boost::int128::uint128_t& sig, const int k) noexcept -> fx<N>
{
    return fx_from_decimal<N>(sig, k);
}

template <int N, std::enable_if_t<(N > 3), bool> = true>
constexpr auto log_from_decimal(const boost::int128::uint128_t& sig, const int k) noexcept -> fx<N>
{
    static_assert(N <= 5, "sig * 2^(64N - 2) is below 10^134");
    BOOST_DECIMAL_ASSERT((sig.high >> 63U) == 0U);

    std::uint64_t a[static_cast<std::size_t>(N + 2)] {};
    if (k > 133)
    {
        return fx_low<N>(a);
    }
    a[N - 1] = sig.low << 62U;
    a[N] = (sig.low >> 2U) | (sig.high << 62U);
    a[N + 1] = sig.high >> 2U;
    for (int left {k}; left > 0; left -= 19)
    {
        const auto d {pow10(static_cast<std::uint64_t>(left < 19 ? left : 19))};
        std::uint64_t rem {};
        for (int i {N + 1}; i >= 0; --i)
        {
            a[i] = boost::int128::detail::udiv_2by1(rem, a[i], d, rem);
        }
    }
    return fx_low<N>(a);
}

// The factor r3 of the third step k, which the table keeps as 2^24 - r3
constexpr auto log_r3(const std::size_t k) noexcept -> std::uint64_t
{
    return (UINT64_C(1) << 24U) - fx_table::log_d3[k];
}

// The top N words of ln(2^24 / r3) for the r3 of the step k, for N up to the 3 words of the tables
template <int N>
constexpr auto log_l3(const std::size_t k) noexcept -> fx<N>
{
    static_assert(N >= 1 && N <= 3, "the tables have three words");
    fx<N> r {};
    r.w[N - 1] = fx_table::log_l3_w2[k];
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(N > 1))
    {
        r.w[N > 1 ? N - 2 : 0] = fx_table::log_l3_w1[k];
    }
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(N > 2))
    {
        r.w[N > 2 ? N - 3 : 0] = fx_table::log_l3_w0[k];
    }
    return r;
}

// ln(2^8 / r1) + ln(2^16 / r2) + ln(2^24 / r3) for the r_i of the steps i, j and k: from the tables, or in more words
// as series
template <int N, std::enable_if_t<(N <= 3), bool> = true>
constexpr auto log_steps(const std::size_t i, const std::size_t j, const std::size_t k) noexcept -> fx<N>
{
    return fx_add(fx_add(fx_top<N>(fx_table::log_l1[i]), fx_top<N>(fx_table::log_l2[j])), log_l3<N>(k));
}

template <int N, std::enable_if_t<(N > 3), bool> = true>
constexpr auto log_steps(const std::size_t i, const std::size_t j, const std::size_t k) noexcept -> fx<N>
{
    const std::uint64_t r1 {fx_table::log_r1[i]};
    const std::uint64_t r2 {fx_table::log_r2[j]};
    const std::uint64_t r3 {log_r3(k)};
    const auto l12 {fx_add(log_atanh_ratio<N>(256U - r1, 256U + r1), log_atanh_ratio<N>(65536U - r2, 65536U + r2))};
    return fx_add(l12, log_atanh_ratio<N>(16777216U - r3, 16777216U + r3));
}

// r + n2 * c2 + n10 * c10, with the signs of n2 and n10
template <int N, int M>
constexpr auto log_add_parts(const fx_wide<N>& r, const int n2, const fx<M>& c2, const int n10, const fx<M>& c10) noexcept -> fx_wide<N>
{
    const auto m2 {static_cast<std::uint64_t>(n2 < 0 ? -n2 : n2)};
    const auto m10 {static_cast<std::uint64_t>(n10 < 0 ? -n10 : n10)};
    return fx_wide_add(fx_wide_add(r, log_mul<N>(c2, m2), n2 < 0), log_mul<N>(c10, m10), n10 < 0);
}

// log(2^n2 * 10^n10) + lv in the base, with the constants from the tables
template <int N, std::enable_if_t<(N <= 3), bool> = true>
constexpr auto log_scale(const fx<N>& lv, const int n2, const int n10, const log_base base) noexcept -> fx_wide<N>
{
    const auto m2 {static_cast<std::uint64_t>(n2 < 0 ? -n2 : n2)};
    const auto m10 {static_cast<std::uint64_t>(n10 < 0 ? -n10 : n10)};
    fx_wide<N> r {};
    if (base == log_base::e)
    {
        return log_add_parts(fx_widen(lv), n2, fx_table::ln2, n10, fx_table::ln10);
    }
    if (base == log_base::ten)
    {
        r = fx_wide_add(fx_widen(fx_mul(lv, fx_top<N>(fx_table::log10_e))), log_mul<N>(fx_table::log10_2, m2), n2 < 0);
        return fx_wide_add(r, fx_wide_int<N>(m10), n10 < 0);
    }
    r = fx_wide_add(fx_widen(fx_mul(lv, fx_top<N>(fx_table::log2_e))), fx_wide_int<N>(m2), n2 < 0);
    return fx_wide_add(r, log_mul<N>(fx_table::log2_10, m10), n10 < 0);
}

// The same in five words, with the constants in six words from the tables
template <int N, std::enable_if_t<(N > 3), bool> = true>
constexpr auto log_scale(const fx<N>& lv, const int n2, const int n10, const log_base base) noexcept -> fx_wide<N>
{
    static_assert(N == 5, "the table holds six words");
    if (base == log_base::e)
    {
        return log_add_parts(fx_widen(lv), n2, fx_table::ln2_wide, n10, fx_table::ln10_wide);
    }
    // n10 * 1 for log10 and n2 * 1 for log2 are exact
    if (base == log_base::ten)
    {
        return log_add_parts(fx_widen(fx_mul(lv, fx_top<N>(fx_table::log10_e_wide))), n2, fx_table::log10_2_wide, n10, fx_int<N + 1>(1U));
    }
    return log_add_parts(fx_widen(fx_mul(lv, fx_top<N>(fx_table::log2_e_wide))), n2, fx_int<N + 1>(1U), n10, fx_table::log2_10_wide);
}

// ln(1 + w) / w for w = m, or for w = -m with neg, where 0 <= m < 1/256: in one word, the series 1 - w/2 + ...
// to w^8/9 without a division
constexpr auto log_ratio(const fx<1>& m, const bool neg) noexcept -> fx<1>
{
    return neg ? fx_series<false, 9U, 8U, 8U>(m, fx_table::log_inv) : fx_series<true, 9U, 8U, 8U>(m, fx_table::log_inv);
}

// In more words, (1 - z) atanh(z) / z with z = w / (2 + w)
template <int N>
constexpr auto log_ratio(const fx<N>& m, const bool neg) noexcept -> fx<N>
{
    const auto z {atanh_arg(m, neg)};
    return fx_mul(neg ? fx_add(fx_one<N>(), z) : fx_sub(fx_one<N>(), z), atanh_series(fx_mul(z, z)));
}

// log(v * 2^n2 * 10^n10) for 1 <= v < 2. Three steps v1 = v * r1 / 2^8, v2 = v1 * r2 / 2^16 and w + 1 = v2 * r3 / 2^24
// with short r1, r2 and r3 from tables give w < 1.004 * 2^-16, and ln(v) = ln(1 + w) - sum ln(r_i / 2^(8i)).
template <int N>
BOOST_DECIMAL_FORCE_INLINE constexpr auto log_value(const fx<N>& v) noexcept -> fx<N>
{
    // 1 is bit 62 of the top word, and the indexes of the steps are the 4, 4 and 8 bits below it
    constexpr unsigned one_bit {62U};
    constexpr unsigned bits1 {4U};
    constexpr unsigned bits2 {4U};
    constexpr unsigned bits3 {8U};
    static_assert(sizeof(fx_table::log_r1) / sizeof(fx_table::log_r1[0]) == (1U << bits1), "an entry for each index");
    static_assert(sizeof(fx_table::log_r2) / sizeof(fx_table::log_r2[0]) == (1U << bits2), "an entry for each index");
    static_assert(sizeof(fx_table::log_d3) / sizeof(fx_table::log_d3[0]) == (1U << bits3), "an entry for each index");
    const auto i {static_cast<std::size_t>((v.w[N - 1] >> (one_bit - bits1)) & ((UINT64_C(1) << bits1) - 1U))};
    const auto v1 {fx_mul_shr(v, fx_table::log_r1[i], 8U)};
    // Each r is the smallest that keeps the product at 1 or more, which gives v1 < 17/16 and v2 < 257/256: the bits
    // between bit 62 and the index are then 0
    const auto j {static_cast<std::size_t>((v1.w[N - 1] >> (one_bit - bits1 - bits2)) & ((UINT64_C(1) << bits2) - 1U))};
    const auto v2 {fx_mul_shr(v1, fx_table::log_r2[j], 16U)};
    const auto k {static_cast<std::size_t>((v2.w[N - 1] >> (one_bit - bits1 - bits2 - bits3)) & ((UINT64_C(1) << bits3) - 1U))};
    auto w {fx_mul_shr(v2, log_r3(k), 24U)};
    w.w[N - 1] &= ~(UINT64_C(1) << one_bit);

    return fx_add(log_steps<N>(i, j, k), log_one_plus(w));
}

// log_value out of line, for more than four words: it returns before log_scale starts, so that the words of the steps
// are not below those of the scale
template <int N>
BOOST_DECIMAL_NO_INLINE constexpr auto log_value_far(const fx<N>& v) noexcept -> fx<N>
{
    return log_value(v);
}

template <int N>
constexpr auto log_wide_of(const fx<N>& v, const int n2, const int n10, const log_base base) noexcept -> fx_wide<N>
{
    return log_scale(fx_is(N > 4) ? log_value_far(v) : log_value(v), n2, n10, base);
}

// v in [1, 2) with sig = v * 2^b for 0 < sig < 2^127, exact in two words and more, and in one word for sig < 2^63
template <int N>
constexpr auto log_normalize(const boost::int128::uint128_t& sig, int& b) noexcept -> fx<N>
{
    b = 127 - boost::int128::countl_zero(sig);
    const auto m {sig << static_cast<unsigned>(126 - b)};
    fx<N> v {};
    v.w[N - 1] = m.high;
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(N > 1))
    {
        v.w[N > 1 ? N - 2 : 0] = m.low;
    }
    return v;
}

// log(sig * 10^e) for 0 < sig < 2^127
template <int N>
constexpr auto log_wide_of(const boost::int128::uint128_t& sig, const int e, const log_base base) noexcept -> fx_wide<N>
{
    int b {};
    const auto v {log_normalize<N>(sig, b)};
    return log_wide_of(v, b, e, base);
}

// log(1 + w) for w = sig * 10^e with 0 < |w| < 1/256 and the sign neg, rounded once in out:
// ln(1 + w) = w * ln(1 + w) / w with the ratio from log_ratio in the given words, whose error is relative to the value.
// With Check, false where the ratio in three words, with an error below 2^6 units of its last bit, can leave the value
// next to a rounding boundary.
template <typename T, int words, bool Check>
constexpr auto log_near(const boost::int128::uint128_t& sig, const int e, const bool neg, const log_base base, T& out) noexcept -> bool
{
    static_assert(!Check || words == 3, "the check takes the digits of three words");
    constexpr int scale10 {fx_scale10(words)};
    using digits_type = fx_digits_t<words>;

    const auto v {log_from_decimal<words>(sig, -e)};
    auto g {log_ratio(v, neg)};
    if (base != log_base::e)
    {
        g = fx_mul(g, log_factor<words>(base));
    }

    // m has scale10 + 1 digits where g < 1, else scale10
    const int len {g.w[words - 1] >= (UINT64_C(1) << 62U) ? scale10 : scale10 + 1};
    const int up {len - num_digits(sig)};
    const auto m {sig * pow10(static_cast<boost::int128::uint128_t>(up))};
    std::uint64_t rest {};
    auto digits {fx_scale(m, g, rest)};

    // ln(1 + w) < w for w > 0, also where g rounds to 1. For w < 0, g >= 1 gives digits >= m.
    if (base == log_base::e && !neg && digits >= m)
    {
        digits = m - 1U;
    }
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(Check))
    {
        // m < 10^(scale10 + 1) times an error below 2^6 units of 2^-190, which are units of rest
        if (fx_near_rounding(digits, rest, fx_error_units(38, 6U)))
        {
            return false;
        }
    }
    out = fx_round<T>(static_cast<digits_type>(digits), e - up, neg);
    return true;
}

// The words of the last value of log_fixed, which it rounds with no check. A search of all decimal32_t and decimal64_t
// inputs finds each inexact ln, log10 and log2 more than 2^-58 and 2^-117 from a rounding boundary, which is 16 and
// 512 units of the last bit of these words, and next to 1 more than 10^-15 and 10^-34 of the result. The tests have
// the closest inputs. The search is not in this repository: it covers log1p for decimal32_t only, and it does not
// cover asinh, acosh and atanh, whose last values take the same words.
constexpr auto log_last_words(const int words) noexcept -> int { return words == 3 ? 5 : words; }

// log(1 + w) for a tiny w as log_near, rounded once: for decimal128_t a try in three words with a check, then the words
// of the last value with no check
template <typename T, int words>
constexpr auto log_near_round(const boost::int128::uint128_t& sig, const int e, const bool neg, const log_base base) noexcept -> T
{
    T r {};
    if (!log_near<T, words, (words == 3)>(sig, e, neg, base, r))
    {
        log_near<T, log_last_words(words), false>(sig, e, neg, base, r);
    }
    return r;
}

} // namespace log_detail
} // namespace detail
} // namespace decimal
} // namespace boost

#endif // BOOST_DECIMAL_DETAIL_CMATH_IMPL_FIXED_POINT_LOG_HPP
