// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// Checks the shared fixed-point operations against schoolbook arithmetic on 32-bit digits

#include <boost/decimal.hpp>
#include <boost/decimal/detail/cmath/impl/fixed_point_log.hpp>
#include <boost/core/lightweight_test.hpp>
#include <cstdint>
#include <iostream>
#include <limits>

using namespace boost::decimal;
using boost::int128::uint128_t;
using detail::fx;

namespace {

// A little-endian integer, long enough for the full product of five words
struct big
{
    std::uint32_t d[22];
};

std::uint64_t g_state {UINT64_C(0x9E3779B97F4A7C15)};

auto next_word() -> std::uint64_t
{
    g_state ^= g_state << 13U;
    g_state ^= g_state >> 7U;
    g_state ^= g_state << 17U;
    return g_state;
}

// A word of random bits, or one with long runs of ones and zeros for carries and borrows
auto next_pattern() -> std::uint64_t
{
    const auto kind {next_word() % 4U};
    return kind == 0U ? UINT64_MAX : kind == 1U ? 0U : kind == 2U ? UINT64_MAX << (next_word() % 64U) : next_word();
}

template <int N>
auto to_big(const fx<N>& a) -> big
{
    big r {};
    for (int i {}; i < N; ++i)
    {
        r.d[2 * i] = static_cast<std::uint32_t>(a.w[i]);
        r.d[2 * i + 1] = static_cast<std::uint32_t>(a.w[i] >> 32U);
    }
    return r;
}

template <int N>
auto to_big(const detail::fx_wide<N>& a) -> big
{
    big r {};
    for (int i {}; i <= N; ++i)
    {
        r.d[2 * i] = static_cast<std::uint32_t>(a.w[i]);
        r.d[2 * i + 1] = static_cast<std::uint32_t>(a.w[i] >> 32U);
    }
    return r;
}

// a of at most six words times b of at most five words
auto big_product(const big& a, const big& b) -> big
{
    big r {};
    for (int i {}; i < 12; ++i)
    {
        std::uint64_t c {};
        for (int j {}; j < 10; ++j)
        {
            c += static_cast<std::uint64_t>(a.d[i]) * b.d[j] + r.d[i + j];
            r.d[i + j] = static_cast<std::uint32_t>(c);
            c >>= 32U;
        }
        r.d[i + 10] = static_cast<std::uint32_t>(c);
    }
    return r;
}

// a * n, for a product that fits
auto big_times(const big& a, const std::uint32_t n) -> big
{
    big r {};
    std::uint64_t c {};
    for (int i {}; i < 22; ++i)
    {
        c += static_cast<std::uint64_t>(a.d[i]) * n;
        r.d[i] = static_cast<std::uint32_t>(c);
        c >>= 32U;
    }
    return r;
}

auto big_plus(const big& a, const big& b) -> big
{
    big r {};
    std::uint64_t c {};
    for (int i {}; i < 22; ++i)
    {
        c += static_cast<std::uint64_t>(a.d[i]) + b.d[i];
        r.d[i] = static_cast<std::uint32_t>(c);
        c >>= 32U;
    }
    return r;
}

auto big_shr(const big& a, const int bits) -> big
{
    big r {};
    const int words {bits / 32};
    const auto s {static_cast<unsigned>(bits % 32)};
    for (int i {}; i + words < 22; ++i)
    {
        const std::uint64_t low {a.d[i + words]};
        const std::uint64_t high {i + words + 1 < 22 ? a.d[i + words + 1] : 0U};
        r.d[i] = static_cast<std::uint32_t>(((high << 32U) | low) >> s);
    }
    return r;
}

auto big_bit(const int bit) -> big
{
    big r {};
    r.d[bit / 32] = UINT32_C(1) << static_cast<unsigned>(bit % 32);
    return r;
}

auto big_less(const big& a, const big& b) -> bool
{
    for (int i {21}; i >= 0; --i)
    {
        if (a.d[i] != b.d[i])
        {
            return a.d[i] < b.d[i];
        }
    }
    return false;
}

// a - b for a >= b
auto big_minus(const big& a, const big& b) -> big
{
    big r {};
    std::uint64_t borrow {};
    for (int i {}; i < 22; ++i)
    {
        const std::uint64_t t {static_cast<std::uint64_t>(a.d[i]) - b.d[i] - borrow};
        r.d[i] = static_cast<std::uint32_t>(t);
        borrow = (t >> 32U) & 1U;
    }
    return r;
}

// Whether the low digits of a and b are equal: sums and differences of wide values drop the words above
auto big_same(const big& a, const big& b, const int digits = 22) -> bool
{
    for (int i {}; i < digits; ++i)
    {
        if (a.d[i] != b.d[i])
        {
            return false;
        }
    }
    return true;
}

// A value below 2, in which the two integer bits of the top word leave a product below 4
template <int N>
auto next_fx() -> fx<N>
{
    fx<N> r {};
    for (int i {}; i < N; ++i)
    {
        r.w[i] = next_pattern();
    }
    r.w[N - 1] >>= 2U;
    return r;
}

// fx_mul leaves out less than 4(N - 1) units and then truncates, so its floor is at most 4(N - 1) units below that of
// the full product, and in one word equal
template <int N>
void test_mul()
{
    for (int i {}; i < 4000; ++i)
    {
        const auto a {next_fx<N>()};
        const auto b {next_fx<N>()};
        const auto r {detail::fx_mul(a, b)};
        const auto floor_product {big_shr(big_product(to_big(a), to_big(b)), 64 * N - 2)};
        BOOST_TEST(!big_less(floor_product, to_big(r)));
        const auto diff {big_minus(floor_product, to_big(r))};
        big limit {};
        limit.d[0] = 4U * static_cast<std::uint32_t>(N - 1) + 1U;
        BOOST_TEST(big_less(diff, limit));
    }
}

// Words past the top word of a sum or a difference are dropped, so these compare modulo 2^(64N)
template <int N>
void test_add_sub()
{
    for (int i {}; i < 4000; ++i)
    {
        const auto a {next_fx<N>()};
        const auto b {next_fx<N>()};
        const auto sum {detail::fx_add(a, b)};
        std::uint64_t carry {};
        for (int k {}; k < N; ++k)
        {
            const std::uint64_t low {(a.w[k] & UINT32_MAX) + (b.w[k] & UINT32_MAX) + carry};
            const std::uint64_t high {(a.w[k] >> 32U) + (b.w[k] >> 32U) + (low >> 32U)};
            BOOST_TEST_EQ(sum.w[k], (high << 32U) | (low & UINT32_MAX));
            carry = high >> 32U;
        }
        const auto back {detail::fx_sub(sum, b)};
        for (int k {}; k < N; ++k)
        {
            BOOST_TEST_EQ(back.w[k], a.w[k]);
        }
    }
}

// |d * fx_recip(d) - 1| is below 2^(1 - 60N) for 1/2 <= d < 2
template <int N>
void test_recip()
{
    for (int i {}; i < 2000; ++i)
    {
        auto d {next_fx<N>()};
        d.w[N - 1] |= UINT64_C(1) << 61U;
        const auto r {detail::fx_recip(d)};
        const auto product {big_product(to_big(d), to_big(r))};
        const int one_bit {2 * (64 * N - 2)};
        const auto one {big_bit(one_bit)};
        const auto err {big_less(product, one) ? big_minus(one, product) : big_minus(product, one)};
        BOOST_TEST(big_less(err, big_bit(one_bit + 1 - 60 * N)));
    }
}

// 1 / sqrt(d) in N words for d at both ends of each interval of the table guess, which includes d = 1, 2 - u, 2 and
// 4 - u for the last unit u, and for random d in [1, 4): |1 - d r^2| is below 2^(bits - 64N). The largest values of
// these arguments are 2^(b - 64N) with b = 5, 8, 6, 7 and 6 for one to five words, and bits is one more.
template <int N>
void test_rsqrt()
{
    constexpr int bits {N == 1 ? 6 : N == 2 ? 9 : N == 3 ? 7 : N == 4 ? 8 : 7};
    const int one_bit {2 * (64 * N - 2)};
    const auto one {big_bit(one_bit)};
    const auto check = [&](const fx<N>& d)
    {
        const auto r {detail::fx_rsqrt(d)};
        // d r^2 with the low 64N - 2 bits of d r cut, which is below 2^-(64N - 2) off
        const auto product {big_product(big_shr(big_product(to_big(d), to_big(r)), 64 * N - 2), to_big(r))};
        const auto err {big_less(product, one) ? big_minus(one, product) : big_minus(product, one)};
        BOOST_TEST(big_less(err, big_bit(one_bit + bits - 64 * N)));
    };
    for (std::uint64_t i {}; i < 256U; ++i)
    {
        // The index is the 7 bits below the leading one, at bit 62 for d < 2 and at bit 63 above
        const std::uint64_t h {i >> 7U};
        fx<N> d {};
        d.w[N - 1] = (UINT64_C(1) << (62U + h)) | ((i & 127U) << (55U + h));
        check(d);
        d.w[N - 1] |= (UINT64_C(1) << (55U + h)) - 1U;
        for (int k {}; k < N - 1; ++k)
        {
            d.w[k] = UINT64_MAX;
        }
        check(d);
    }
    for (int i {}; i < 2000; ++i)
    {
        auto d {next_fx<N>()};
        d.w[N - 1] = (d.w[N - 1] >> 1U) | (UINT64_C(1) << 62U);
        if ((i & 1) != 0)
        {
            d.w[N - 1] |= UINT64_C(1) << 63U;
        }
        check(d);
    }
}

// Each boundary of fx_near_boundary, at each digit count of sig
void test_near_boundary()
{
    const uint128_t p36 {detail::pow10(static_cast<uint128_t>(36))};
    const std::uint64_t ms[3] {UINT64_C(500), UINT64_C(5000), UINT64_C(50000)};
    for (int len {}; len < 3; ++len)
    {
        const auto m {ms[len]};
        const uint128_t base {p36 * (len == 0 ? UINT64_C(1) : len == 1 ? UINT64_C(10) : UINT64_C(100))};
        const uint128_t k {base / m + 12345U};
        const std::uint64_t w {8U};
        const std::uint64_t offsets[8] {0U, 1U, w - 1U, w, m - w - 1U, m - w, m - w + 1U, m - 1U};
        for (const auto offset : offsets)
        {
            const bool expected {offset < w || offset > m - w};
            BOOST_TEST_EQ(detail::fx_near_boundary(k * m + offset, w), expected);
        }
    }
}

// fx_near_rounding with the next 64 bits of the fraction: open only at a digit rest of 0 with a fraction below w, or at
// m - 1 with a fraction above ~w. The digits have 37, 38 and 39 digits, at the smallest and the largest of each count,
// which is below 2^128 for 39 digits.
void test_near_rounding()
{
    const std::uint64_t ms[3] {UINT64_C(500), UINT64_C(5000), UINT64_C(50000)};
    const std::uint64_t w {UINT64_C(1) << 40U};
    for (int len {}; len < 3; ++len)
    {
        const auto m {ms[len]};
        const uint128_t low {detail::pow10(static_cast<uint128_t>(36 + len))};
        const uint128_t top {len < 2 ? low * 10U : (std::numeric_limits<uint128_t>::max)() / m * m};
        const uint128_t bases[2] {low, top - m};
        for (const auto base : bases)
        {
            BOOST_TEST(detail::fx_near_rounding(base, w - 1U, w));
            BOOST_TEST(!detail::fx_near_rounding(base, w, w));
            BOOST_TEST(detail::fx_near_rounding(base, 0U, w));
            BOOST_TEST(detail::fx_near_rounding(base + m - 1U, ~w + 1U, w));
            BOOST_TEST(!detail::fx_near_rounding(base + m - 1U, ~w, w));
            BOOST_TEST(detail::fx_near_rounding(base + m - 1U, UINT64_MAX, w));
            BOOST_TEST(!detail::fx_near_rounding(base + 1U, 0U, w));
            BOOST_TEST(!detail::fx_near_rounding(base + m - 2U, UINT64_MAX, w));
        }
    }

    // The window units at the limits of the exponent: 2 at k = 0, and 10^38 * 2^(bits - 126) times 10^(k - 38) above 38
    BOOST_TEST_EQ(detail::fx_error_units(0, 6U), 2U);
    BOOST_TEST_EQ(detail::fx_error_units(37, 6U), static_cast<std::uint64_t>(detail::pow10(static_cast<uint128_t>(37)) >> 120U) + 2U);
    const auto u38 {static_cast<std::uint64_t>(detail::pow10(static_cast<uint128_t>(38)) >> 73U) + 1U};
    BOOST_TEST_EQ(detail::fx_error_units(38, 53U), u38 + 1U);
    BOOST_TEST_EQ(detail::fx_error_units(41, 53U), u38 * 1000U + 1U);
    BOOST_TEST(u38 * 1000U > u38);
}

#ifndef BOOST_DECIMAL_NO_CONSTEVAL_DETECTION
constexpr rounding_mode all_modes[5] {rounding_mode::fe_dec_to_nearest, rounding_mode::fe_dec_upward, rounding_mode::fe_dec_downward,
                                      rounding_mode::fe_dec_to_nearest_from_zero, rounding_mode::fe_dec_toward_zero};
#else
constexpr rounding_mode all_modes[1] {rounding_mode::fe_dec_to_nearest};
#endif

auto is_nearest(const rounding_mode mode) -> bool
{
    return mode == rounding_mode::fe_dec_to_nearest || mode == rounding_mode::fe_dec_to_nearest_from_zero;
}

// fx_near_boundary_mode in each mode for decimal128_t: the odd multiples of m for the nearest modes, else the even ones, and for the
// nearest modes also the power of 10 at the bottom of each digit count, an even multiple
void test_near_boundary_mode()
{
    const uint128_t p36 {detail::pow10(static_cast<uint128_t>(36))};
    const std::uint64_t ms[3] {UINT64_C(500), UINT64_C(5000), UINT64_C(50000)};
    const std::uint64_t w {8U};
    for (const auto mode : all_modes)
    {
        fesetround(mode);
        const bool nearest {is_nearest(mode)};
        for (int len {}; len < 3; ++len)
        {
            const auto m {ms[len]};
            const uint128_t base {p36 * (len == 0 ? UINT64_C(1) : len == 1 ? UINT64_C(10) : UINT64_C(100))};
            for (const bool odd : {false, true})
            {
                const uint128_t k {base / m + (odd ? 12347U : 12346U)};
                const std::uint64_t offsets[8] {0U, 1U, w - 1U, w, m - w - 1U, m - w, m - w + 1U, m - 1U};
                for (const auto offset : offsets)
                {
                    const bool expected {offset < w ? odd == nearest : offset > m - w && odd != nearest};
                    BOOST_TEST_EQ(detail::fx_near_boundary_mode<decimal128_t>(k * m + offset, w), expected);
                }
            }
            BOOST_TEST(detail::fx_near_boundary_mode<decimal128_t>(base + w - 1U, w));
            BOOST_TEST(!detail::fx_near_boundary_mode<decimal128_t>(base + w + 3U, w));
            // Fewer digits than 34 keep the boundaries of either parity
            BOOST_TEST(detail::fx_near_boundary_mode<decimal64_t>(base + 2U * m, w));
        }
    }
    fesetround(rounding_mode::fe_dec_to_nearest);
}

// fx_try_round_mode in each mode for 19 digits: it rounds only away from the boundaries of the mode, and then as the
// value just above the digits rounds
template <typename T>
void test_try_round_mode()
{
    const std::uint64_t unit {detail::pow10(static_cast<std::uint64_t>(18 - detail::precision_v<T>))};
    const std::uint64_t p18 {detail::pow10(static_cast<std::uint64_t>(18))};
    const std::uint64_t w {8U};
    for (const auto mode : all_modes)
    {
        fesetround(mode);
        const bool nearest {is_nearest(mode)};
        for (const bool odd : {false, true})
        {
            const std::uint64_t k {2U * p18 / (5U * unit) + (odd ? 12347U : 12346U)};
            const std::uint64_t offsets[6] {0U, w - 1U, w, 5U * unit - w, 5U * unit - w + 1U, 5U * unit - 1U};
            for (const auto offset : offsets)
            {
                const std::uint64_t sig {k * 5U * unit + offset};
                const bool near {offset < w ? odd == nearest : offset > 5U * unit - w && odd != nearest};
                T out {};
                BOOST_TEST_EQ(detail::fx_try_round_mode(sig, -40, false, w, out), !near);
                if (!near)
                {
                    const bool up {mode == rounding_mode::fe_dec_upward || (nearest && sig % (10U * unit) >= 5U * unit)};
                    BOOST_TEST_EQ(out, (T {sig / (10U * unit) + (up ? 1U : 0U), -40 + 19 - detail::precision_v<T>}));
                }
            }
        }
        T out {};
        BOOST_TEST(!detail::fx_try_round_mode(p18 + w - 1U, -40, false, w, out));
        BOOST_TEST(detail::fx_try_round_mode(p18 + w + 3U, -40, false, w, out));
    }
    fesetround(rounding_mode::fe_dec_to_nearest);
}

// fx_round takes a sig that truncates an inexact value, so the rest of a digit string is never exactly zero or a half
template <typename T>
void test_round(const rounding_mode mode, const uint128_t& q, const int digits, const unsigned rest_case, const bool neg)
{
    const int k {digits - detail::precision_v<T>};
    const uint128_t scale {detail::pow10(static_cast<uint128_t>(k))};
    const uint128_t half {scale / 2U};
    const uint128_t rest {rest_case == 0U ? uint128_t {0U} : rest_case == 1U ? half - 1U : rest_case == 2U ? half : scale - 1U};
    const uint128_t sig {q * scale + rest};
    const bool up {mode == rounding_mode::fe_dec_upward ? !neg
                   : mode == rounding_mode::fe_dec_downward ? neg
                   : mode == rounding_mode::fe_dec_toward_zero ? false
                   : rest >= half};
    BOOST_TEST_EQ(detail::fx_round<T>(sig, -5, neg), (T {q + (up ? 1U : 0U), k - 5, neg}));
}

template <typename T>
void test_round_all()
{
    const int p {detail::precision_v<T>};
    const uint128_t top {detail::pow10(static_cast<uint128_t>(p)) - 1U};
    const uint128_t mid {detail::pow10(static_cast<uint128_t>(p - 1)) + 12345U};
    #ifndef BOOST_DECIMAL_NO_CONSTEVAL_DETECTION
    const rounding_mode modes[5] {rounding_mode::fe_dec_to_nearest, rounding_mode::fe_dec_upward, rounding_mode::fe_dec_downward,
                                  rounding_mode::fe_dec_to_nearest_from_zero, rounding_mode::fe_dec_toward_zero};
    #else
    const rounding_mode modes[1] {rounding_mode::fe_dec_to_nearest};
    #endif
    for (const auto mode : modes)
    {
        fesetround(mode);
        for (int digits {37}; digits <= 38; ++digits)
        {
            for (unsigned rest_case {}; rest_case < 4U; ++rest_case)
            {
                for (const bool neg : {false, true})
                {
                    test_round<T>(mode, mid, digits, rest_case, neg);
                    test_round<T>(mode, top, digits, rest_case, neg);
                }
            }
        }
    }
    fesetround(rounding_mode::fe_dec_to_nearest);
}

// A sig next to the subnormals rounds to lo or lo + 1 times the smallest subnormal. The maximum sig ends in 5.
template <typename T, typename U>
void test_round_tiny(const U sig, const int e, const std::uint64_t lo, const bool above_half)
{
    #ifndef BOOST_DECIMAL_NO_CONSTEVAL_DETECTION
    const rounding_mode modes[5] {rounding_mode::fe_dec_to_nearest, rounding_mode::fe_dec_upward, rounding_mode::fe_dec_downward,
                                  rounding_mode::fe_dec_to_nearest_from_zero, rounding_mode::fe_dec_toward_zero};
    #else
    const rounding_mode modes[1] {rounding_mode::fe_dec_to_nearest};
    #endif
    for (const auto mode : modes)
    {
        fesetround(mode);
        for (const bool neg : {false, true})
        {
            const bool up {mode == rounding_mode::fe_dec_upward ? !neg
                           : mode == rounding_mode::fe_dec_downward ? neg
                           : mode == rounding_mode::fe_dec_toward_zero ? false
                           : above_half};
            BOOST_TEST_EQ(detail::fx_round<T>(sig, e, neg), (T {lo + (up ? 1U : 0U), detail::etiny_v<T>, neg}));
        }
    }
    fesetround(rounding_mode::fe_dec_to_nearest);
}

void test_round_tiny_all()
{
    const auto u64_max {(std::numeric_limits<std::uint64_t>::max)()};
    const auto u128_max {(std::numeric_limits<uint128_t>::max)()};
    test_round_tiny<decimal32_t>(u64_max, -120, 1U, true);
    test_round_tiny<decimal32_t>(UINT64_C(2500000000000000000), -119, 2U, true);
    test_round_tiny<decimal32_t>(UINT64_C(15000000000000000000), -121, 0U, false);
    test_round_tiny<decimal32_t>(u128_max, -139, 3U, false);
    test_round_tiny<decimal64_t>(u128_max, -436, 3U, false);
    test_round_tiny<decimal128_t>(u128_max, -6214, 3U, false);
    test_round_tiny<decimal128_t>(uint128_t {UINT64_C(25)} * detail::pow10(static_cast<uint128_t>(37)), -6214, 2U, true);
}

// A wide value of N + 1 words with top_bits bits in the top word, so that 64 bits give both signs
template <int N>
auto next_wide(const unsigned top_bits) -> detail::fx_wide<N>
{
    detail::fx_wide<N> r {};
    for (int i {}; i <= N; ++i)
    {
        r.w[i] = next_pattern();
    }
    r.w[N] = top_bits == 0U ? 0U : r.w[N] >> (64U - top_bits);
    return r;
}

// The sums, differences and negations in two's complement, modulo 2^(64(N + 1))
template <int N>
void test_wide_add()
{
    const int digits {2 * (N + 1)};
    for (int i {}; i < 4000; ++i)
    {
        const auto a {next_wide<N>(64U)};
        const auto b {next_wide<N>(64U)};
        BOOST_TEST(big_same(to_big(detail::fx_wide_add(a, b)), big_plus(to_big(a), to_big(b)), digits));
        BOOST_TEST(big_same(to_big(detail::fx_wide_add(a, b, false)), big_plus(to_big(a), to_big(b)), digits));
        BOOST_TEST(big_same(to_big(detail::fx_wide_add(a, b, true)), big_minus(to_big(a), to_big(b)), digits));
        const auto minus_a {big_minus(big {}, to_big(a))};
        BOOST_TEST(big_same(to_big(detail::fx_wide_negate(a)), minus_a, digits));
        bool neg {};
        const auto abs_a {detail::fx_wide_abs(a, neg)};
        BOOST_TEST_EQ(neg, (a.w[N] >> 63U) != 0U);
        BOOST_TEST(big_same(to_big(abs_a), neg ? minus_a : to_big(a), digits));
    }
}

// The shifts move bits over the word boundaries, fx_wide_mul is the floor of the full product, and fx_wide_int and
// fx_widen keep the scale of fx<N>
template <int N>
void test_wide_shift_mul()
{
    for (int i {}; i < 4000; ++i)
    {
        const auto s {static_cast<unsigned>(1U + next_word() % 63U)};
        const auto low {next_wide<N>(s)};
        BOOST_TEST(big_same(to_big(detail::fx_wide_shr(low, s)), big_shr(to_big(low), static_cast<int>(s))));

        const auto fits {next_wide<N>(63U - s)};
        const auto up {detail::fx_wide_shl(fits, s)};
        BOOST_TEST(big_same(big_shr(to_big(up), static_cast<int>(s)), to_big(fits)));
        BOOST_TEST_EQ(up.w[0] << (64U - s), UINT64_C(0));

        const auto a {next_wide<N>(61U)};
        const auto c {next_fx<N>()};
        const auto product {big_shr(big_product(to_big(a), to_big(c)), 64 * N - 2)};
        BOOST_TEST(big_same(to_big(detail::fx_wide_mul(a, c)), product));

        const auto n {next_pattern()};
        big n_big {};
        n_big.d[0] = static_cast<std::uint32_t>(n);
        n_big.d[1] = static_cast<std::uint32_t>(n >> 32U);
        const auto whole {to_big(detail::fx_wide_int<N>(n))};
        BOOST_TEST(big_same(big_shr(whole, 64 * N - 2), n_big));
        BOOST_TEST(big_same(whole, big {}, 2 * N - 2));
        BOOST_TEST_EQ(whole.d[2 * N - 2], UINT32_C(0));
        BOOST_TEST_EQ(whole.d[2 * N - 1] << 2U, UINT32_C(0));
        BOOST_TEST(big_same(to_big(detail::fx_widen(c)), to_big(c)));
    }
}

// fx_wide_digits gives floor(|v| * 10^k) with 37 or 38 digits, or 18 or 19 in one word, for |v| of each size from
// 2^-9 to 2^63, and flips neg for v < 0
template <int N>
void test_wide_digits()
{
    using digits_type = detail::fx_digits_t<N>;
    const digits_type low {detail::pow10(static_cast<digits_type>(detail::fx_scale10(N) - 1))};
    for (int i {}; i < 4000; ++i)
    {
        // The integer part stays below 2^63, which has the 19 digits of one word
        auto v {next_wide<N>(static_cast<unsigned>(next_word() % 62U))};
        if (v.w[N] == 0U && (v.w[N - 1] >> 53U) == 0U)
        {
            v.w[N - 1] |= UINT64_C(1) << (53U + next_word() % 11U);
        }
        for (const bool flip : {false, true})
        {
            for (const bool start : {false, true})
            {
                bool neg {start};
                int exp10 {};
                std::uint64_t rest {};
                const auto digits {detail::fx_wide_digits(flip ? detail::fx_wide_negate(v) : v, neg, exp10, rest, 5)};
                BOOST_TEST_EQ(neg, start != flip);
                BOOST_TEST(digits >= low && digits / 100U < low);

                auto scaled {to_big(v)};
                for (int k {exp10}; k < 5; ++k)
                {
                    scaled = big_times(scaled, 10U);
                }
                const boost::int128::uint128_t wide_digits {digits};
                big digits_big {};
                digits_big.d[0] = static_cast<std::uint32_t>(wide_digits.low);
                digits_big.d[1] = static_cast<std::uint32_t>(wide_digits.low >> 32U);
                digits_big.d[2] = static_cast<std::uint32_t>(wide_digits.high);
                digits_big.d[3] = static_cast<std::uint32_t>(wide_digits.high >> 32U);
                BOOST_TEST(exp10 <= 5);
                BOOST_TEST(big_same(big_shr(scaled, 64 * N - 2), digits_big));
                if (N == 1)
                {
                    BOOST_TEST_EQ(rest, (std::uint64_t {scaled.d[0]} | (std::uint64_t {scaled.d[1]} << 32U)) << 2U);
                }
            }
        }
    }
}

template <int N>
auto same(const fx<N>& a, const fx<N>& b) -> bool
{
    for (int i {}; i < N; ++i)
    {
        if (a.w[i] != b.w[i])
        {
            return false;
        }
    }
    return true;
}

// The top M words of v, rounded down, or to nearest with half a unit of these words more
template <int M, int N>
auto top(fx<N> v, const bool nearest = false) -> fx<M>
{
    if (nearest)
    {
        fx<N> half {};
        half.w[N - M - 1] = UINT64_C(1) << 63U;
        v = detail::fx_add(v, half);
    }
    return detail::fx_top<M>(v);
}

// ln(one / r[i]) from the series of the five-word value, rounded down
template <std::size_t M>
void test_log_table(const std::uint32_t (&r)[M], const fx<3> (&l)[M], const std::uint64_t one)
{
    for (std::size_t i {}; i < M; ++i)
    {
        BOOST_TEST(same(top<3>(detail::log_detail::log_atanh_ratio<5>(one - r[i], one + r[i])), l[i]));
    }
}

// The tables of log are the series values of the five-word path: rounded down, and to nearest for the third step
void test_log_tables()
{
    using namespace detail::log_detail;
    using table = detail::fx_table;

    // Each factor is the smallest that keeps the product of its step at 1 or more
    for (std::uint64_t i {}; i < 16U; ++i)
    {
        BOOST_TEST_EQ(table::log_r1[i], (UINT64_C(4096) + 15U + i) / (16U + i));
        BOOST_TEST_EQ(table::log_r2[i], (UINT64_C(16777216) + 255U + i) / (256U + i));
    }
    test_log_table(table::log_r1, table::log_l1, UINT64_C(1) << 8U);
    test_log_table(table::log_r2, table::log_l2, UINT64_C(1) << 16U);
    // The third step has its factors as the difference from 2^24, and a table for each word of its values, which are
    // rounded to nearest. The factor is the ceiling (2^40 - 1) / (2^16 + k) + 1: with 2^40 + 2^16 - 1 + k in the
    // numerator, GCC 9 for ARM64 addresses the tables from that sum, with an offset that the linker cannot reach.
    for (std::size_t k {}; k < 256U; ++k)
    {
        const std::uint64_t r {(UINT64_C(1) << 24U) - table::log_d3[k]};
        BOOST_TEST_EQ(r, ((UINT64_C(1) << 40U) - 1U) / (65536U + k) + 1U);
        BOOST_TEST_EQ(log_r3(k), r);
        const detail::fx<3> l {{table::log_l3_w0[k], table::log_l3_w1[k], table::log_l3_w2[k]}};
        BOOST_TEST(same(top<3>(log_atanh_ratio<5>((UINT64_C(1) << 24U) - r, (UINT64_C(1) << 24U) + r), true), l));
        BOOST_TEST(same(log_l3<3>(k), l));
        BOOST_TEST(same(log_l3<2>(k), top<2>(l)));
        BOOST_TEST_EQ(log_l3<1>(k).w[0], l.w[2]);
    }

    // ln 2 = 2 atanh(1/3) and ln 10 = 3 ln 2 + 2 atanh(1/9), 1 / ln 10 = (1 / (ln 10 / 2)) / 2 and
    // 1 / ln 2 = 2 / (2 ln 2) from a division of a divisor in [1, 2), in six words
    const auto ln2 {log_atanh_ratio<6>(1U, 3U)};
    const auto ln10 {detail::fx_add(detail::fx_mul_small(ln2, 3U), log_atanh_ratio<6>(1U, 9U))};
    const auto log10_e {detail::fx_shr(detail::fx_recip(detail::fx_shr(ln10, 1U)), 1U)};
    const auto log2_e {detail::fx_shl(detail::fx_recip(detail::fx_shl(ln2, 1U)), 1U)};
    BOOST_TEST(same(ln2, table::ln2_wide));
    BOOST_TEST(same(ln10, table::ln10_wide));
    BOOST_TEST(same(log10_e, table::log10_e_wide));
    BOOST_TEST(same(log2_e, table::log2_e_wide));
    BOOST_TEST(same(detail::fx_mul(ln2, log10_e), table::log10_2_wide));
    BOOST_TEST(same(detail::fx_mul(ln10, log2_e), table::log2_10_wide));
    BOOST_TEST(same(top<4>(ln2), table::ln2));
    BOOST_TEST(same(top<4>(ln10), table::ln10));
    BOOST_TEST(same(top<4>(log10_e), table::log10_e));
    BOOST_TEST(same(top<3>(log2_e), table::log2_e));
    BOOST_TEST(same(top<4>(table::log10_2_wide), table::log10_2));
    BOOST_TEST(same(top<4>(table::log2_10_wide), table::log2_10));
    BOOST_TEST(same(log_factor<5>(log_base::ten), top<5>(log10_e)));
    BOOST_TEST(same(log_factor<5>(log_base::two), top<5>(log2_e)));

    for (std::uint64_t n {1}; n < 12U; ++n)
    {
        BOOST_TEST(same(detail::fx_ratio<3>(1U, n + 1U), table::log_inv[n]));
    }
    for (std::uint64_t n {1}; n < 12U; ++n)
    {
        BOOST_TEST(same(detail::fx_ratio<3>(1U, 2U * n + 1U), table::inv_odd[n]));
    }

    // The coefficients of asinh: binomial(2n, n) / (4^n (2n + 1)), rounded down, from a long division of the integer
    // binomial(2n, n) * 2^190 in words
    std::uint64_t binomial {1U};
    for (std::uint64_t n {}; n < 12U; ++n)
    {
        if (n > 0U)
        {
            binomial = binomial * (4U * n - 2U) / n;
        }
        const std::uint64_t d {(UINT64_C(1) << (2U * n)) * (2U * n + 1U)};
        const std::uint64_t num[4] {binomial >> 2U, binomial << 62U, 0U, 0U};
        uint128_t rem {};
        detail::fx<3> expected {};
        for (int i {}; i < 4; ++i)
        {
            const uint128_t cur {(rem << 64U) | uint128_t {num[i]}};
            const auto q {static_cast<std::uint64_t>(cur / d)};
            rem = cur % d;
            if (i == 0)
            {
                BOOST_TEST_EQ(q, 0U);
            }
            else
            {
                expected.w[3 - i] = q;
            }
        }
        BOOST_TEST(same(expected, table::asinh_coeff[n]));
    }
}

// A significand of p digits
auto next_sig(const int p) -> uint128_t
{
    const auto low {detail::pow10(static_cast<uint128_t>(p - 1))};
    return low + uint128_t {next_word() >> 8U, next_word()} % (low * 9U);
}

// An exponent from low to high
auto next_exp(const int low, const int high) -> int
{
    return low + static_cast<int>(next_word() % static_cast<std::uint64_t>(high - low + 1));
}

// The argument of an error test, which test_wide_error prints where the test fails. The coefficient is a reference, as
// a member of type uint128_t pads the struct to its alignment.
struct error_case
{
    const char* func;
    const uint128_t& sig;
    int exp;
};

// r of N words is within [low, high] units of its last bit of the value of five words
template <int N>
void test_wide_error(const error_case& c, const detail::fx_wide<N>& r, const detail::fx_wide<5>& ref, const double low, const double high)
{
    std::uint64_t d[6] {};
    std::uint64_t borrow {};
    for (int i {}; i <= N; ++i)
    {
        const auto a {r.w[i]};
        const auto b {ref.w[5 - N + i]};
        d[i] = a - b - borrow;
        borrow = (a < b || (a == b && borrow != 0U)) ? 1U : 0U;
    }
    const bool negative {(d[0] >> 63U) != 0U};
    bool small {true};
    for (int i {1}; i <= N; ++i)
    {
        small = small && d[i] == (negative ? UINT64_MAX : UINT64_C(0));
    }
    // d[0] as a signed count of units, with no conversion of a value above INT64_MAX to a signed type. The word of ref
    // below the words of r is the fraction of a unit.
    const double units {negative ? -static_cast<double>(~d[0] + 1U) : static_cast<double>(d[0])};
    const auto e {units - static_cast<double>(ref.w[4 - N]) / 18446744073709551616.0};
    const bool ok {small && e >= low && e <= high};
    BOOST_TEST(ok);
    if (!ok)
    {
        std::cerr << c.func << " of " << c.sig << "e" << c.exp << " in " << N
                  << " words: error " << (small ? e : 0.0) << (small ? "" : " (beyond one word)") << " units, limits [" << low << ", " << high << "]\n";
    }
}

// The values of N words of log(sig * 10^e) are within the error limits of the tries of log_fixed, where a try serves
// the argument: one word for decimal64_t, and two and three words for decimal128_t
void test_log_error(const uint128_t& s16, const int e16, const uint128_t& s34, const int e34)
{
    using namespace detail::log_detail;
    constexpr log_base bases[] {log_base::e, log_base::ten, log_base::two};
    constexpr double low[] {-9.1, -5.8, -13.0};
    constexpr double high[] {2.1, 0.0, 1.1};
    constexpr const char* names[] {"ln", "log10", "log2"};
    for (int b {}; b < 3; ++b)
    {
        if (log_first_try_far(s16, e16, 16, bases[b]))
        {
            test_wide_error({names[b], s16, e16}, log_wide_of<1>(s16, e16, bases[b]), log_wide_of<5>(s16, e16, bases[b]), low[b], high[b]);
        }
        const auto ref {log_wide_of<5>(s34, e34, bases[b])};
        if (log_first_try_far(s34, e34, 34, bases[b]))
        {
            test_wide_error({names[b], s34, e34}, log_wide_of<2>(s34, e34, bases[b]), ref, -64.0, 64.0);
        }
        test_wide_error({names[b], s34, e34}, log_wide_of<3>(s34, e34, bases[b]), ref, -64.0, 64.0);
    }
}

// The limits 0.79, 0.9, 1.11 and 1.3 of the first try of log_fixed, with the argument at each limit and the one next
// below it, then arguments from 0.7 to 1.5, where the limits are, and from the full range
void test_log_errors()
{
    using namespace detail::log_detail;
    const auto u16 {detail::pow10(static_cast<uint128_t>(13))};
    const auto u34 {detail::pow10(static_cast<uint128_t>(31))};
    // The three digits of each limit, 1 where it is above 1, and if the first try serves the argument at the limit and
    // the one below it: for log10 in one word, then for the other cases
    constexpr struct { std::uint64_t digits; int above; bool ten_at; bool ten_below; bool at; bool below; } limits[] {
        {790U, 0, false, true, true, true}, {900U, 0, false, false, false, true},
        {111U, 1, false, false, true, false}, {130U, 1, true, false, true, true}};
    for (const auto& l : limits)
    {
        const auto s16 {u16 * l.digits};
        const auto s34 {u34 * l.digits};
        const int e16 {l.above - 16};
        const int e34 {l.above - 34};
        BOOST_TEST_EQ(log_first_try_far(s16, e16, 16, log_base::ten), l.ten_at);
        BOOST_TEST_EQ(log_first_try_far(s16 - 1U, e16, 16, log_base::ten), l.ten_below);
        for (const auto base : {log_base::e, log_base::two})
        {
            BOOST_TEST_EQ(log_first_try_far(s16, e16, 16, base), l.at);
            BOOST_TEST_EQ(log_first_try_far(s16 - 1U, e16, 16, base), l.below);
        }
        for (const auto base : {log_base::e, log_base::ten, log_base::two})
        {
            BOOST_TEST_EQ(log_first_try_far(s34, e34, 34, base), l.at);
            BOOST_TEST_EQ(log_first_try_far(s34 - 1U, e34, 34, base), l.below);
        }
        test_log_error(s16, e16, s34, e34);
        test_log_error(s16 - 1U, e16, s34 - 1U, e34);
    }
    for (int i {}; i < 400; ++i)
    {
        if (i % 2 == 0)
        {
            // From 1 to 1.5, or from 0.7 to 1
            const int above {(i / 2) % 2};
            const std::uint64_t first {above != 0 ? 100U : 700U};
            const std::uint64_t count {above != 0 ? 50U : 300U};
            const auto s16 {u16 * first + uint128_t {next_word() >> 8U, next_word()} % (u16 * count)};
            const auto s34 {u34 * first + uint128_t {next_word() >> 8U, next_word()} % (u34 * count)};
            test_log_error(s16, above - 16, s34, above - 34);
        }
        else
        {
            const auto s16 {next_sig(16)};
            const auto s34 {next_sig(34)};
            // Each draw on its own line, as the order of the arguments of a call is not specified
            const int e16 {next_exp(-398, 369)};
            const int e34 {next_exp(-6176, 6111)};
            test_log_error(s16, e16, s34, e34);
        }
    }
}

// The same for log1p_fixed: one word for decimal64_t with x >= 0.11 or x <= -0.1, and for decimal128_t two words
// for |x| >= 1/64, with half the limit below 0.1, and three words for |x| >= 1/256
void test_log1p_errors()
{
    using namespace detail::log_detail;
    for (int i {}; i < 400; ++i)
    {
        const bool neg {(next_word() & 1U) != 0U};
        const auto s16 {next_sig(16)};
        const int e16 {i % 3 == 0 ? next_exp(-17, -14) : next_exp(-17, 369)};
        if (!(neg && e16 + 16 > 0) && detail::decimal_at_least(s16, e16, 16, neg ? 10U : 11U, 0))
        {
            test_wide_error({neg ? "log1p of -x" : "log1p", s16, e16}, log1p_wide<1>(s16, e16, neg, 16), log1p_wide<5>(s16, e16, neg, 16), -9.1, 1.1);
        }
        const auto s34 {next_sig(34)};
        const int e34 {i % 3 == 0 ? next_exp(-37, -32) : next_exp(-37, 6111)};
        if (!(neg && e34 + 34 > 0) && !detail::decimal_tiny(s34, e34))
        {
            const auto ref {log1p_wide<5>(s34, e34, neg, 34)};
            if (!detail::decimal_tiny(s34, e34, 64U))
            {
                const double w {e34 + 34 < 0 ? 32.0 : 64.0};
                test_wide_error({neg ? "log1p of -x" : "log1p", s34, e34}, log1p_wide<2>(s34, e34, neg, 34), ref, -w, w);
            }
            test_wide_error({neg ? "log1p of -x" : "log1p", s34, e34}, log1p_wide<3>(s34, e34, neg, 34), ref, -64.0, 64.0);
        }
    }
}

// The same for atanh_fixed: one word for decimal64_t with |x| >= 0.1, and for decimal128_t two words for
// |x| >= 1/64, with a quarter of the limit below 0.1, and three words for |x| >= 1/256
void test_atanh_errors()
{
    using namespace detail::log_detail;
    for (int i {}; i < 400; ++i)
    {
        const auto s16 {next_sig(16)};
        test_wide_error({"atanh", s16, -16}, atanh_ln<1>(s16, -16), atanh_ln<5>(s16, -16), -5.6, 0.0);
        const auto s34 {next_sig(34)};
        const int e34 {next_exp(-37, -34)};
        if (!detail::decimal_tiny(s34, e34))
        {
            const auto ref {atanh_ln<5>(s34, e34)};
            if (!detail::decimal_tiny(s34, e34, 64U))
            {
                const double w {e34 + 34 < 0 ? 32.0 : 128.0};
                test_wide_error({"atanh", s34, e34}, atanh_ln<2>(s34, e34), ref, -w, w);
            }
            test_wide_error({"atanh", s34, e34}, atanh_ln<3>(s34, e34), ref, -128.0, 128.0);
        }
    }
}

// The same for asinh_fixed and acosh_fixed. asinh: one word for decimal64_t with |x| >= 0.11, and for decimal128_t
// two words for 1/64 <= |x| < 0.1 and for |x| >= 0.2, and three words for |x| >= 1/256. acosh: one word for
// x >= 1.1, two words for x >= 2, and three words for x >= 1 + 2^-15.
void test_asinh_acosh_errors()
{
    using namespace detail::log_detail;
    for (int i {}; i < 400; ++i)
    {
        const auto s16 {next_sig(16)};
        const int a16 {i % 3 == 0 ? next_exp(-16, -14) : next_exp(-16, 369)};
        if (detail::decimal_at_least(s16, a16, 16, 11U, 0))
        {
            const bool below_one {a16 + 16 <= 0};
            test_wide_error({"asinh", s16, a16}, asinh_ln<1>(s16, a16, 16), asinh_ln<5>(s16, a16, 16), below_one ? -10.8 : -16.0, below_one ? 0.6 : 4.4);
        }
        const int c16 {i % 3 == 0 ? next_exp(-15, -13) : next_exp(-15, 369)};
        if (detail::decimal_at_least(s16, c16, 16, 11U, 1))
        {
            test_wide_error({"acosh", s16, c16}, log_root_sum<1, true>(s16, 16, c16 + 16), log_root_sum<5, true>(s16, 16, c16 + 16), -21.0, 8.9);
        }
        const auto s34 {next_sig(34)};
        const int a34 {i % 3 == 0 ? next_exp(-37, -32) : next_exp(-37, 6111)};
        if (!detail::decimal_tiny(s34, a34))
        {
            const auto ref {asinh_ln<5>(s34, a34, 34)};
            if (a34 + 34 < 0 && !detail::decimal_tiny(s34, a34, 64U))
            {
                test_wide_error({"asinh", s34, a34}, asinh_ln<2>(s34, a34, 34), ref, -32.0, 32.0);
            }
            else if (detail::decimal_at_least(s34, a34, 34, 20U, 0))
            {
                test_wide_error({"asinh", s34, a34}, asinh_ln<2>(s34, a34, 34), ref, -256.0, 256.0);
            }
            test_wide_error({"asinh", s34, a34}, asinh_ln<3>(s34, a34, 34), ref, -256.0, 256.0);
        }
        const int c34 {i % 3 == 0 ? next_exp(-33, -31) : next_exp(-33, 6111)};
        const auto one {detail::pow10(static_cast<uint128_t>(33))};
        if (c34 != -33 || (s34 - one) * 32768U >= one)
        {
            const auto ref {log_root_sum<5, true>(s34, 34, c34 + 34)};
            if (detail::decimal_at_least(s34, c34, 34, 20U, 1))
            {
                test_wide_error({"acosh", s34, c34}, log_root_sum<2, true>(s34, 34, c34 + 34), ref, -256.0, 256.0);
            }
            test_wide_error({"acosh", s34, c34}, log_root_sum<3, true>(s34, 34, c34 + 34), ref, -2048.0, 2048.0);
        }
    }
}

template <int N>
void test_words()
{
    test_mul<N>();
    test_add_sub<N>();
    test_recip<N>();
    test_rsqrt<N>();
    test_wide_add<N>();
    test_wide_shift_mul<N>();
    test_wide_digits<N>();
}

} // namespace

int main()
{
    test_words<1>();
    test_words<2>();
    test_words<3>();
    test_words<4>();
    test_words<5>();
    test_near_boundary();
    test_near_rounding();
    test_near_boundary_mode();
    test_try_round_mode<decimal32_t>();
    test_try_round_mode<decimal64_t>();
    test_round_all<decimal32_t>();
    test_round_all<decimal64_t>();
    test_round_all<decimal128_t>();
    test_round_all<decimal_fast32_t>();
    test_round_all<decimal_fast64_t>();
    test_round_all<decimal_fast128_t>();
    test_round_tiny_all();
    test_log_tables();
    test_log_errors();
    test_log1p_errors();
    test_atanh_errors();
    test_asinh_acosh_errors();
    return boost::report_errors();
}
