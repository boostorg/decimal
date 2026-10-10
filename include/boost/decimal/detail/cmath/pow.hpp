// Copyright 2023 - 2026 Matt Borland
// Copyright 2023 - 2026 Christopher Kormanyos
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_CMATH_POW_HPP
#define BOOST_DECIMAL_DETAIL_CMATH_POW_HPP

#include <boost/decimal/fwd.hpp> // NOLINT(llvm-include-order)
#include <boost/decimal/detail/type_traits.hpp>
#include <boost/decimal/detail/concepts.hpp>
#include <boost/decimal/detail/check_non_finite.hpp>
#include <boost/decimal/detail/config.hpp>
#include <boost/decimal/detail/remove_trailing_zeros.hpp>
#include <boost/decimal/detail/cmath/fabs.hpp>
#include <boost/decimal/detail/cmath/log.hpp>
#include <boost/decimal/detail/cmath/impl/exp_impl.hpp>
#include <boost/decimal/detail/cmath/impl/raw_coefficient.hpp>

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#endif

namespace boost {
namespace decimal {

namespace detail {

namespace pow_detail {

// s^n in r, or false where it does not fit in 128 bits
constexpr auto pow_power(const boost::int128::uint128_t& s, unsigned n, boost::int128::uint128_t& r) noexcept -> bool
{
    r = 1U;
    // With s < 2^b and bn <= 128 no step overflows, which saves the division, and s^n >= 2^((b - 1)n) does not fit
    constexpr auto full {(std::numeric_limits<boost::int128::uint128_t>::max)()};
    const auto b {static_cast<unsigned>(128 - boost::int128::countl_zero(s))};
    if (b != 0U && (b - 1U) * n >= 128U)
    {
        return false;
    }
    const auto limit {b * n <= 128U ? full : full / s};
    while (n-- > 0U)
    {
        if (r > limit)
        {
            return false;
        }
        r *= s;
    }
    return true;
}

// x^n or x^-n as sig * 10^exp for x = s * 10^ex with s not a multiple of 10, where exact in 128 bits, else 0. s^-n is
// a finite decimal only for s = 2^i or 5^j, as 5^(in) 10^(-in) or 2^(jn) 10^(-jn), and s^n of over 38 digits is not.
constexpr auto pow_exact(boost::int128::uint128_t s, const int ex, unsigned n, const bool neg_n, int& exp) noexcept -> boost::int128::uint128_t
{
    int scale {ex * static_cast<int>(n)};
    if (neg_n)
    {
        scale = -scale;
        const int i {boost::int128::countr_zero(s)};
        unsigned j {};
        if ((s >> static_cast<unsigned>(i)) == 1U)
        {
            j = static_cast<unsigned>(i);
            s = 5U;
        }
        else
        {
            while (s % 5U == 0U)
            {
                s /= 5U;
                ++j;
            }
            if (s != 1U)
            {
                return 0U;
            }
            s = 2U;
        }
        if (j * n >= 128U)
        {
            return 0U;
        }
        n *= j;
        scale -= static_cast<int>(n);
    }
    boost::int128::uint128_t v {};
    if (n >= 128U || !pow_power(s, n, v))
    {
        return 0U;
    }
    exp = scale;
    return v;
}

// x^y as sig * 10^exp where it is exact, else 0, for x = sx * 10^ex with sx > 1 and y = m / d in lowest terms with
// d = 2^a 5^b > 1: x^m = (x^y)^d needs sx = q^d with d dividing ex, and then x^y = q^m * 10^(ex m / d).
constexpr auto pow_exact_root(const boost::int128::uint128_t& sx, const int ex, const boost::int128::uint128_t& sy, const int ey, const bool neg_y, int& exp) noexcept
    -> boost::int128::uint128_t
{
    const auto k {static_cast<unsigned>(-ey)};
    const auto a {k - (std::min)(k, static_cast<unsigned>(boost::int128::countr_zero(sy)))};
    unsigned fives {};
    auto t {sy};
    while (fives < k && t % 5U == 0U)
    {
        t /= 5U;
        ++fives;
    }
    const unsigned b {k - fives};
    const auto bits {static_cast<unsigned>(128 - countl_zero(sx))};
    if (a >= 7U || b >= 3U)
    {
        return 0U;
    }
    const unsigned d {(1U << a) * (b == 0U ? 1U : b == 1U ? 5U : 25U)};
    if (d >= bits || ex % static_cast<int>(d) != 0)
    {
        return 0U;
    }

    // q = floor(sx^(1/d)) by bisection, with q^d < 2^bits
    boost::int128::uint128_t lo {1U};
    boost::int128::uint128_t hi {boost::int128::uint128_t {1U} << ((bits + d - 1U) / d)};
    while (hi - lo > 1U)
    {
        const auto mid {(lo + hi) / 2U};
        boost::int128::uint128_t v {};
        if (!pow_power(mid, d, v) || v > sx)
        {
            hi = mid;
        }
        else
        {
            lo = mid;
        }
    }
    boost::int128::uint128_t v {};
    pow_power(lo, d, v);
    const auto m {sy / (pow10(static_cast<boost::int128::uint128_t>(k)) / d)};
    if (v != sx || m >= 128U)
    {
        return 0U;
    }
    return pow_exact(lo, ex / static_cast<int>(d), static_cast<unsigned>(m), neg_y, exp);
}

// |log10(x)| * 10^-k in N + 1 words as fx_wide, and the sign of log10(x)
template <int N>
struct pow_log
{
    fx_wide<N> v;
    int k;
    bool neg;
};

// A table constant below 1 times 2^128, from the top three words of c with two integer bits
template <int M>
constexpr auto pow_frac128(const fx<M>& c) noexcept -> boost::int128::uint128_t
{
    return {(c.w[M - 1] << 2U) | (c.w[M - 2] >> 62U), (c.w[M - 2] << 2U) | (c.w[M - 3] >> 62U)};
}

// |log10(x)| for x = sig * 10^e and its sign in N words
template <int N>
constexpr auto pow_log10_far(const boost::int128::uint128_t& sig, const int e, bool& neg, std::false_type) noexcept -> fx_wide<N>
{
    return fx_wide_abs(log_detail::log_wide_of<N>(sig, e, log_detail::log_base::ten), neg);
}

// In one word for sig < 2^63, below 0.51 units off: the three steps of log_wide_of are exact in 128 bits, and
// ln(1 + w) = w - (w^2/2 - w^3/3 + w^4/4) with the terms in 2^-96 units is below 2^-82 off for w < 2^-15.99
template <int N>
constexpr auto pow_log10_far(const boost::int128::uint128_t& sig, const int e, bool& neg, std::true_type) noexcept -> fx_wide<N>
{
    static_assert(N == 1, "one word");
    using u128 = boost::int128::uint128_t;
    constexpr u128 one {1U};
    const auto b {static_cast<unsigned>(63 - countl_zero(sig.low))};
    const auto i {((sig.low << (63U - b)) >> 59U) & 15U};
    const auto p1 {sig * fx_table::log_r1[i]};
    const auto j {((p1 - (one << (b + 8U))) >> b).low & 255U};
    const auto p2 {p1 * fx_table::log_r2[j]};
    const auto k {((p2 - (one << (b + 24U))) >> (b + 8U)).low & 255U};
    // w and u = w * 2^79 for 1 + w = v * r1 * r2 * r3 / 2^48 with v = sig / 2^b
    const auto w {(p2 * log_detail::log_r3(static_cast<std::size_t>(k)) - (one << (b + 48U))) << (80U - b)};
    const auto u {(w >> 49U).low};
    std::uint64_t hi {};
    const auto lo {boost::int128::detail::umul(u, u, hi)};
    const auto s2 {(hi << 1U) | (lo >> 63U)};
    const auto s3 {(static_cast<u128>(s2) * u) >> 78U};
    const auto s4 {(static_cast<u128>(s2) * s2) >> 96U};
    const auto c {s2 - s3.low / 3U + s4.low};
    const auto lv {pow_frac128(fx_table::log_l1[i]) + pow_frac128(fx_table::log_l2[j]) + pow_frac128(log_detail::log_l3<3>(static_cast<std::size_t>(k))) + w -
                   (static_cast<u128>(c) << 32U)};

    // log10(x) = ln(v) log10(e) + b log10(2) + e, rounded to 2^-62
    constexpr auto l2 {pow_frac128(fx_table::log10_2)};
    constexpr auto l10 {pow_frac128(fx_table::log10_e)};
    std::uint64_t h1 {};
    std::uint64_t h2 {};
    const auto bl {boost::int128::detail::umul(l2.low, b, h1)};
    const auto bm {boost::int128::detail::umul(l2.high, b, h2)};
    const u128 bf {bm + h1, bl};
    const auto f {fx_mul_high(lv, l10) + bf};
    const u128 lg {h2 + (bm + h1 < bm ? 1U : 0U) + (f < bf ? 1U : 0U), f.high};
    const u128 e62 {u128 {e < 0 ? UINT64_MAX : 0U, static_cast<std::uint64_t>(static_cast<std::int64_t>(e))} << 62U};
    const auto t {((lg + 2U) >> 2U) + e62};
    fx_wide<N> r {};
    r.w[0] = t.low;
    r.w[N] = t.high;
    return fx_wide_abs(r, neg);
}

// log10(x) for x = sig * 10^e != 1 with p digits. Near 1, w = x - 1 = m * 10^k is exact with m in [0.1, 1), and
// log10(1 + w) = w * ln(1 + w) / w * log10(e) with the ratio from log_ratio keeps all digits. Else |log10(x)| > 0.0016.
template <int N, bool Tight = false>
constexpr auto pow_log10(const boost::int128::uint128_t& sig, const int e, const int p) noexcept -> pow_log<N>
{
    if (e == -p || e == 1 - p)
    {
        const auto one {pow10(static_cast<boost::int128::uint128_t>(-e))};
        const bool below {sig < one};
        const auto d {below ? one - sig : sig - one};
        if (decimal_tiny(d, e))
        {
            const auto g {log_detail::log_ratio(fx_from_decimal<N>(d, -e), below)};
            const int nd {num_digits(d)};
            return {fx_widen(fx_mul(fx_from_decimal<N>(d, nd), fx_mul(g, fx_top<N>(fx_table::log10_e)))), e + nd, below};
        }
    }
    bool neg {};
    const auto r {pow_log10_far<N>(sig, e, neg, std::integral_constant<bool, Tight> {})};
    return {r, 0, neg};
}

// Whether digits with an error below 8, 10^12 or 10^9 units for three, two or one words can round another way
// than the exact value: the digits below the p + 1 kept ones are near ...0 or ...5, as for an exact value.
template <int words, typename digits_type>
constexpr auto pow_near_boundary(const digits_type& sig, const int p) noexcept -> bool
{
    if (fx_is(words == 3))
    {
        return fx_near_boundary(sig);
    }
    constexpr int scale10 {fx_scale10(words)};
    const int len {sig >= pow10(static_cast<digits_type>(scale10)) ? scale10 + 1 : scale10};
    const auto m {pow10(static_cast<digits_type>(len - p - 1)) * 5U};
    const auto r {sig % m};
    const auto w {pow10(static_cast<digits_type>(words == 1 ? 9 : 12))};
    return r < w || r > m - w;
}

// The offsets c of the first 262 primes 2^63 - c below 2^63, in order
template <bool>
struct pow_rns_table
{
    static constexpr std::uint16_t c[262] =
    {
        25, 165, 259, 301, 375, 387, 391, 409, 457, 471, 517, 529, 549, 627, 649, 669,
        711, 735, 751, 849, 871, 891, 915, 1011, 1069, 1095, 1129, 1179, 1221, 1237, 1249, 1297,
        1299, 1309, 1357, 1395, 1467, 1489, 1501, 1531, 1551, 1561, 1575, 1609, 1629, 1635, 1755, 1809,
        1831, 1855, 1909, 1941, 2025, 2169, 2247, 2251, 2289, 2301, 2319, 2331, 2365, 2379, 2401, 2455,
        2515, 2635, 2739, 2761, 2847, 2851, 2859, 2905, 2961, 3007, 3075, 3127, 3261, 3339, 3379, 3441,
        3519, 3567, 3639, 3667, 3747, 3757, 3769, 3819, 3831, 3835, 3855, 3939, 3967, 3975, 4011, 4059,
        4071, 4081, 4105, 4119, 4135, 4195, 4237, 4239, 4245, 4249, 4267, 4321, 4351, 4357, 4569, 4581,
        4659, 4699, 4737, 4785, 4791, 4869, 4897, 4995, 5059, 5085, 5217, 5239, 5457, 5487, 5499, 5521,
        5605, 5655, 5679, 5781, 5869, 5887, 5985, 6009, 6045, 6087, 6349, 6387, 6439, 6451, 6477, 6505,
        6519, 6559, 6565, 6577, 6645, 6667, 6705, 6709, 6745, 6747, 6799, 6835, 6841, 6967, 6985, 7035,
        7065, 7129, 7269, 7299, 7311, 7341, 7357, 7381, 7461, 7471, 7539, 7651, 7707, 7725, 7837, 7927,
        7969, 7989, 8095, 8175, 8199, 8299, 8325, 8425, 8437, 8515, 8571, 8647, 8677, 8721, 8725, 8787,
        8839, 8845, 8865, 8949, 9021, 9037, 9057, 9267, 9421, 9429, 9487, 9547, 9565, 9609, 9639, 9679,
        9747, 9775, 9777, 9795, 9799, 9867, 9981, 9999, 10015, 10035, 10041, 10101, 10237, 10251, 10285, 10287,
        10321, 10435, 10465, 10485, 10489, 10509, 10635, 10665, 10717, 10789, 10807, 10861, 10885, 10917, 10965, 11055,
        11115, 11121, 11169, 11185, 11191, 11211, 11251, 11259, 11295, 11307, 11337, 11391, 11407, 11491, 11521, 11557,
        11575, 11725, 11751, 11785, 11797, 11869
    };
};

template <bool b>
constexpr std::uint16_t pow_rns_table<b>::c[262];

// a * b modulo m = 2^63 - c for a and b below 2^63: 2^63 = c (mod m) folds the high part two times
constexpr auto rns_mul(const std::uint64_t a, const std::uint64_t b, const std::uint64_t c) noexcept -> std::uint64_t
{
    constexpr std::uint64_t mask {(UINT64_C(1) << 63U) - 1U};
    std::uint64_t hi {};
    const auto lo {boost::int128::detail::umul(a, b, hi)};
    std::uint64_t h2 {};
    const auto l2 {boost::int128::detail::umul((hi << 1U) | (lo >> 63U), c, h2)};
    const auto s {l2 + (lo & mask)};
    h2 += s < l2 ? 1U : 0U;
    const auto r {((h2 << 1U) | (s >> 63U)) * c + (s & mask)};
    const auto m {(UINT64_C(1) << 63U) - c};
    return r >= m ? r - m : r;
}

// v modulo m = 2^63 - c, with 2^64 = 2c (mod m)
constexpr auto rns_red(const std::uint64_t v, const std::uint64_t c) noexcept -> std::uint64_t
{
    const auto m {(UINT64_C(1) << 63U) - c};
    const auto r {(v >> 63U) * c + (v & ((UINT64_C(1) << 63U) - 1U))};
    return r >= m ? r - m : r;
}

constexpr auto rns_red(const boost::int128::uint128_t& v, const std::uint64_t c) noexcept -> std::uint64_t
{
    const auto m {(UINT64_C(1) << 63U) - c};
    const auto r {rns_mul(rns_red(v.high, c), 2U * c, c) + rns_red(v.low, c)};
    return r >= m ? r - m : r;
}

constexpr auto rns_pow(std::uint64_t v, std::uint64_t n, const std::uint64_t c) noexcept -> std::uint64_t
{
    std::uint64_t r {1U};
    for (; n != 0U; n >>= 1U)
    {
        if ((n & 1U) != 0U)
        {
            r = rns_mul(r, v, c);
        }
        v = rns_mul(v, v, c);
    }
    return r;
}

// An upper bound m * 2^e of a positive integer, with m from 2^63
struct rns_up
{
    std::uint64_t m;
    int e;
};

constexpr auto rns_up_of(const boost::int128::uint128_t& v) noexcept -> rns_up
{
    const int bits {128 - boost::int128::countl_zero(v)};
    if (bits <= 64)
    {
        return {v.low << static_cast<unsigned>(64 - bits), bits - 64};
    }
    const auto top {(v >> static_cast<unsigned>(bits - 64)).low};
    return top == UINT64_MAX ? rns_up {UINT64_C(1) << 63U, bits - 63} : rns_up {top + 1U, bits - 64};
}

constexpr auto rns_up_mul(const rns_up& a, const rns_up& b) noexcept -> rns_up
{
    std::uint64_t hi {};
    const auto lo {boost::int128::detail::umul(a.m, b.m, hi)};
    int e {a.e + b.e + 64};
    if ((hi >> 63U) == 0U)
    {
        hi = (hi << 1U) | (lo >> 63U);
        --e;
    }
    return hi == UINT64_MAX ? rns_up {UINT64_C(1) << 63U, e + 1} : rns_up {hi + 1U, e};
}

constexpr auto rns_up_pow(rns_up v, unsigned n) noexcept -> rns_up
{
    rns_up r {UINT64_C(1) << 63U, -63};
    for (; n != 0U; n >>= 1U)
    {
        if ((n & 1U) != 0U)
        {
            r = rns_up_mul(r, v);
        }
        v = rns_up_mul(v, v);
    }
    return r;
}

// The sign of L - R for L = s^al 10^kl and R = b^d s^ar 10^kr, or 2 where they are from 2^16503. The residues of
// D = L - R modulo n primes m with a product M > 4 max(L, R) give D / M = sum(c / m) modulo 1 with c = D (M / m)^-1
// modulo m. D = 0 has all residues 0. Else the sum is in (0, 1/4) for D > 0 and in (3/4, 1) for D < 0. Each pass adds
// A words of 64 bits of each c / m, rounded down, so that the sum is below n units of the last word under the exact
// one: the pass tells the sign, or the sum is u < n units below an integer and the next pass goes on from there.
template <int A>
constexpr auto rns_sign(const boost::int128::uint128_t& s, const unsigned al, const unsigned ar, const boost::int128::uint128_t& b, const unsigned d,
                        const unsigned kl, const unsigned kr) noexcept -> int
{
    constexpr int max_bits {63 * 262 - 3};
    if (kl > 5000U || kr > 5000U)
    {
        return 2;
    }
    const auto su {rns_up_of(s)};
    const auto ten {rns_up_of(boost::int128::uint128_t {10U})};
    const auto lu {rns_up_mul(rns_up_pow(su, al), rns_up_pow(ten, kl))};
    const auto ru {rns_up_mul(rns_up_mul(rns_up_pow(rns_up_of(b), d), rns_up_pow(su, ar)), rns_up_pow(ten, kr))};
    const int bits {(lu.e > ru.e ? lu.e : ru.e) + 64};
    if (bits > max_bits)
    {
        return 2;
    }
    const auto n {static_cast<unsigned>(bits + 65) / 63U};

    std::uint64_t u {};
    for (unsigned pass {};; ++pass)
    {
        std::uint64_t acc[static_cast<std::size_t>(A + 1)] {};
        bool any {false};
        for (unsigned i {}; i < n; ++i)
        {
            const std::uint64_t c {pow_rns_table<true>::c[i]};
            const auto m {(UINT64_C(1) << 63U) - c};
            const auto sm {rns_red(s, c)};
            const auto l {rns_mul(rns_pow(sm, al, c), rns_pow(10U, kl, c), c)};
            const auto r {rns_mul(rns_mul(rns_pow(rns_red(b, c), d, c), rns_pow(sm, ar, c), c), rns_pow(10U, kr, c), c)};
            const auto dm {l >= r ? l - r : l + m - r};
            if (dm == 0U)
            {
                continue;
            }
            any = true;
            // M / m modulo m: the other primes are c - cj more
            std::uint64_t w {1U};
            std::uint64_t part {1U};
            for (unsigned j {}; j < n; ++j)
            {
                if (j != i)
                {
                    const std::uint64_t cj {pow_rns_table<true>::c[j]};
                    part *= j < i ? c - cj : cj - c;
                }
                if ((j & 3U) == 3U || j + 1U == n)
                {
                    w = rns_mul(w, part, c);
                    part = 1U;
                }
            }
            if (((n - 1U - i) & 1U) != 0U)
            {
                w = m - w;
            }
            auto x {rns_mul(dm, rns_pow(w, m - 2U, c), c)};
            if (pass != 0U)
            {
                x = rns_mul(x, rns_pow(2U * c, static_cast<std::uint64_t>(A) * pass, c), c);
            }
            for (int k {A - 1}; k >= 0; --k)
            {
                auto q {boost::int128::detail::udiv_2by1(x, 0U, m, x)};
                for (int t {k}; t <= A && q != 0U; ++t)
                {
                    acc[t] += q;
                    q = acc[t] < q ? 1U : 0U;
                }
            }
        }
        if (!any)
        {
            return 0;
        }
        if (pass == 0U)
        {
            if ((acc[A - 1] >> 63U) == 0U)
            {
                return 1;
            }
        }
        else
        {
            if (acc[A] >= u)
            {
                return 1;
            }
            if (u - acc[A] >= 2U)
            {
                return -1;
            }
        }
        // The sum is 2^(64 A) - acc units below an integer: under n of them, the sign is not known yet
        bool ones {acc[0] != 0U && 0U - acc[0] < n};
        for (int k {1}; k < A; ++k)
        {
            ones = ones && acc[k] == UINT64_MAX;
        }
        if (!ones)
        {
            return -1;
        }
        u = 0U - acc[0];
    }
}

// A positive integer v with m * 2^e <= v <= (m + err) * 2^e, for m of K words from 2^(64 K - 1), low word first
template <int K>
struct pow_top
{
    std::uint64_t m[static_cast<std::size_t>(K)];
    int e;
    std::uint64_t err;
};

template <int K>
constexpr auto pow_top_of(const boost::int128::uint128_t& v) noexcept -> pow_top<K>
{
    static_assert(K >= 2, "the value is exact in two words");
    pow_top<K> r {};
    const int z {boost::int128::countl_zero(v)};
    const auto t {v << static_cast<unsigned>(z)};
    r.m[K - 1] = t.high;
    r.m[K - 2] = t.low;
    r.e = 128 - z - 64 * K;
    return r;
}

// a * b with the top K words of the product: the error is below ea + eb + 2 units, and two times that after a shift
template <int K>
constexpr auto pow_top_mul(const pow_top<K>& a, const pow_top<K>& b) noexcept -> pow_top<K>
{
    std::uint64_t p[static_cast<std::size_t>(2 * K)] {};
    for (int i {}; i < K; ++i)
    {
        std::uint64_t carry {};
        for (int j {}; j < K; ++j)
        {
            const auto t {static_cast<boost::int128::uint128_t>(a.m[i]) * b.m[j] + p[i + j] + carry};
            p[i + j] = t.low;
            carry = t.high;
        }
        p[i + K] = carry;
    }
    pow_top<K> r {};
    const bool shift {(p[2 * K - 1] >> 63U) == 0U};
    bool rest {a.err != 0U || b.err != 0U};
    for (int i {}; i < K; ++i)
    {
        rest = rest || p[i] != 0U;
        r.m[i] = shift ? (p[i + K] << 1U) | (p[i + K - 1] >> 63U) : p[i + K];
    }
    r.e = a.e + b.e + 64 * K - (shift ? 1 : 0);
    r.err = rest ? 2U * (a.err + b.err) + 4U : 0U;
    return r;
}

template <int K>
constexpr auto pow_top_pow(pow_top<K> v, unsigned n) noexcept -> pow_top<K>
{
    auto r {pow_top_of<K>(boost::int128::uint128_t {1U})};
    for (; n != 0U; n >>= 1U)
    {
        if ((n & 1U) != 0U)
        {
            r = pow_top_mul(r, v);
        }
        if (n > 1U)
        {
            v = pow_top_mul(v, v);
        }
    }
    return r;
}

// The sign of l - r where the bounds tell it, else 2
template <int K>
constexpr auto pow_top_cmp(pow_top<K> l, pow_top<K> r) noexcept -> int
{
    if (l.e != r.e)
    {
        // The larger exponent with a mantissa from 2^(64 K - 1) is above the other with its error, or one bit off
        auto& lo {l.e < r.e ? l : r};
        const auto& hi {l.e < r.e ? r : l};
        if (hi.e - lo.e != 1)
        {
            return l.e < r.e ? -1 : 1;
        }
        for (int i {}; i < K; ++i)
        {
            lo.m[i] = (lo.m[i] >> 1U) | (i + 1 < K ? lo.m[i + 1] << 63U : 0U);
        }
        lo.err = lo.err / 2U + 2U;
        ++lo.e;
    }
    int c {};
    for (int i {K - 1}; i >= 0 && c == 0; --i)
    {
        c = l.m[i] < r.m[i] ? -1 : l.m[i] > r.m[i] ? 1 : 0;
    }
    if (c == 0)
    {
        return l.err == 0U && r.err == 0U ? 0 : 2;
    }
    // |l - r| above the error of the smaller one
    const auto& big {c > 0 ? l : r};
    const auto& low {c > 0 ? r : l};
    std::uint64_t borrow {};
    bool high {false};
    std::uint64_t d0 {};
    for (int i {}; i < K; ++i)
    {
        const auto t {big.m[i] - low.m[i] - borrow};
        borrow = (big.m[i] < low.m[i] || (big.m[i] == low.m[i] && borrow != 0U)) ? 1U : 0U;
        if (i == 0)
        {
            d0 = t;
        }
        else
        {
            high = high || t != 0U;
        }
    }
    return high || d0 > low.err ? c : 2;
}

// The sign of x^y - b * 10^q for x = sig * 10^e > 0 and y = sy * 10^ey, negative with neg_y, or 2 where the integers are
// too large: y = a / d in lowest terms compares x^a to (b * 10^q)^d, or 1 to (b * 10^q)^d * x^a for y < 0
BOOST_DECIMAL_NO_INLINE constexpr auto pow_side(const boost::int128::uint128_t& sig, const int e, const boost::int128::uint128_t& sy, const int ey,
                        const bool neg_y, const boost::int128::uint128_t& b, const int q) noexcept -> int
{
    // An integer y with trailing zeros has ey > 0, and a is at most 4096
    if (ey < -38 || ey > 3)
    {
        return 2;
    }
    auto a {ey > 0 ? sy * pow10(static_cast<boost::int128::uint128_t>(ey)) : sy};
    auto d {pow10(static_cast<boost::int128::uint128_t>(ey > 0 ? 0 : -ey))};
    while (a % 2U == 0U && d % 2U == 0U)
    {
        a /= 2U;
        d /= 2U;
    }
    while (a % 5U == 0U && d % 5U == 0U)
    {
        a /= 5U;
        d /= 5U;
    }
    if (a > 4096U || d > 128U)
    {
        return 2;
    }
    const auto ua {static_cast<unsigned>(a)};
    const auto ud {static_cast<unsigned>(d)};
    // A boundary has precision + 1 digits and then zeros
    const auto tb {remove_trailing_zeros(b)};
    const int le {neg_y ? 0 : e * static_cast<int>(ua)};
    const int re {(q + static_cast<int>(tb.number_of_removed_zeros)) * static_cast<int>(ud) + (neg_y ? e * static_cast<int>(ua) : 0)};
    const auto al {neg_y ? 0U : ua};
    const auto ar {neg_y ? ua : 0U};
    const auto kl {static_cast<unsigned>(le >= re ? le - re : 0)};
    const auto kr {static_cast<unsigned>(le >= re ? 0 : re - le)};
    // The top words of the two products tell the sign, but for a difference below 2^-200 of them
    constexpr int K {4};
    if (kl <= 5000U && kr <= 5000U)
    {
        const auto ls {pow_top_of<K>(sig)};
        const auto ten {pow_top_of<K>(boost::int128::uint128_t {10U})};
        const int first {pow_top_cmp(pow_top_mul(pow_top_pow(ls, al), pow_top_pow(ten, kl)),
                                     pow_top_mul(pow_top_mul(pow_top_pow(pow_top_of<K>(tb.trimmed_number), ud), pow_top_pow(ls, ar)), pow_top_pow(ten, kr)))};
        if (first != 2)
        {
            return first;
        }
    }
    return rns_sign<4>(sig, al, ar, tb.trimmed_number, ud, kl, kr);
}

// x^y for x = (1 + w) * 10^s next to a power of 10 with an integer s y and a small t = y ln(1 + w): 10^(s y) (1 +
// expm1(t)), rounded once in out, with |t| = T * 10^-a in its own precision, T = |y| / 10^a1 |w| / 10^a2 ln(1 + w) / w
template <typename T, int N>
constexpr auto pow_near_one(const boost::int128::uint128_t& sig, const int e, const boost::int128::uint128_t& sy, const int ey,
                            const bool neg_y, const bool neg, T& out) noexcept -> bool
{
    constexpr int p {std::numeric_limits<T>::digits10};

    // sig of p digits is next to 10^(p - 1) from above or next to 10^p from below
    const int k {sig < pow10(static_cast<boost::int128::uint128_t>(p - 1)) * 2U ? p - 1 : p};
    const auto one {pow10(static_cast<boost::int128::uint128_t>(k))};
    const bool below {sig < one};
    const auto sw {below ? one - sig : sig - one};
    // n = |s y| = prod / den for s = e + k != 0, where y from 10^6 and n above 10^5 are past the bound of every type
    const int s10 {e + k};
    const bool scaled {s10 != 0 && ey >= -38 && (ey < 0 || (ey <= 5 && sy < 1000000U))};
    const auto up {pow10(static_cast<boost::int128::uint128_t>(ey > 0 ? ey : 0))};
    const auto prod {scaled ? sy * static_cast<unsigned>(s10 < 0 ? -s10 : s10) * up : boost::int128::uint128_t {}};
    const auto den {pow10(static_cast<boost::int128::uint128_t>(scaled && ey < 0 ? -ey : 0))};
    const auto n {prod / den};
    if (sw == 0U || sw >= (one >> 8U) || (s10 != 0 && !scaled) || n * den != prod || n > 100000U)
    {
        return false;
    }
    int a1 {};
    int a2 {};
    const auto ty {fx_lead_t<N>(sy, -ey, a1)};
    const auto tw {fx_lead_t<N>(sw, k, a2)};
    const auto big {fx_mul(fx_mul(ty, tw), log_detail::log_ratio(fx_from_decimal<N>(sw, k), below))};
    const int a {a1 + a2};
    const auto frac {a >= 2 && a < 120 ? fx_mul(big, fx_from_decimal<N>(1U, a)) : fx<N> {}};
    if (a < 2 || !exp_detail::exp_is_small(0U, frac))
    {
        return false;
    }
    const bool tneg {below != neg_y};
    fx<N> s {};
    static_cast<void>(exp_detail::expm1_rest<N, exp_detail::exp_small_terms(N)>(frac, tneg, s));
    const auto m {pow10(static_cast<boost::int128::uint128_t>(tneg ? 38 : 37))};
    const int n10 {(s10 < 0) != neg_y ? -static_cast<int>(n) : static_cast<int>(n)};
    out = fx_round<T>(fx_lead_digits(m, fx_mul(big, s), a, tneg), (tneg ? -38 : -37) + n10, neg);
    return true;
}

enum class pow_kind { digits, overflow, underflow, above_one, below_one };

// The result as digits * 10^exp10 with scale10 + 1 digits, or the kind of a result beyond them
template <int words>
struct pow_parts
{
    fx_digits_t<words> digits;
    int exp10;
    pow_kind kind;
};

// 10^t, or 10^-t with neg, for t >= 0 in words + 1 words with the scale of fx. From whole >= bound the result
// overflows or underflows, and t below 2^-(64 words - 20) cannot change the rounding of 1.
template <int words, bool Precise = false>
constexpr auto pow_exp10(const std::uint64_t (&t)[static_cast<std::size_t>(words + 1)], const bool neg, const std::uint64_t bound) noexcept -> pow_parts<words>
{
    constexpr int scale10 {fx_scale10(words)};
    using digits_type = fx_digits_t<words>;

    const std::uint64_t whole {(t[words] << 2U) | (t[words - 1] >> 62U)};
    if (whole >= bound)
    {
        return {0U, 0, neg ? pow_kind::underflow : pow_kind::overflow};
    }
    fx<words> f {};
    bool tiny {whole == 0U && t[0] < (UINT64_C(1) << 18U)};
    for (int i {}; i < words; ++i)
    {
        f.w[i] = t[i];
        tiny = tiny && (i == 0 || t[i] == 0U);
    }
    f.w[words - 1] &= (UINT64_C(1) << 62U) - 1U;
    if (tiny)
    {
        return {0U, 0, neg ? pow_kind::below_one : pow_kind::above_one};
    }

    auto exp10 {static_cast<int>(whole)};
    if (neg)
    {
        exp10 = -exp10 - 1;
        f = fx_sub(fx_one<words>(), f);
    }
    const auto r10 {exp_detail::exp10_frac<words, Precise>(f)};
    return {static_cast<digits_type>(fx_scale(pow10(static_cast<boost::int128::uint128_t>(scale10)) << (r10.a + 1U), fx_shr(r10.m, 1U))),
            exp10 - scale10, pow_kind::digits};
}

// |y log10(x)| in words + 1 words and its sign, or beyond where it is past the bound of every type
template <int words>
struct pow_exponent
{
    fx_wide<words> t;
    bool neg;
    bool beyond;
};

// y log10(|x|) for x = sig * 10^e with p digits and y = sy * 10^ey in words
template <int words>
constexpr auto pow_exponent_of(const boost::int128::uint128_t& sig, const int e, const int p, const boost::int128::uint128_t& sy, const int ey,
                               const bool neg_y) noexcept -> pow_exponent<words>
{
    // |y log10(x)| = u * |log10(x)| * 10^k > 10^(k - 4) with u in [0.1, 1). For k < 0 it is below 1, where an error of
    // 10^k in fixed point is small enough. Below 2^-(64 words - 20), it cannot change the rounding of 1.
    const auto lg {pow_log10<words>(sig, e, p)};
    const int nds {num_digits(sy)};
    auto t {fx_wide_mul(lg.v, fx_from_decimal<words>(sy, nds))};
    const int k {ey + nds + lg.k};
    const bool neg_t {neg_y != lg.neg};
    // From k = 9 on, |y log10(x)| > 10^5 is past the bound of every type
    if (k >= 9)
    {
        return {t, neg_t, true};
    }
    if (k > 0)
    {
        std::uint64_t carry {};
        for (int i {}; i <= words; ++i)
        {
            const auto v {static_cast<boost::int128::uint128_t>(t.w[i]) * pow10(static_cast<std::uint64_t>(k)) + carry};
            t.w[i] = v.low;
            carry = v.high;
        }
    }
    else if (k < 0)
    {
        t = fx_wide_mul(t, fx_from_decimal<words>(1U, -k));
    }
    return {t, neg_t, false};
}

// x^y = 1 + expm1(w) for a small w = y ln(x) = g 10^-a, rounded once in out for |w| below 0.023: the values of x or y
// next to each other then give results closer than N words of 10^(y log10(x)) tell apart, so w takes its own precision
template <typename T, int N>
constexpr auto pow_next_to_one(const boost::int128::uint128_t& sig, const int e, const boost::int128::uint128_t& sy, const int ey,
                               const bool neg_y, const bool neg, T& out) noexcept -> bool
{
    // u |log10(x)| is in (10^-4, 10^4): as t 10^j with t in [0.1, 1)
    const auto lg {pow_log10<N>(sig, e, std::numeric_limits<T>::digits10)};
    const int nds {num_digits(sy)};
    const auto wide {fx_wide_mul(fx_wide_mul(lg.v, fx_from_decimal<N>(sy, nds)), fx_from_decimal<N>(1U, 4))};
    fx<N> t {};
    for (int i {}; i < N; ++i)
    {
        t.w[i] = wide.w[i];
    }
    int j {4};
    for (; t.w[N - 1] < UINT64_C(0x0666666666666666) && j > -5; --j) // 0.1 * 2^62, rounded down
    {
        t = fx_mul_small(t, 10U);
    }
    const int a {-(ey + nds + lg.k + j + 1)};
    if (a < 1 || a >= 120)
    {
        return false;
    }
    const auto g {fx_mul(t, fx_mul(fx_top<N>(fx_table::ln10), fx_from_decimal<N>(1U, 1)))};
    const bool tneg {neg_y != lg.neg};
    fx<N> s {};
    static_cast<void>(exp_detail::expm1_rest<N, exp_detail::exp_small_terms(N)>(fx_mul(g, fx_from_decimal<N>(1U, a)), tneg, s));
    const auto m {pow10(static_cast<boost::int128::uint128_t>(tneg ? 38 : 37))};
    out = fx_round<T>(fx_lead_digits(m, fx_mul(g, s), a, tneg), tneg ? -38 : -37, neg);
    return true;
}

// |x|^y = 10^(y log10(x)) in words, which overflows or underflows from y log10(x) >= bound
template <int words>
constexpr auto pow_digits(const pow_exponent<words>& y, const std::uint64_t bound) noexcept -> pow_parts<words>
{
    if (y.beyond)
    {
        return {0U, 0, y.neg ? pow_kind::underflow : pow_kind::overflow};
    }
    return pow_exp10<words>(y.t.w, y.neg, bound);
}

// The next 64 bits of the fraction below the digits of pow_digits, for the test of a rounding boundary
template <int words>
constexpr auto pow_fraction(const std::uint64_t (&t)[static_cast<std::size_t>(words + 1)], const bool neg) noexcept -> std::uint64_t
{
    fx<words> f {};
    for (int i {}; i < words; ++i)
    {
        f.w[i] = t[i];
    }
    f.w[words - 1] &= (UINT64_C(1) << 62U) - 1U;
    std::uint64_t rest {};
    static_cast<void>(exp_detail::exp10_digits(exp_detail::exp10_frac<words>(neg ? fx_sub(fx_one<words>(), f) : f), fx_scale10(words), rest));
    return rest;
}

// Whether x^y >= b * 10^q for x = sig * 10^e > 0 with p digits, y = sy * 10^ey with the sign neg_y and b below 2^127:
// y ln(x) >= ln(b * 10^q), with the two in five words. Next to 1, ln(x) = w * ln(1 + w) / w with the exact w = x - 1
// keeps all digits, as in pow_log10.
BOOST_DECIMAL_NO_INLINE constexpr auto pow_reaches(const boost::int128::uint128_t& sig, const int e, const int p, const boost::int128::uint128_t& sy, const int ey,
                                                   const bool neg_y, const boost::int128::uint128_t& b, const int q) noexcept -> bool
{
    constexpr int N {5};

    // |y| = u * 10^k with u in [0.1, 1), and t = u |ln(x)| * 10^k
    const int nds {num_digits(sy)};
    const auto u {log_detail::log_from_decimal<N>(sy, nds)};
    int k {ey + nds};
    fx_wide<N> t {};
    bool neg_l {};
    bool is_near {false};
    if (e == -p || e == 1 - p)
    {
        const auto one {pow10(static_cast<boost::int128::uint128_t>(-e))};
        neg_l = sig < one;
        const auto d {neg_l ? one - sig : sig - one};
        if (decimal_tiny(d, e))
        {
            const int nd {num_digits(d)};
            const auto g {log_detail::log_ratio(log_detail::log_from_decimal<N>(d, -e), neg_l)};
            t = fx_widen(fx_mul(fx_mul(log_detail::log_from_decimal<N>(d, nd), g), u));
            k += e + nd;
            is_near = true;
        }
    }
    if (!is_near)
    {
        t = fx_wide_mul(fx_wide_abs(log_detail::log_wide_of<N>(sig, e, log_detail::log_base::e), neg_l), u);
    }
    if (k > 0)
    {
        std::uint64_t carry {};
        for (int i {}; i <= N; ++i)
        {
            const auto v {static_cast<boost::int128::uint128_t>(t.w[i]) * pow10(static_cast<std::uint64_t>(k)) + carry};
            t.w[i] = v.low;
            carry = v.high;
        }
    }
    else if (k < 0)
    {
        t = fx_wide_mul(t, log_detail::log_from_decimal<N>(1U, -k));
    }
    return exp_detail::exp_wide_reaches(t, neg_y != neg_l, log_detail::log_wide_of<N>(b, q, log_detail::log_base::e));
}

// remove_trailing_zeros, which takes six products, with a quick return where the last digit is not zero
template <typename Sig>
constexpr auto pow_trim(const Sig s) noexcept -> remove_trailing_zeros_return<Sig>
{
    if ((s & 1U) != 0U || s % 5U != 0U)
    {
        return {s, 0U};
    }
    return remove_trailing_zeros(s);
}

// As 2^64 = 1 (mod 5), s = high + low (mod 5), without the division of uint128_t
constexpr auto pow_trim(const boost::int128::uint128_t& s) noexcept -> remove_trailing_zeros_return<boost::int128::uint128_t>
{
    if ((s.low & 1U) != 0U || (s.high % 5U + s.low % 5U) % 5U != 0U)
    {
        return {s, 0U};
    }
    return remove_trailing_zeros(s);
}

// x^y in N words, one for decimal64_t and two for decimal128_t, rounded once in out where it cannot be next to a
// rounding boundary. log10(x) is below 14 units of 2^(2 - 64N) off, or 0.51 in one word.
template <typename T, int N>
constexpr auto pow_try(const boost::int128::uint128_t& sig, const int e, const boost::int128::uint128_t& sy, const int ey,
                       const bool neg_y, const bool neg, T& out) noexcept -> bool
{
    constexpr int p {std::numeric_limits<T>::digits10};

    if (ey >= 0 || ey < -100)
    {
        return false;
    }
    // Where 8 n + |log10(x)| > 46 (14 n + |log10(x)| > 300 in two words), for the integer part n of |y|, the bound
    // below is too wide for the try to pay
    constexpr int gate {N == 1 ? 46 : 300};
    const int ex {e + p};
    const int ax {ex < 0 ? -ex : ex};
    if (ax > gate)
    {
        return false;
    }
    // y = n + f with the fraction f below 1 unit off, and t = n log10(x) + f log10(x)
    using sig_type = std::conditional_t<N == 1, std::uint64_t, boost::int128::uint128_t>;
    auto rem {static_cast<sig_type>(sy)};
    std::uint64_t n {};
    if (-ey < p)
    {
        const auto ten {pow10(static_cast<sig_type>(-ey))};
        if (rem >= ten * static_cast<unsigned>((gate - ax) / (N == 1 ? 8 : 14) + 1))
        {
            return false;
        }
        for (unsigned b {16U}; b != 0U; b >>= 1U)
        {
            if (rem >= ten * b)
            {
                rem -= ten * b;
                n += b;
            }
        }
    }
    const auto lg {pow_log10<N, N == 1>(sig, e, p)};
    if (lg.k != 0)
    {
        return false;
    }
    fx_wide<N> t {};
    std::uint64_t carry {};
    for (int i {}; i <= N; ++i)
    {
        const auto v {static_cast<boost::int128::uint128_t>(lg.v.w[i]) * n + carry};
        t.w[i] = v.low;
        carry = v.high;
    }
    t = fx_wide_add(t, fx_wide_mul(lg.v, fx_from_decimal<N>(rem, -ey)));
    const auto r {pow_exp10<N, N == 2>(t.w, neg_y != lg.neg, static_cast<std::uint64_t>(std::numeric_limits<T>::max_exponent10 + p + 1))};
    if (r.kind != pow_kind::digits)
    {
        return false;
    }
    // t has an error below e (n + 1) + |log10(x)| + 2 units for the error e of log10(x), and 10^t 11 more (46 in two
    // words) and ln(10) times that of t, below 37 / 16
    const auto et {(N == 1 ? (n + 3U) >> 1U : 14U * (n + 1U)) + ((lg.v.w[N] << 2U) | (lg.v.w[N - 1] >> 62U)) + 3U};
    const auto err {(N == 1 ? 11U : 46U) + ((et * 37U) >> 4U) + 1U};
    const boost::int128::uint128_t digits {r.digits};
    if (fx_is(N == 1))
    {
        return fx_try_round_mode(digits.low, r.exp10, neg, ((digits * err) >> 62U).low + 2U, out);
    }
    if (fx_near_boundary(digits, ((static_cast<boost::int128::uint128_t>((digits >> 63U).low + 1U) * err) >> 63U).low + 2U))
    {
        return false;
    }
    out = fx_round<T>(digits, r.exp10, neg);
    return true;
}

// x^y for x = sig * 10^e and y = sy * 10^ey in words, rounded once with the sign neg. One word computes it again in
// two near a boundary, and two or three words test for an exact value there.
template <typename T, int words>
constexpr auto pow_words(const boost::int128::uint128_t& sig, const int e, const boost::int128::uint128_t& sy, const int ey,
                         const bool neg_y, const bool neg) noexcept -> T
{
    constexpr int p {std::numeric_limits<T>::digits10};
    constexpr int scale10 {fx_scale10(words)};
    using digits_type = fx_digits_t<words>;

    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words > 1))
    {
        T r {};
        if (pow_try<T, words == 1 ? 1 : words - 1>(sig, e, sy, ey, neg_y, neg, r))
        {
            return r;
        }
    }
    constexpr auto bound {static_cast<std::uint64_t>(std::numeric_limits<T>::max_exponent10 + p + 1)};
    const auto y {pow_exponent_of<words>(sig, e, p, sy, ey, neg_y)};
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words == 2))
    {
        // A second try in one word from the top words of y, which is below 2^-90 off: 10^y has a relative error below
        // 6.4 + ln(10) units of 2^-62, and the digits 2 more
        const std::uint64_t top[2] {y.t.w[words - 1], y.t.w[words]};
        const auto r1 {pow_exp10<1>(top, y.neg, bound)};
        T r {};
        if (!y.beyond && r1.kind == pow_kind::digits &&
            fx_try_round_mode(r1.digits, r1.exp10, neg, ((static_cast<boost::int128::uint128_t>(r1.digits) * 11U) >> 62U).low + 2U, r))
        {
            return r;
        }
    }
    const auto r {pow_digits(y, bound)};
    switch (r.kind)
    {
        case pow_kind::overflow:
            return T {1U, 2 * std::numeric_limits<T>::max_exponent10, neg};
        case pow_kind::underflow:
            return T {1U, -2 * std::numeric_limits<T>::max_exponent10, neg};
        case pow_kind::above_one:
            return fx_round<T>(static_cast<digits_type>(pow10(static_cast<boost::int128::uint128_t>(scale10))), -scale10, neg);
        case pow_kind::below_one:
            return exp_detail::just_below_one<T, digits_type>(scale10, neg);
        default:
            break;
    }
    if (pow_near_boundary<words>(r.digits, p))
    {
        if (fx_is(words == 1))
        {
            return pow_words<T, 2>(sig, e, sy, ey, neg_y, neg);
        }
        // Below 10^-(p + 3), y log10(x) != 0 takes 10^y just above or below 1, past the error of the digits
        fx<words> f {};
        for (int i {}; i < words; ++i)
        {
            f.w[i] = y.t.w[i];
        }
        if (y.t.w[words] == 0U && fx_less(f, fx_from_decimal<words>(1U, p + 3)))
        {
            return y.neg ? exp_detail::just_below_one<T, digits_type>(scale10, neg)
                         : fx_round<T>(static_cast<digits_type>(pow10(static_cast<boost::int128::uint128_t>(scale10))), -scale10, neg);
        }
        const auto tx {pow_trim(sig)};
        int exact_exp {};
        const auto exact_sig {ey < 0 ? pow_exact_root(tx.trimmed_number, e + static_cast<int>(tx.number_of_removed_zeros), sy, ey, neg_y, exact_exp) : boost::int128::uint128_t {}};
        if (exact_sig != 0U)
        {
            return T {exact_sig, exact_exp, neg};
        }
        BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words > 1))
        {
            T near_one {};
            if (pow_near_one<T, words>(sig, e, sy, ey, neg_y, neg, near_one) || pow_next_to_one<T, words>(sig, e, sy, ey, neg_y, neg, near_one))
            {
                return near_one;
            }
            // Past their error, the digits move to b - 1 below the boundary b next to them, or to b above it
            const auto unit {pow10(static_cast<boost::int128::uint128_t>(num_digits(r.digits) - p - 1)) * 5U};
            const auto rest {r.digits % unit};
            const auto b {rest < unit / 2U ? r.digits - rest : r.digits + (unit - rest)};
            const int side {pow_side(tx.trimmed_number, e + static_cast<int>(tx.number_of_removed_zeros), sy, ey, neg_y, b, r.exp10)};
            if (side == 0)
            {
                return T {b, r.exp10, neg};
            }
            if (side != 2)
            {
                return fx_round<T>(side < 0 ? b - 1U : b, r.exp10, neg);
            }
            BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words == 3))
            {
                // With no exact test, where the digits with their error can be on the two sides of the boundary,
                // x^y >= b for y ln(x) >= ln(b) in five words
                int q {r.exp10};
                boost::int128::uint128_t next {};
                if (exp_detail::exp_next_to_boundary(r.digits, pow_fraction<words>(y.t.w, y.neg), q, next))
                {
                    return fx_round<T>(pow_reaches(sig, e, p, sy, ey, neg_y, next, q) ? next : next - 1U, q, neg);
                }
            }
        }
    }
    return fx_round<T>(r.digits, r.exp10, neg);
}

// t * 10 for t below 0.1, which keeps t near [0.1, 1) as the products of two such values are near [0.01, 1)
template <int words>
constexpr auto pow_int_normalize(fx<words>& t, int& s10) noexcept -> void
{
    if (t.w[words - 1] < UINT64_C(0x0666666666666666)) // 0.1 * 2^62, rounded down
    {
        t = fx_mul_small(t, 10U);
        ++s10;
    }
}

// x^n or x^-n for x = sig * 10^e with p digits and n >= 2 by squaring t = sig * 10^-p in words, rounded once in out
// where it is not next to a boundary. A step loses below (4 words - 3) 2^(9 - 64 words) of its value, x^n 2n times that
template <typename T, int words>
constexpr auto pow_int_words(const boost::int128::uint128_t& sig, const int e, const unsigned n, const bool neg_n, const bool neg, T& out) noexcept -> bool
{
    constexpr int p {std::numeric_limits<T>::digits10};
    const auto t {fx_from_decimal<words>(sig, p)};
    auto r {t};
    int s10 {};
    for (int bit {62 - countl_zero(static_cast<std::uint64_t>(n))}; bit >= 0; --bit)
    {
        r = fx_mul(r, r);
        s10 *= 2;
        pow_int_normalize(r, s10);
        if (((n >> static_cast<unsigned>(bit)) & 1U) != 0U)
        {
            r = fx_mul(r, t);
            pow_int_normalize(r, s10);
        }
    }
    int q {static_cast<int>(n) * (e + p) - s10};
    if (neg_n)
    {
        // x^-n = 0.01 / r * 10^(2 - q), with u = r * 2^k in [1, 2)
        constexpr auto hundredth {fx_from_decimal<words>(1U, 2)};
        unsigned k {};
        const auto u {fx_normalize(r, k)};
        r = fx_mul(fx_recip(u), fx_shl(hundredth, k));
        int s10n {};
        pow_int_normalize(r, s10n);
        q = 2 - q - s10n;
    }
    // r * 10^19 with 19 digits, or r * 10^38 with 37 or 38 digits for three words
    const auto d {fx_scale(pow10(static_cast<boost::int128::uint128_t>(words < 3 ? 19 : 38)), r)};
    if (q <= std::numeric_limits<T>::min_exponent10 || q >= std::numeric_limits<T>::max_exponent10 ||
        (words < 3 && d < pow10(static_cast<boost::int128::uint128_t>(18))))
    {
        return false;
    }
    if (fx_is(words < 3))
    {
        return fx_try_round_mode(static_cast<std::uint64_t>(d), q - 19, neg, words == 1 ? 600U * n + 64U : 2U, out);
    }
    if (fx_near_boundary(d))
    {
        return false;
    }
    out = fx_round<T>(d, q - 38, neg);
    return true;
}

// pow_exact takes n below this, as s^n >= 2^n for s >= 2 in 128 bits: a larger n goes to the fixed point
constexpr unsigned pow_exact_max_n {128U};

// x^n or x^-n for x = sig * 10^e in out, where it is exact in 128 bits
template <typename T, typename Sig>
constexpr auto pow_int_exact(const Sig sig, const int e, const boost::int128::uint128_t& n, const bool neg_n, const bool neg, T& out) noexcept -> bool
{
    if (n >= pow_exact_max_n)
    {
        return false;
    }
    const auto tx {pow_trim(sig)};
    const int ex {e + static_cast<int>(tx.number_of_removed_zeros)};
    int exact_exp {};
    const auto exact_sig {pow_exact(static_cast<boost::int128::uint128_t>(tx.trimmed_number), ex, static_cast<unsigned>(n), neg_n, exact_exp)};
    if (exact_sig != 0U)
    {
        out = T {exact_sig, exact_exp, neg};
    }
    return exact_sig != 0U;
}

// x^y for a finite x != 0 and y = sy * 10^ey != 0 with sy not a multiple of 10 and the sign neg_y, rounded once in
// the current mode
template <typename T>
constexpr auto pow_trimmed(const T x, const boost::int128::uint128_t& sy, const int ey, const bool neg_y) noexcept -> T
{
    constexpr int p {std::numeric_limits<T>::digits10};
    constexpr int words {fx_words(p)};

    // A negative x has a real power only for an integer y
    const bool neg_x {signbit(x)};
    if (neg_x && ey < 0)
    {
        #ifndef BOOST_DECIMAL_FAST_MATH
        return std::numeric_limits<T>::quiet_NaN();
        #else
        return T {0};
        #endif
    }
    const bool neg {neg_x && ey == 0 && (sy & 1U) != 0U};
    // y = 1 or -1 gives x, or 1 / x rounded once
    if (sy == 1U && ey == 0)
    {
        return neg_y ? T {1} / x : x;
    }

    // x = sig * 10^e, a power of 10 for sig = 10^(p - 1) with the exponent e10
    int e {};
    const auto sig_x {frexp10(x, &e)};
    const auto sig {static_cast<boost::int128::uint128_t>(sig_x)};
    const bool power10 {sig == pow10(static_cast<boost::int128::uint128_t>(p - 1))};
    const int e10 {e + p - 1};

    // |x| = 1 gives 1. An integer y = n gives 10^(e10 n) for a power of 10, and x * x rounds once. Else
    // x^n comes from the fixed point away from a boundary, or is exact where it fits in 128 bits.
    if (power10 && e10 == 0)
    {
        return T {1U, 0, neg};
    }
    if (ey >= 0)
    {
        const auto n {ey < 6 && sy < 100000U ? sy * pow10(static_cast<boost::int128::uint128_t>(ey)) : boost::int128::uint128_t {UINT64_MAX}};
        if (power10)
        {
            // Past 10^5, 4 max_exponent10 is far enough out to overflow or underflow
            const int scale {n > 100000U ? (e10 < 0 ? -4 : 4) * std::numeric_limits<T>::max_exponent10 : e10 * static_cast<int>(n)};
            return T {1U, neg_y ? -scale : scale, neg};
        }
        if (n == 2U && !neg_y)
        {
            return x * x;
        }
        // x * x is exact for x of at most p / 2 digits away from the limits of the range, so that one product rounds.
        // One word for decimal32_t is as fast, and decimal128_t products are slower.
        BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words == 2))
        {
            if ((n == 3U || n == 4U) && !neg_y && sig_x % pow10(static_cast<decltype(sig_x)>(p - p / 2)) == 0U &&
                e10 > -std::numeric_limits<T>::max_exponent10 / 8 && e10 < std::numeric_limits<T>::max_exponent10 / 8)
            {
                const T s {x * x};
                return n == 3U ? s * x : s * s;
            }
        }
        // The fixed point goes first, but for more words and n > 0 the exact power where it can fit in 128 bits: for x
        // of d digits without the trailing zeros with (d - 1)n <= 38, and each trailing zero is a zero bit.
        const bool fast {n < 100000U};
        const bool exact {n < pow_exact_max_n};
        const bool exact_first {exact && words > 1 && !neg_y && (p - 1 - boost::int128::countr_zero(sig)) * static_cast<int>(n) <= 38};
        T r {};
        if ((exact_first && pow_int_exact(sig_x, e, n, neg_y, neg, r)) || (fast && pow_int_words<T, words>(sig, e, static_cast<unsigned>(n), neg_y, neg, r)) ||
            (exact && !exact_first && pow_int_exact(sig_x, e, n, neg_y, neg, r)))
        {
            return r;
        }
    }
    else if (power10 && ey > -39)
    {
        // 10^(ex y) is exact for an integer ex * y
        const auto prod10 {static_cast<boost::int128::uint128_t>(e10 < 0 ? -e10 : e10) * sy};
        const auto den {pow10(static_cast<boost::int128::uint128_t>(-ey))};
        if (prod10 % den == 0U)
        {
            const auto n {prod10 / den};
            const int scale {n > 100000U ? 4 * std::numeric_limits<T>::max_exponent10 : static_cast<int>(n)};
            return T {1, (e10 < 0) != neg_y ? -scale : scale};
        }
    }
    return pow_words<T, words>(sig, e, sy, ey, neg_y, neg);
}

// pow_trimmed for y = sy * 10^ey, with the trailing zeros of sy removed in its own type
template <typename T, typename Sig>
constexpr auto pow_fixed(const T x, const Sig sy, const int ey, const bool neg_y) noexcept -> T
{
    const auto ty {pow_trim(sy)};
    return pow_trimmed(x, static_cast<boost::int128::uint128_t>(ty.trimmed_number), ey + static_cast<int>(ty.number_of_removed_zeros), neg_y);
}

// True for an odd integer y != 0. A coefficient of p + 1 digits from raw bits does not end in 0.
template <typename T>
constexpr auto pow_odd(const T y) noexcept -> bool
{
    int e {};
    boost::int128::uint128_t raw {};
    if (raw_coefficient(y, raw, e))
    {
        return e == 0 && (raw.low & 1U) != 0U;
    }
    const auto ty {pow_trim(frexp10(y, &e))};
    return e + static_cast<int>(ty.number_of_removed_zeros) == 0 && (ty.trimmed_number & 1U) != 0U;
}

// The quiet NaN of pow(x, a) for a NaN x or a, out of line as it is rare
template <typename T>
BOOST_DECIMAL_NO_INLINE constexpr auto pow_nan(const T x, const T a) noexcept -> T
{
    return detail::check_non_finite(x, a);
}

} // namespace pow_detail

} // namespace detail

BOOST_DECIMAL_EXPORT template <typename T, typename IntegralType>
constexpr auto pow(const T b, const IntegralType p) noexcept
    BOOST_DECIMAL_REQUIRES_TWO_RETURN(detail::is_decimal_floating_point_v, T, detail::is_integral_v, IntegralType, T)
{
    using local_integral_type = IntegralType;

    constexpr T zero { 0, 0 };
    constexpr T one  { 1, 0 };

    T result { };

    const auto fpc_x = fpclassify(b);

    const auto p_is_odd = (static_cast<local_integral_type>(p & 1) != static_cast<local_integral_type>(0));

    if (p == static_cast<local_integral_type>(0))
    {
        // pow(base, +/-0) returns 1 for any base, even when base is a quiet NaN.

        // Excluded from LCOV since it's apparently optimized away or otherwise
        // missing from LCOV. Verified this line is covered in the unit tests.

        result = (issignaling(b) ? detail::pow_detail::pow_nan(b, b) : one); // LCOV_EXCL_LINE
    }
    else if (fpc_x == FP_ZERO)
    {
        // pow(  +0, exp), where exp is a negative odd  integer, returns +infinity.
        // pow(  -0, exp), where exp is a negative odd  integer, returns -infinity.
        // pow(+/-0, exp), where exp is a negative even integer, returns +infinity.

        // pow(  +0, exp), where exp is a positive odd  integer, returns +0.
        // pow(  -0, exp), where exp is a positive odd  integer, returns -0.
        // pow(+/-0, exp), where exp is a positive even integer, returns +0.

        result = ((p < static_cast<local_integral_type>(0)) ? std::numeric_limits<T>::infinity() : zero);
        result = ((p_is_odd && signbit(b)) ? -result : result);
    }
    #ifndef BOOST_DECIMAL_FAST_MATH
    else if (fpc_x == FP_INFINITE)
    {
        if (signbit(b))
        {
            if (p < static_cast<local_integral_type>(0))
            {
                // pow(-infinity, exp) returns -0 if exp is a negative odd integer.
                // pow(-infinity, exp) returns +0 if exp is a negative even integer.

                result = (p_is_odd ? -zero : zero);
            }
            else
            {
                // pow(-infinity, exp) returns -infinity if exp is a positive odd integer.
                // pow(-infinity, exp) returns +infinity if exp is a positive even integer.

                result = (p_is_odd ? -std::numeric_limits<T>::infinity() : std::numeric_limits<T>::infinity());
            }
        }
        else
        {
            // pow(+infinity, exp) returns +0 for any negative exp.
            // pow(+infinity, exp) returns +infinity for any positive exp.

            result = ((p < static_cast<local_integral_type>(0)) ? zero : std::numeric_limits<T>::infinity());
        }
    }
    else if (fpc_x == FP_NAN)
    {
        // Excluded from LCOV since it's apparently optimized away or otherwise
        // missing from LCOV. Verified this line is covered in the unit tests.

        result = detail::check_non_finite(b); // LCOV_EXCL_LINE
    }
    #endif
    else if (p == static_cast<local_integral_type>(1))
    {
        result = b;
    }
    else if (detail::fx_is(std::is_signed<local_integral_type>::value) && p == static_cast<local_integral_type>(-1))
    {
        // One quotient rounds once
        result = one / b;
    }
    else if (p == static_cast<local_integral_type>(2))
    {
        // One product rounds once
        result = b * b;
    }
    else
    {
        // detail::make_unsigned_t also takes bool
        using local_unsigned_integral_type = detail::make_unsigned_t<IntegralType>;

        const auto up {static_cast<local_unsigned_integral_type>(p < static_cast<local_integral_type>(0) ? static_cast<local_unsigned_integral_type>(local_unsigned_integral_type {0U} - static_cast<local_unsigned_integral_type>(p)) : static_cast<local_unsigned_integral_type>(p))};

        using magnitude_type = std::conditional_t<(sizeof(IntegralType) > sizeof(std::uint64_t)), boost::int128::uint128_t, std::uint64_t>;

        result = detail::pow_detail::pow_fixed(b, static_cast<magnitude_type>(up), 0, p < static_cast<local_integral_type>(0));
    }

    return result;
}

BOOST_DECIMAL_EXPORT template <typename T>
constexpr auto pow(const T x, const T a) noexcept
    BOOST_DECIMAL_REQUIRES(detail::is_decimal_floating_point_v, T)
{
    constexpr T zero { 0, 0 };
    constexpr T one  { 1, 0 };

    auto result = zero;

    const auto fpc_a = fpclassify(a);
    const auto fpc_x = fpclassify(x);

    if (fpc_a == FP_ZERO)
    {
        // pow(base, +/-0) returns 1 for any base, even when base is a quiet NaN.

        result = (issignaling(x) ? detail::pow_detail::pow_nan(x, a) : one);
    }
    else if ((fpc_x == FP_NORMAL || fpc_x == FP_SUBNORMAL) && (fpc_a == FP_NORMAL || fpc_a == FP_SUBNORMAL))
    {
        int e_a {};
        if (BOOST_DECIMAL_UNLIKELY(detail::raw_inexact(a)))
        {
            // frexp10 rounds a coefficient of p + 1 digits from raw bits, which can make an integer of a
            boost::int128::uint128_t raw_a {};
            detail::raw_coefficient(a, raw_a, e_a);
            result = detail::pow_detail::pow_fixed(x, raw_a, e_a, signbit(a));
        }
        else
        {
            const auto sig_a {frexp10(a, &e_a)};

            result = detail::pow_detail::pow_fixed(x, sig_a, e_a, signbit(a));
        }
    }
    else if ((fpc_x == FP_ZERO || fpc_x == FP_INFINITE) && (fpc_a == FP_NORMAL || fpc_a == FP_SUBNORMAL))
    {
        // Only the sign of exp and an odd integer exp of any size change the result
        const bool odd {detail::pow_detail::pow_odd(a)};
        result = pow(x, signbit(a) ? (odd ? -1 : -2) : (odd ? 1 : 2));
    }
    else
    {
        if ((fpc_x == FP_NAN) || (fpc_a == FP_NAN))
        {
            // pow(+1, exp) returns 1 for any exp, even when exp is a quiet NaN.

            result = (x == one && !issignaling(a) ? one : detail::pow_detail::pow_nan(x, a));
        }
        #ifndef BOOST_DECIMAL_FAST_MATH
        else if (fpc_x == FP_ZERO)
        {
            // pow(+/-0, -infinity) returns +infinity.
            // pow(+/-0, +infinity) returns +0.

            result = (signbit(a) ? std::numeric_limits<T>::infinity() : zero);
        }
        else if (fpc_x == FP_INFINITE)
        {
            // pow(+/-infinity, -infinity) returns +0.
            // pow(+/-infinity, +infinity) returns +infinity.

            result = (signbit(a) ? zero : std::numeric_limits<T>::infinity());
        }
        #endif
        else
        {
            #ifndef BOOST_DECIMAL_FAST_MATH
            if (fpc_a == FP_INFINITE)
            {
                result =
                    (
                          (fabs(x) < one) ? (signbit(a) ? std::numeric_limits<T>::infinity() : zero)
                        : (fabs(x) > one) ? (signbit(a) ? zero : std::numeric_limits<T>::infinity())
                        : one
                    );
            }
            #endif
        }
    }

    return result;
}

} // namespace decimal
} // namespace boost

#endif // BOOST_DECIMAL_DETAIL_CMATH_POW_HPP
