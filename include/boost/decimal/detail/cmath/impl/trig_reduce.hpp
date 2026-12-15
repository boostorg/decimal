// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_CMATH_IMPL_TRIG_REDUCE_HPP
#define BOOST_DECIMAL_DETAIL_CMATH_IMPL_TRIG_REDUCE_HPP

#include <boost/decimal/fwd.hpp>
#include <boost/decimal/detail/config.hpp>
#include <boost/decimal/detail/int128.hpp>
#include <boost/decimal/detail/countl.hpp>
#include <boost/decimal/detail/power_tables.hpp>
#include <boost/decimal/detail/integer_search_trees.hpp>
#include <boost/decimal/detail/u256.hpp>
#include <boost/decimal/detail/cmath/frexp10.hpp>
#include <boost/decimal/detail/cmath/impl/fixed_point.hpp>

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#endif

namespace boost {
namespace decimal {
namespace detail {
namespace trig {

// Fixed-point words, and bin_frac 64-bit fraction words of the reduction. For |x| < 10^19 the fraction of x * 2/pi has
// at most 27, 58 and 117 leading zero bits, and for a larger |x| at most 32, 64 and 125.
template <typename T>
struct trig_traits;

template <>
struct trig_traits<decimal32_t> { static constexpr int words = 1; static constexpr int bin_frac = 2; };

template <>
struct trig_traits<decimal_fast32_t> : trig_traits<decimal32_t> {};

template <>
struct trig_traits<decimal64_t> { static constexpr int words = 2; static constexpr int bin_frac = 3; };

template <>
struct trig_traits<decimal_fast64_t> : trig_traits<decimal64_t> {};

template <>
struct trig_traits<decimal128_t> { static constexpr int words = 3; static constexpr int bin_frac = 5; };

template <>
struct trig_traits<decimal_fast128_t> : trig_traits<decimal128_t> {};

// The digits of sig in trig_arg: one word keeps 19, which fit in 64 bits.
constexpr auto sig_digits(const int words) noexcept -> int
{
    return fx_scale10(words) + 1;
}

// x = n*pi/2 + r (mod 2pi), with |r| <= pi/4.
template <int N>
struct trig_arg
{
    boost::int128::uint128_t sig; // |r| = (sig + tail / 2^64) * 10^-k, with sig of sig_digits(N) digits
    std::uint64_t tail;
    fx<N> rf;                     // |r| in fixed point, if fixed is set
    int k;
    std::uint8_t n;               // the quadrant 0 to 3, which includes the sign of x: one byte, so no tail pads
    bool fixed;
    bool neg;                     // the sign of r, which includes the sign of x
    bool tiny;                    // x = 0, where sig is 0, or |x| < 10^-fx_tiny_digits
};

// |r| in fixed point: the binary reduction gives it, else it comes from sig and k.
template <int N>
constexpr auto fixed_r(const trig_arg<N>& r) noexcept -> fx<N>
{
    return r.fixed ? r.rf : fx_from_decimal<N>(r.sig, r.k);
}

// (sig + tail / 2^64) * 10^-k in N words, with sig and k first scaled by 10^up, where tail * 10^-k * 2^(64N - 2) / 2^64
// is below one word
template <int N, int W>
constexpr auto decimal_r_with_tail(const trig_arg<W>& r, const int up) noexcept -> fx<N>
{
    const auto scale {pow10(static_cast<boost::int128::uint128_t>(up))};
    fx<N> t {};
    boost::int128::detail::umul(r.tail, fx_from_far<N>(scale, r.k + up).w[0], t.w[0]);
    return fx_add(fx_from_far<N>(r.sig * scale, r.k + up), t);
}

// The same with the tail for two or three words, or the binary reduction's |r|
template <int N>
constexpr auto fixed_r_with_tail(const trig_arg<N>& r) noexcept -> fx<N>
{
    return r.fixed ? r.rf : decimal_r_with_tail<N>(r, 0);
}

// fx_round for a sig of sig_digits digits
template <typename T>
constexpr auto trig_round(const boost::int128::uint128_t& sig, const int e, const bool neg) noexcept -> T
{
    using digits_type = fx_digits_t<trig_traits<T>::words>;
    return fx_round<T>(static_cast<digits_type>(sig), e, neg);
}

// fx_try_round for a v of 18 to 20 digits with an error below w units
template <typename T>
constexpr auto trig_try_round(const std::uint64_t v, const int e, const bool neg, const std::uint64_t w, T& out) noexcept -> bool
{
    constexpr auto d19 {pow10(static_cast<std::uint64_t>(19))};
    if (v < d19 / 10U)
    {
        return fx_try_round_mode(v * 10U, e - 1, neg, 10U * w, out);
    }
    if (v >= d19)
    {
        // Dropping a digit adds below one unit, and w / 10 rounds down.
        return fx_try_round_mode(v / 10U, e + 1, neg, w / 10U + 2U, out);
    }
    return fx_try_round_mode(v, e, neg, w, out);
}

// The same for a v of 37 to 39 digits, for decimal128_t
template <typename T>
constexpr auto trig_try_round(const boost::int128::uint128_t& v, const int e, const bool neg, const std::uint64_t w, T& out) noexcept -> bool
{
    if (fx_near_boundary(v, w))
    {
        return false;
    }
    out = trig_round<T>(v, e, neg);
    return true;
}

// The top 19 digits of v of 37 to 39 digits, 0 to 3 below v / 10^drop for drop = 18 + d: q = (v >> s) * 2^(64 + s) /
// 10^drop in one product, which skips the division
constexpr auto trig_top_digits(const boost::int128::uint128_t& v, int& d) noexcept -> std::uint64_t
{
    constexpr unsigned shifts[] {59U, 63U, 66U};
    constexpr std::uint64_t scales[] {UINT64_C(0x9392EE8E921D5D07), UINT64_C(0xEC1E4A7DB69561A5), UINT64_C(0xBCE5086492111AEA)};
    d = v >= pow10(static_cast<boost::int128::uint128_t>(38)) ? 2 : v >= pow10(static_cast<boost::int128::uint128_t>(37)) ? 1 : 0;
    std::uint64_t q {};
    boost::int128::detail::umul((v >> shifts[d]).low, scales[d], q);
    return q;
}

// Whether v of 18 to 20 digits from one word is within v * 2^-bits of a rounding boundary of decimal32_t, a multiple of
// 5 * 10^10, 5 * 10^11 or 5 * 10^12
constexpr auto trig_near_boundary_word(const std::uint64_t v, const unsigned bits) noexcept -> bool
{
    const int d {v >= UINT64_C(10000000000000000000) ? 2 : v >= UINT64_C(1000000000000000000) ? 1 : 0};
    const std::uint64_t m {d == 2 ? UINT64_C(5000000000000) : d == 1 ? UINT64_C(500000000000) : UINT64_C(50000000000)};
    const std::uint64_t r {d == 2 ? v % UINT64_C(5000000000000) : d == 1 ? v % UINT64_C(500000000000) : v % UINT64_C(50000000000)};
    const std::uint64_t w {(v >> bits) + 2U};
    return r < w || r > m - w;
}

// Whether v of 37 to 39 digits is next to a rounding boundary: for three words its error is below 8 units, and for two
// words below 10^(digits - 21), a relative 10^-21, from a multiple of 5 * 10^(digits - 17), the boundary of 16 digits.
template <int N>
BOOST_DECIMAL_NO_INLINE constexpr auto trig_near_boundary(const boost::int128::uint128_t& v) noexcept -> bool
{
    using sig_type = boost::int128::uint128_t;
    if (fx_is(N == 3))
    {
        return fx_near_boundary(v);
    }
    int d {};
    const auto q {trig_top_digits(v, d)};
    if (q % 500U >= 2U && q % 500U <= 496U)
    {
        return false;
    }
    const int drop {18 + d};
    const auto unit {pow10(static_cast<sig_type>(drop))};
    const auto dm {impl::divmod_pow10_dispatch(v, drop, unit)};
    const auto r {dm.quotient.low % 500U};
    const auto w {pow10(static_cast<sig_type>(drop - 2))};
    return (r == 0U && dm.remainder < w) || (r == 499U && dm.remainder >= unit - w);
}

// -x = (-n)*pi/2 + (-r)
BOOST_DECIMAL_FORCE_INLINE constexpr auto negate_arg(const bool xneg, unsigned& n, bool& rneg) noexcept -> void
{
    if (xneg)
    {
        n = (4U - n) & 3U;
        rneg = !rneg;
    }
}

// A sig below 10^(digits - 1) takes one more digit from the tail, and k goes up by one.
template <int N>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fill_digit(trig_arg<N>& out, const int digits, int& k) noexcept -> void
{
    if (out.sig < pow10(static_cast<boost::int128::uint128_t>(digits - 1)))
    {
        const auto t {static_cast<boost::int128::uint128_t>(out.tail) * 10U};
        out.sig = out.sig * 10U + t.high;
        out.tail = t.low;
        ++k;
    }
}

// The first count words of a times v, low word first, in place; returns the new count.
template <std::size_t M>
constexpr auto times_word(const fx_span<std::uint64_t, M> a, int count, const std::uint64_t v) noexcept -> int
{
    std::uint64_t carry {};
    for (int i {}; i < count; ++i)
    {
        a[i] = mul_add(a[i], v, 0U, carry);
    }
    if (carry != 0U)
    {
        a[count++] = carry;
    }
    return count;
}

// x = m * 10^e < 10^19 as Frac + 1 words, low word first, with word Frac as the integer part.
// For e < 0, x = (m * 10^b) * 10^(-9a) with 9a = b - e, and the table error is below 2^-300.
template <int Frac, typename Significand>
constexpr auto binary_words(const Significand m, const int e, const fx_span<std::uint64_t, static_cast<std::size_t>(Frac + 1)> x) noexcept -> void
{
    constexpr int cw {Frac + 2};
    const auto m128 {static_cast<boost::int128::uint128_t>(m)};
    if (e >= 0)
    {
        x[Frac] = m128.low * pow10(static_cast<std::uint64_t>(e));
        return;
    }

    const int a {(8 - e) / 9};
    std::uint64_t g[4] {m128.low, m128.high};
    const int count {times_word(fx_make_span(g), m128.high != 0U ? 2 : 1, pow10(static_cast<std::uint64_t>(9 * a + e)))};

    const auto& c {fx_table::pow10_neg9_bin[a - 1]};
    std::uint64_t p[static_cast<std::size_t>(cw + 3)] {};
    for (int i {}; i < count; ++i)
    {
        std::uint64_t carry {};
        for (int j {}; j < cw; ++j)
        {
            p[i + j] = mul_add(g[i], c[cw - 1 - j], p[i + j], carry);
        }
        p[i + cw] = carry;
    }
    for (int i {}; i <= Frac; ++i)
    {
        x[i] = p[cw - Frac + i];
    }
}

// The exponent step of two_over_pi_pow10_big: 10^(step - 1) fits in one word.
constexpr int big_step {20};

// The first exponent and the exponent step of two_over_pi_pow10_wide, which only decimal128_t reaches
constexpr int wide_first {19 * big_step};
constexpr int wide_step {3 * big_step};

// The words of a table entry in the product for a result of N words and a significand of two or three words times
// 10^19: the error of the fraction is below 2^-167, 2^-137 (decimal64_t in one word), 2^-201, 2^-205 (decimal128_t in
// two words) and 2^-333.
constexpr auto big_words(const int words, const int m_words) noexcept -> int
{
    return words == 1 ? 4 : words == 2 ? m_words + 3 : 8;
}

// (x * 2/pi mod 4) / 4 for x = m * 10^e >= 10^19 in the words p, low word first, which come in as zero: the low words
// of (m * 10^s) * c for the table entry c of 10^(e - s) and 0 <= s < 20. m * 10^s is below 10^26, 10^35 and 10^53.
// For decimal128_t, e is below wide_first.
template <std::size_t Words, typename Significand>
BOOST_DECIMAL_FORCE_INLINE constexpr auto big_fraction(const Significand m, const int e, const fx_span<std::uint64_t, Words> p) noexcept -> void
{
    constexpr int cw {static_cast<int>(Words)};
    constexpr int mw {sizeof(Significand) > 8U ? 3 : 2};
    // j = floor(t / 20) for 0 <= t < 2^16 without a division
    const int t {e + big_step};
    const int j {static_cast<int>((static_cast<std::uint32_t>(t) * UINT32_C(52429)) >> 20U)};
    const auto scale {pow10(static_cast<std::uint64_t>(t - j * big_step))};
    const auto m128 {static_cast<boost::int128::uint128_t>(m)};
    std::uint64_t x[3] {};
    std::uint64_t carry {};
    x[0] = mul_add(m128.low, scale, 0U, carry);
    x[1] = mul_add(m128.high, scale, 0U, carry);
    x[2] = carry;
    const auto& c {fx_table::two_over_pi_pow10_big[j]};
    for (int i {}; i < mw; ++i)
    {
        carry = 0U;
        for (int k {}; k < cw - i; ++k)
        {
            p[i + k] = mul_add(x[i], c[cw - 1 - k], p[i + k], carry);
        }
    }
}

// One-word Payne-Hanek reduction, where m < 10^16 and pi/4 < x < 10^19 give e >= -16: x = m * 10^e, or m with
// 2/pi * 10^e, is an integer below 2^64, and three words of the constant leave an error below 2^-128.
// This first part gives the quadrant, the sign and rf in out, big = g * pi/4 and sh for the second part.
template <int N, typename Significand>
BOOST_DECIMAL_FORCE_INLINE constexpr auto trig_reduce_word_fixed(const Significand m, const int e, const bool xneg, trig_arg<N>& out, std::uint64_t (&big)[4], const bool large = false) noexcept -> unsigned
{
    // q = x * c: q[3] is the integer part, and q[2] to q[0] are the fraction f
    std::uint64_t q[4] {};
    if (large)
    {
        // The top two bits of the product are the integer part mod 4. The fraction or one minus it is below 2^-58
        // where its top 59 bits are the same: only a first try of decimal64_t has this, and fixed stays false.
        std::uint64_t p[4] {};
        big_fraction(m, e, fx_make_span(p));
        q[3] = p[3] >> 62U;
        q[2] = (p[3] << 2U) | (p[2] >> 62U);
        q[1] = (p[2] << 2U) | (p[1] >> 62U);
        q[0] = (p[1] << 2U) | (p[0] >> 62U);
        if (((q[2] ^ (UINT64_C(0) - (q[2] >> 63U))) >> 5U) == 0U)
        {
            return 0U;
        }
    }
    else
    {
        const bool scaled {e < 0};
        const std::uint64_t x {static_cast<std::uint64_t>(m) * pow10(static_cast<std::uint64_t>(scaled ? 0 : e))};
        const auto c {scaled ? fx_make_span<3>(fx_table::two_over_pi_pow10_bin[-e - 1])
                             : fx_make_span<3>(fx_table::two_over_pi_bin)};

        // Three products and their sum, not a loop with mul_add: GCC -O2 keeps a loop and the array q in memory,
        // and it can set q to zero with a slow string instruction.
        std::uint64_t h0 {};
        std::uint64_t h1 {};
        std::uint64_t h2 {};
        q[0] = boost::int128::detail::umul(x, c[2], h0);
        const std::uint64_t l1 {boost::int128::detail::umul(x, c[1], h1)};
        const std::uint64_t l2 {boost::int128::detail::umul(x, c[0], h2)};
        q[1] = l1 + h0;
        h1 += q[1] < l1 ? 1U : 0U;
        q[2] = l2 + h1;
        q[3] = h2 + (q[2] < l2 ? 1U : 0U);
    }

    // Above one half, go to the next quadrant with r = -(1 - f).
    unsigned n {static_cast<unsigned>(q[3] & 3U)};
    boost::int128::uint128_t f {q[1], q[0]};
    bool rneg {(q[2] >> 63U) != 0U};
    if (rneg)
    {
        f = ~f + 1U;
        q[2] = ~q[2] + (f == 0U ? 1U : 0U); // with the carry from f
        n = (n + 1U) & 3U;
    }
    negate_arg(xneg, n, rneg);
    out.n = static_cast<std::uint8_t>(n);
    out.neg = rneg;

    // f = g * 2^-(128 + sh) with the top bit of g set, where sh <= 58 (see trig_traits), and
    // r = f * pi/2 = big * 2^-(255 + sh) with big = g * pi/4.
    const auto sh {static_cast<unsigned>(countl_zero(q[2]))};
    const boost::int128::uint128_t head {q[2], f.high};
    const auto g {sh == 0U ? head : (head << sh) | (f.low >> (64U - sh))};
    constexpr boost::int128::uint128_t pi4 {(UINT64_C(1) << 63U) | (fx_table::pio2_bin[1] >> 1U), (fx_table::pio2_bin[1] << 63U) | (fx_table::pio2_bin[2] >> 1U)};
    mul_words(g, pi4, big);
    out.rf.w[0] = big[3] >> (1U + sh);
    out.fixed = true;
    return sh;
}

// The second part: sig, tail and k in out from sh, the top two words high of big and the word low after them
template <int N>
constexpr auto trig_reduce_word_digits(const boost::int128::uint128_t& high, const std::uint64_t low, const unsigned sh, trig_arg<N>& out) noexcept -> void
{
    // r = h * 2^-(128 + z) with the top bit of h set, and sig + tail / 2^64 = r * 10^k
    const bool top {(high.high >> 63U) != 0U};
    const unsigned z {top ? sh - 1U : sh};
    const auto h {top ? high : (high << 1U) | (low >> 63U)};
    int k {sig_digits(1) + fx_floor_log10_2(static_cast<int>(z))};
    std::uint64_t p[4] {};
    mul_words(h, pow10(static_cast<boost::int128::uint128_t>(k)), p);
    out.sig = z == 0U ? p[2] : (p[2] >> z) | (p[3] << (64U - z));
    out.tail = z == 0U ? p[1] : (p[1] >> z) | (p[2] << (64U - z));
    fill_digit(out, sig_digits(1), k);
    out.k = k;
}

// The result goes to out, which the caller reads in place: a copy of the struct stalls the loads after these stores.
// need has bit 0 or 1 where an even or odd quadrant takes sig, tail and k: without it, they are not set.
// Large is for m * 10^e >= 10^19, where fixed can stay false (see big_fraction_word).
template <int N, bool Large, typename Significand>
constexpr auto trig_reduce_word(const Significand m, const int e, const bool xneg, trig_arg<N>& out, const unsigned need = 3U) noexcept -> void
{
    std::uint64_t big[4] {};
    const auto sh {trig_reduce_word_fixed(m, e, xneg, out, big, Large)};
    if ((fx_is(!Large) || out.fixed) && ((need >> (out.n & 1U)) & 1U) != 0U)
    {
        trig_reduce_word_digits(boost::int128::uint128_t {big[3], big[2]}, big[1], sh, out);
    }
}

// Word j of pi/4 in pw fraction words, low word first
constexpr auto quarter_pi_word(const int pw, const int j) noexcept -> std::uint64_t
{
    return (fx_table::pio2_bin[pw - j] >> 1U) | (fx_table::pio2_bin[pw - j - 1] << 63U);
}

// rf, sig, tail and k in out from |r| in v: frac + 1 fraction words and an integer word, low word first
template <int words, int frac>
BOOST_DECIMAL_FORCE_INLINE constexpr auto trig_binary_digits(const fx_span<std::uint64_t, static_cast<std::size_t>(frac + 2)> v, trig_arg<words>& out, const unsigned need) noexcept -> void
{
    constexpr int pw {frac + 1};
    constexpr int rw {words + 1};

    // r is not zero (see trig_traits).
    int lead {};
    while (lead < pw - 1 && v[pw - 1 - lead] == 0U)
    {
        ++lead;
    }

    // r = s * 2^-64(lead + rw), with rw + 1 words of r from word lead. The four spare
    // words take the scale by 10^k below.
    std::uint64_t s[static_cast<std::size_t>(rw + 6)] {};
    for (int j {}; j <= rw; ++j)
    {
        const int i {pw - lead - rw + j};
        s[j] = i >= 0 ? v[i] : 0U;
    }
    const auto r {fx_make_span(s)};

    // rf = r * 2^(64N - 2): drop lead + 1 words and 2 bits.
    for (int i {}; i < words; ++i)
    {
        const int w {i + lead + 1};
        const std::uint64_t lo {w <= rw ? r[w] : 0U};
        const std::uint64_t hi {w + 1 <= rw ? r[w + 1] : 0U};
        out.rf.w[i] = (lo >> 2U) | (hi << 62U);
    }
    out.fixed = true;

    // For r in [2^-(z + 1), 2^-z), sig = floor(r * 10^k) with k = D + floor(z * log10(2)) has D - 1 or D digits.
    // trig_traits keeps r from zero, and the scan stops at word 0
    int count {rw + 1};
    while (count > 1 && r[count - 1] == 0U)
    {
        --count;
    }
    const int z {64 * (lead + rw - count) + countl_zero(r[count - 1])};
    constexpr int digits {sig_digits(words)};
    int k {digits + fx_floor_log10_2(z)};
    if (((need >> (out.n & 1U)) & 1U) == 0U)
    {
        out.k = k + 1;
        return;
    }
    int left {k};
    while (left >= 19)
    {
        count = times_word(r, count, pow10(static_cast<std::uint64_t>(19)));
        left -= 19;
    }
    if (left != 0)
    {
        count = times_word(r, count, pow10(static_cast<std::uint64_t>(left)));
    }
    const int unit {lead + rw};
    out.sig = boost::int128::uint128_t {unit + 1 < count ? r[unit + 1] : 0U, unit < count ? r[unit] : 0U};
    out.tail = r[unit - 1];
    fill_digit(out, digits, k);
    out.k = k;
}

// Cody-Waite reduction in words of 64 bits for |x| < 10^19, with pi/2 to 2^-64(frac + 1). With the trig_traits of
// each type, the relative errors of r are below 2^-64, 2^-128 and 2^-190.
// need is as in trig_reduce_word, but k is set: it can be 1 more than the k of the digits.
template <int words, int frac, typename Significand>
constexpr auto trig_reduce_binary(const Significand m, const int e, const bool xneg, trig_arg<words>& out, const unsigned need = 3U) noexcept -> void
{
    constexpr int pw {frac + 1};
    if (fx_is(words == 1))
    {
        trig_reduce_word<words, false>(m, e, xneg, out, need);
        return;
    }

    std::uint64_t x[static_cast<std::size_t>(frac + 1)] {};
    binary_words<frac>(m, e, fx_make_span(x));

    // n = round(x * 2/pi) from the integer word and the top fraction word, with an error below 2^-61
    std::uint64_t n {};
    std::uint64_t f {boost::int128::detail::umul(x[frac], fx_table::two_over_pi_bin[0], n)};
    std::uint64_t h[2] {};
    boost::int128::detail::umul(x[frac], fx_table::two_over_pi_bin[1], h[0]);
    boost::int128::detail::umul(x[frac - 1], fx_table::two_over_pi_bin[0], h[1]);
    for (const auto t : h)
    {
        f += t;
        n += f < t ? 1U : 0U;
    }
    n += f >> 63U;

    // r = x - n * pi/2 in pw fraction words and an integer word, two's complement
    std::uint64_t v[static_cast<std::size_t>(pw + 1)] {};
    std::uint64_t carry {};
    std::uint64_t borrow {};
    for (int i {}; i <= pw; ++i)
    {
        const std::uint64_t a {i >= 1 ? x[i - 1] : 0U};
        const std::uint64_t t {mul_add(n, fx_table::pio2_bin[pw - i], 0U, carry)};
        v[i] = a - t - borrow;
        borrow = (a < t || (a == t && borrow != 0U)) ? 1U : 0U;
    }
    bool rneg {(v[pw] >> 63U) != 0U};
    if (rneg)
    {
        carry = 1U;
        for (int i {}; i <= pw; ++i)
        {
            v[i] = ~v[i] + carry;
            carry = (carry != 0U && v[i] == 0U) ? 1U : 0U;
        }
    }

    // Near pi/4 the estimate of n can be one off: then |r| > pi/4, and pi/2 - |r| is r on the other side.
    int top {pw - 1};
    while (top > 0 && v[top] == quarter_pi_word(pw, top))
    {
        --top;
    }
    if (v[top] > quarter_pi_word(pw, top))
    {
        borrow = 0U;
        for (int i {}; i <= pw; ++i)
        {
            const std::uint64_t p {fx_table::pio2_bin[pw - i]};
            const std::uint64_t t {v[i]};
            v[i] = p - t - borrow;
            borrow = (p < t || (p == t && borrow != 0U)) ? 1U : 0U;
        }
        n += rneg ? UINT64_MAX : 1U;
        rneg = !rneg;
    }
    unsigned q {static_cast<unsigned>(n & 3U)};
    negate_arg(xneg, q, rneg);
    out.n = static_cast<std::uint8_t>(q);
    out.neg = rneg;

    trig_binary_digits<words, frac>(fx_make_span(v), out, need);
}

// big_fraction for a decimal128_t x = m * 10^e with e >= wide_first: the product of m * 10^s and the Words + 2 high
// words of the entry of 10^(e - s) in two_over_pi_pow10_wide, for 0 <= s < 60, without its low two words. m * 10^s is
// below 10^93 < 2^309 in five words, and the error of the fraction is below 2^(183 - 64 Words): 2^-201 for 6 words and
// 2^-329 for 8.
template <std::size_t Words, typename Significand>
BOOST_DECIMAL_FORCE_INLINE constexpr auto big_fraction_wide(const Significand m, const int e, const fx_span<std::uint64_t, Words> p) noexcept -> void
{
    constexpr int cw {static_cast<int>(Words) + 2};
    // j = floor(t / 20) and i = floor(j / 3) without a division, for 0 <= t < 2^16
    const int t {e - wide_first};
    const int j {static_cast<int>((static_cast<std::uint32_t>(t) * UINT32_C(52429)) >> 20U)};
    const int i {static_cast<int>((static_cast<std::uint32_t>(j) * UINT32_C(43691)) >> 17U)};
    const auto scale {pow10(static_cast<std::uint64_t>(t - j * big_step))};
    const auto m128 {static_cast<boost::int128::uint128_t>(m)};

    // y = m * 10^(t - 20 j) * 10^(20 (j - 3 i)): three words times three words, and word 5 is zero
    std::uint64_t x[3] {};
    std::uint64_t carry {};
    x[0] = mul_add(m128.low, scale, 0U, carry);
    x[1] = mul_add(m128.high, scale, 0U, carry);
    x[2] = carry;
    const auto& d {fx_table::pow10_20[j - 3 * i]};
    std::uint64_t y[6] {};
    for (int u {}; u < 3; ++u)
    {
        carry = 0U;
        for (int v {}; v < 3; ++v)
        {
            y[u + v] = mul_add(x[u], d[v], y[u + v], carry);
        }
        y[u + 3] = carry;
    }

    // The products below word 3 are left out: they add less than 2^258 units of the lowest word of the entry, and
    // the words that the entry does not have add up to 2^309 of them. Rows 0 to 3 start at word 3 and row 4 at word 4.
    const auto& c {fx_table::two_over_pi_pow10_wide[i]};
    for (int u {}; u < 4; ++u)
    {
        carry = 0U;
        for (int q {3}; q < cw; ++q)
        {
            p[q - 2] = mul_add(y[u], c[cw - 1 - q + u], p[q - 2], carry);
        }
    }
    carry = 0U;
    for (int q {4}; q < cw; ++q)
    {
        p[q - 2] = mul_add(y[4], c[cw + 3 - q], p[q - 2], carry);
    }
}

// big_fraction for a significand of two words, which decimal32_t and decimal64_t have: the second table is not named
template <int MW, std::size_t Words, typename Significand, std::enable_if_t<MW == 2, bool> = true>
BOOST_DECIMAL_FORCE_INLINE constexpr auto big_fraction_of(const Significand m, const int e, const fx_span<std::uint64_t, Words> p) noexcept -> void
{
    big_fraction(m, e, p);
}

template <int MW, std::size_t Words, typename Significand, std::enable_if_t<MW != 2, bool> = true>
BOOST_DECIMAL_FORCE_INLINE constexpr auto big_fraction_of(const Significand m, const int e, const fx_span<std::uint64_t, Words> p) noexcept -> void
{
    if (e >= wide_first)
    {
        big_fraction_wide(m, e, p);
    }
    else
    {
        big_fraction(m, e, p);
    }
}

// Payne-Hanek reduction in words of 64 bits for |x| = m * 10^e >= 10^19: the fraction f of x * 2/pi from big_fraction,
// and r = f * pi/2 from the words + 2 words of f after its zero words. The fraction of decimal64_t has at most 64 zero
// bits and that of decimal128_t at most 125: the relative errors of r are below 2^-136 and 2^-207, and below 2^-155
// for decimal128_t in two words with r >= 2^-50. From wide_first on, those of decimal128_t are below 2^-203 and 2^-150.
// One word leaves fixed false for a fraction below 2^-58.
template <int words, int frac, typename Significand>
BOOST_DECIMAL_NO_INLINE constexpr auto trig_reduce_big_words(const Significand m, const int e, const bool xneg, trig_arg<words>& out, const unsigned need) noexcept -> void
{
    constexpr int mw {sizeof(Significand) > 8U ? 3 : 2};
    constexpr int cw {big_words(words, mw)};
    constexpr int pw {frac + 1};
    constexpr int gw {words + 2};
    std::uint64_t p[static_cast<std::size_t>(cw)] {};
    big_fraction_of<mw>(m, e, fx_make_span(p));

    // The top two bits are the integer part mod 4, and the bits below them are f / 4. Above one half, go to the next
    // quadrant with r = -(1 - f).
    unsigned n {static_cast<unsigned>(p[cw - 1] >> 62U)};
    bool rneg {((p[cw - 1] >> 61U) & 1U) != 0U};
    if (rneg)
    {
        std::uint64_t carry {1U};
        for (int i {}; i < cw; ++i)
        {
            p[i] = ~p[i] + carry;
            carry = (carry != 0U && p[i] == 0U) ? 1U : 0U;
        }
        n = (n + 1U) & 3U;
    }
    p[cw - 1] &= UINT64_MAX >> 2U;
    negate_arg(xneg, n, rneg);
    out.n = static_cast<std::uint8_t>(n);
    out.neg = rneg;

    int lead {};
    while (lead < cw - gw && p[cw - 1 - lead] == 0U)
    {
        ++lead;
    }

    // r = g * 2 pi for the gw words g of f / 4 from word lead: word t has the weight 2^(64(t - lead - 2gw)), and the
    // zero words above the product stand for the words of v above r.
    std::uint64_t prod[static_cast<std::size_t>(gw + cw + 1)] {};
    const int base {cw - lead - gw};
    for (int i {}; i < gw; ++i)
    {
        std::uint64_t carry {};
        for (int t {}; t <= gw; ++t)
        {
            const std::uint64_t two_pi {(fx_table::pio2_bin[gw - t] << 2U) | (fx_table::pio2_bin[gw - t + 1] >> 62U)};
            prod[i + t] = mul_add(p[base + i], two_pi, prod[i + t], carry);
        }
        prod[i + gw + 1] = carry;
    }
    trig_binary_digits<words, frac>(fx_make_span<pw + 1>(prod, lead + 2 * gw - pw), out, need);
}

// trig_reduce_word for m * 10^e >= 10^19
template <int N, typename Significand>
BOOST_DECIMAL_NO_INLINE constexpr auto trig_reduce_word_big(const Significand m, const int e, const bool xneg, trig_arg<N>& out, const unsigned need) noexcept -> void
{
    trig_reduce_word<N, true>(m, e, xneg, out, need);
}

// Both are out of line: their words stay off the stack of the common path.
template <int words, int frac, typename Significand>
BOOST_DECIMAL_FORCE_INLINE constexpr auto trig_reduce_big(const Significand m, const int e, const bool xneg, trig_arg<words>& out, const unsigned need = 3U) noexcept -> void
{
    if (fx_is(words == 1))
    {
        trig_reduce_word_big(m, e, xneg, out, need);
        return;
    }
    trig_reduce_big_words<words, frac>(m, e, xneg, out, need);
}

// |r| in five words for |x| = m * 10^e below 10^19, from trig_reduce_binary with six fraction words and no digits:
// n times the error of pi/2 is below 2^-320
template <typename Significand>
BOOST_DECIMAL_NO_INLINE constexpr auto trig_reduce_wide(const Significand m, const int e) noexcept -> fx<5>
{
    trig_arg<5> out {};
    trig_reduce_binary<5, 5>(m, e, false, out, 0U);
    return out.rf;
}

// floor(pi/4 * 10^D) for D = 19 or 38
constexpr auto quarter_pi_digits(const int sd) noexcept -> boost::int128::uint128_t
{
    return sd == 19 ? boost::int128::uint128_t {UINT64_C(0), UINT64_C(7853981633974483096)}
                    : boost::int128::uint128_t {UINT64_C(4257651975108193236), UINT64_C(12340784068543502728)};
}

// x = sig * 10^-k with sig of D = sig_digits(words) digits; for |x| <= pi/4 this is r itself.
template <typename T>
constexpr auto trig_prepare(const T x) noexcept -> trig_arg<trig_traits<T>::words>
{
    constexpr int words {trig_traits<T>::words};

    constexpr int sd {sig_digits(words)};
    constexpr auto quarter_pi {quarter_pi_digits(sd)};

    trig_arg<words> out {};
    const bool neg {signbit(x)};
    int e {};
    const auto m {frexp10(neg ? -x : x, &e)};
    out.neg = neg;
    if (m == 0U)
    {
        out.tiny = true;
        return out;
    }

    // frexp10 gives m of precision_v<T> digits
    constexpr int digits {precision_v<T>};
    const auto sig {static_cast<boost::int128::uint128_t>(m) * pow10(static_cast<boost::int128::uint128_t>(sd - digits))};
    const int k {(sd - digits) - e};
    if (k > sd || (k == sd && sig <= quarter_pi))
    {
        out.sig = sig;
        out.k = k;
        out.tiny = k >= sd + fx_tiny_digits(precision_v<T>);
        return out;
    }
    // |x| < 10^digits * 10^e
    if (digits + e <= 19)
    {
        trig_reduce_binary<words, trig_traits<T>::bin_frac>(m, e, neg, out);
        return out;
    }
    static_assert((std::numeric_limits<T>::max_exponent10 - digits + 1 + big_step) / big_step < 20 || (words == 3 && (std::numeric_limits<T>::max_exponent10 - digits + 1 - wide_first) / wide_step < 96), "The tables of 2/pi must cover the largest exponent");
    trig_reduce_big<words, trig_traits<T>::bin_frac>(m, e, neg, out);
    return out;
}

// trig_prepare in N words for a first try, called only for decimal64_t and decimal128_t: false for a tiny x and
// |x| >= 10^19. frexp10 gives m of precision_v<T> digits. need is as in trig_reduce_binary.
template <typename T, int N>
constexpr auto trig_prepare_try(const T x, trig_arg<N>& out, const unsigned need = 3U) noexcept -> bool
{
    using sig_type = fx_digits_t<N>;
    constexpr int sd {sig_digits(N)};
    constexpr int prec {precision_v<T>};
    const bool neg {signbit(x)};
    int e {};
    const auto m {frexp10(neg ? -x : x, &e)};
    if (m == 0U || prec + e <= -fx_tiny_digits(prec))
    {
        return false;
    }
    if (prec + e > 19)
    {
        // One word leaves fixed false for a fraction below 2^-58.
        trig_reduce_big<N, N + 1>(m, e, neg, out, need);
        return fx_is(N == 1) ? out.fixed : out.k <= 52;
    }
    const auto sig {static_cast<sig_type>(m) * pow10(static_cast<sig_type>(sd - prec))};
    const int k {(sd - prec) - e};
    if (k > sd || (k == sd && sig <= static_cast<sig_type>(quarter_pi_digits(sd))))
    {
        out.sig = sig;
        out.k = k;
        out.neg = neg;
        return true;
    }

    // In two words, m < 10^34 gives x an error below 2^-180, and k <= 52 gives r >= 2^-50: then the relative error
    // of r is below 2^-129.
    trig_reduce_binary<N, N + 1>(m, e, neg, out, need);
    return N == 1 || out.k <= 52;
}

} // namespace trig
} // namespace detail
} // namespace decimal
} // namespace boost

#endif // BOOST_DECIMAL_DETAIL_CMATH_IMPL_TRIG_REDUCE_HPP
