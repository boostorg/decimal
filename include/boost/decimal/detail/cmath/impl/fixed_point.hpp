// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_CMATH_IMPL_FIXED_POINT_HPP
#define BOOST_DECIMAL_DETAIL_CMATH_IMPL_FIXED_POINT_HPP

#include <boost/decimal/fwd.hpp>
#include <boost/decimal/detail/config.hpp>
#include <boost/decimal/detail/int128.hpp>
#include <boost/decimal/detail/countl.hpp>
#include <boost/decimal/detail/integer_search_trees.hpp>
#include <boost/decimal/detail/power_tables.hpp>
#include <boost/decimal/detail/attributes.hpp>
#include <boost/decimal/detail/fenv_rounding.hpp>
#include <boost/decimal/detail/add_impl.hpp>
#include <boost/decimal/detail/u256.hpp>
#include <boost/decimal/detail/cmath/impl/fixed_point_tables.hpp>

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <cstddef>
#include <cstdint>
#include <type_traits>
#endif

// GCC unrolls the short loops over the words only at -O3, which makes -O2 two times slower, and Clang without the
// request keeps some of their products in memory
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 8
#  define BOOST_DECIMAL_FX_UNROLL _Pragma("GCC unroll 8")
#elif defined(__clang__)
#  define BOOST_DECIMAL_FX_UNROLL _Pragma("clang loop unroll(full)")
#else
#  define BOOST_DECIMAL_FX_UNROLL
#endif

namespace boost {
namespace decimal {
namespace detail {

#ifdef _MSC_VER
#  pragma warning(push)
#  pragma warning(disable : 4127) // Conditional expression is constant
#endif

constexpr std::size_t fx_dynamic_extent {static_cast<std::size_t>(-1)};

// Returns b. Before C++17, a constant condition in a template gives a warning, but this call gives none
constexpr auto fx_is(const bool b) noexcept -> bool { return b; }

// The words of fx for a precision of p digits
constexpr auto fx_words(const int p) noexcept -> int { return p <= 7 ? 1 : p <= 16 ? 2 : 3; }

// One word gives 19 digits of a result, below 10^(scale10 + 1), and two or three words give 38
constexpr auto fx_scale10(const int words) noexcept -> int { return words == 1 ? 18 : 37; }

template <int words>
using fx_digits_t = std::conditional_t<words == 1, std::uint64_t, boost::int128::uint128_t>;

// A view of Extent elements of an array, as std::span: the size is in the type, or held for fx_dynamic_extent
template <typename Element, std::size_t Extent = fx_dynamic_extent>
class fx_span
{
private:
    Element* data_;

public:
    constexpr explicit fx_span(Element* data) noexcept : data_ {data} {}

    constexpr auto data() const noexcept -> Element* { return data_; }
    static constexpr auto size() noexcept -> std::size_t { return Extent; }

    template <typename Index>
    constexpr auto operator[](const Index i) const noexcept -> Element& { return data_[i]; }

    // The first count elements
    constexpr auto first(const int count) const noexcept -> fx_span<Element> { return {data_, static_cast<std::size_t>(count)}; }
};

template <typename Element>
class fx_span<Element, fx_dynamic_extent>
{
private:
    Element* data_;
    std::size_t size_;

public:
    constexpr fx_span(Element* data, const std::size_t size) noexcept : data_ {data}, size_ {size} {}

    // The same elements with the size held, and as const
    template <typename Other, std::size_t OtherExtent, std::enable_if_t<std::is_convertible<Other*, Element*>::value, bool> = true>
    constexpr fx_span(const fx_span<Other, OtherExtent> other) noexcept : data_ {other.data()}, size_ {other.size()} {}

    constexpr auto data() const noexcept -> Element* { return data_; }
    constexpr auto size() const noexcept -> std::size_t { return size_; }

    template <typename Index>
    constexpr auto operator[](const Index i) const noexcept -> Element& { return data_[i]; }
};

// The Count elements of the array a from offset, or all of them
template <int Count, typename Element, std::size_t M>
constexpr auto fx_make_span(Element (&a)[M], const int offset = 0) noexcept -> fx_span<Element, static_cast<std::size_t>(Count)>
{
    static_assert(0 <= Count && static_cast<std::size_t>(Count) <= M, "Count fits in the array");
    BOOST_DECIMAL_ASSERT(0 <= offset && static_cast<std::size_t>(offset + Count) <= M);
    return fx_span<Element, static_cast<std::size_t>(Count)> {a + offset};
}

template <typename Element, std::size_t M>
constexpr auto fx_make_span(Element (&a)[M]) noexcept -> fx_span<Element, M>
{
    return fx_span<Element, M> {a};
}

// The count elements of the array a from offset, with the count known at run time
template <typename Element, std::size_t M>
constexpr auto fx_make_span(Element (&a)[M], const int offset, const int count) noexcept -> fx_span<Element>
{
    BOOST_DECIMAL_ASSERT(0 <= offset && 0 <= count && static_cast<std::size_t>(offset + count) <= M);
    return fx_span<Element> {a + offset, static_cast<std::size_t>(count)};
}

// a * b + x + carry: returns the low word and puts the high word in carry. GCC keeps these words in registers,
// but not always the two halves of a uint128_t.
constexpr auto mul_add(const std::uint64_t a, const std::uint64_t b, const std::uint64_t x, std::uint64_t& carry) noexcept -> std::uint64_t
{
    std::uint64_t hi {};
    std::uint64_t lo {boost::int128::detail::umul(a, b, hi)};
    lo += x;
    hi += lo < x ? 1U : 0U;
    lo += carry;
    hi += lo < carry ? 1U : 0U;
    carry = hi;
    return lo;
}

// The four words of a * b, low word first, with mul_add: GCC keeps them in registers, but not those of umul256
BOOST_DECIMAL_FORCE_INLINE constexpr auto mul_words(const boost::int128::uint128_t& a, const boost::int128::uint128_t& b, std::uint64_t (&r)[4]) noexcept -> void
{
    const std::uint64_t x[2] {a.low, a.high};
    for (int i {}; i < 2; ++i)
    {
        std::uint64_t carry {};
        r[i] = mul_add(x[i], b.low, i == 0 ? 0U : r[i], carry);
        r[i + 1] = mul_add(x[i], b.high, i == 0 ? 0U : r[i + 1], carry);
        r[i + 2] = carry;
    }
}

// p += a * b, and the carry out of the last word of p. Store the carry in a statement of its own: GCC 8 at -O1
// and above gives wrong words for p[k] = fx_mul_add(p, ...).
template <std::size_t Extent, typename Word>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_mul_add(const fx_span<std::uint64_t, Extent> p, const fx_span<Word, Extent> b, const std::uint64_t a) noexcept -> std::uint64_t
{
    std::uint64_t c {};
    BOOST_DECIMAL_FX_UNROLL
    for (std::size_t j {}; j < Extent; ++j)
    {
        p[j] = mul_add(a, b[j], p[j], c);
    }
    return c;
}

// p += b, and the carry out of the last word of p
template <std::size_t Extent, typename Word>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_add_to(const fx_span<std::uint64_t, Extent> p, const fx_span<Word, Extent> b) noexcept -> std::uint64_t
{
    std::uint64_t c {};
    BOOST_DECIMAL_FX_UNROLL
    for (std::size_t j {}; j < Extent; ++j)
    {
        const std::uint64_t t {p[j] + b[j]};
        const std::uint64_t u {t + c};
        c = (t < p[j] ? 1U : 0U) + (u < t ? 1U : 0U);
        p[j] = u;
    }
    return c;
}

// r = the words of a with the word top above them, shifted right by 0 < s < 64. The two parts of a word have no
// common bits, and a sum in place of an or keeps GCC from shrd, which is slower.
template <std::size_t Extent, typename Word>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_shr_words(const fx_span<std::uint64_t, Extent> r, const fx_span<Word, Extent> a, const std::uint64_t top, const unsigned s) noexcept -> void
{
    BOOST_DECIMAL_ASSERT(0U < s && s < 64U);
    BOOST_DECIMAL_FX_UNROLL
    for (std::size_t i {}; i < Extent; ++i)
    {
        r[i] = (a[i] >> s) + ((i + 1U < r.size() ? a[i + 1U] : top) << (64U - s));
    }
}

// floor(z * log10(2)) for |z| <= 1650, and at most one less above: 78913 / 2^18 is just below log10(2)
constexpr auto fx_floor_log10_2(const int z) noexcept -> int
{
    // In 64 bits, as z * 78913 passes 32 bits from |z| = 27214 on
    const std::int64_t w {z};
    return static_cast<int>(w >= 0 ? (w * 78913) >> 18 : -((-w * 78913 + 262143) >> 18));
}

// The integer n < 4 in N words
template <int N>
constexpr auto fx_int(const std::uint64_t n) noexcept -> fx<N>
{
    fx<N> r {};
    r.w[N - 1] = n << 62U;
    return r;
}

template <int N>
constexpr auto fx_one() noexcept -> fx<N>
{
    return fx_int<N>(1U);
}

// a * b, truncated. The products below word N - 1 are left out, which takes off less
// than 4(N - 1) units in the last place.
template <int N>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_mul_body(const fx<N>& a, const fx<N>& b) noexcept -> fx<N>
{
    // One word without the array p, which GCC can keep in memory when it inlines this into a long function
    if (N == 1)
    {
        std::uint64_t hi {};
        const auto lo {boost::int128::detail::umul(a.w[0], b.w[0], hi)};
        fx<N> r {};
        r.w[0] = (lo >> 62U) + (hi << 2U);
        return r;
    }
    std::uint64_t p[static_cast<std::size_t>(2 * N)] {};
    BOOST_DECIMAL_FX_UNROLL
    for (int i {}; i < N; ++i)
    {
        const int j {i < N - 1 ? N - 1 - i : 0};
        std::uint64_t c {};
        BOOST_DECIMAL_FX_UNROLL
        for (int k {j}; k < N; ++k)
        {
            p[i + k] = mul_add(a.w[i], b.w[k], p[i + k], c);
        }
        p[i + N] = c;
    }
    fx<N> r {};
    fx_shr_words(fx_make_span(r.w), fx_make_span<N>(p, N - 1), p[2 * N - 1], 62U);
    return r;
}

// One and two words go in registers, so they are passed by value and not forced inline.
// Three words go through memory, so they are passed by reference and inlined.
template <int N>
constexpr auto fx_mul(const fx<N> a, const fx<N> b) noexcept -> std::enable_if_t<(N < 3), fx<N>>
{
    return fx_mul_body(a, b);
}

template <int N>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_mul(const fx<N>& a, const fx<N>& b) noexcept -> std::enable_if_t<(N == 3), fx<N>>
{
    return fx_mul_body(a, b);
}

// More words are for a last step that is rare: one copy of the code
template <int N>
BOOST_DECIMAL_NO_INLINE constexpr auto fx_mul(const fx<N>& a, const fx<N>& b) noexcept -> std::enable_if_t<(N > 3), fx<N>>
{
    return fx_mul_body(a, b);
}

// a - b modulo 2^(64N), which is a - b for a >= b.
template <int N>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_sub_body(const fx<N>& a, const fx<N>& b) noexcept -> fx<N>
{
    fx<N> r {};
    std::uint64_t borrow {};
    BOOST_DECIMAL_FX_UNROLL
    for (int i {}; i < N; ++i)
    {
        const std::uint64_t t {a.w[i] - b.w[i] - borrow};
        borrow = (a.w[i] < b.w[i] || (a.w[i] == b.w[i] && borrow != 0U)) ? 1U : 0U;
        r.w[i] = t;
    }
    return r;
}

// The arguments are passed as for fx_mul.
template <int N>
constexpr auto fx_sub(const fx<N> a, const fx<N> b) noexcept -> std::enable_if_t<(N < 3), fx<N>>
{
    return fx_sub_body(a, b);
}

template <int N>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_sub(const fx<N>& a, const fx<N>& b) noexcept -> std::enable_if_t<(N == 3), fx<N>>
{
    return fx_sub_body(a, b);
}

// More words are for a last step that is rare: one copy of the code
template <int N>
BOOST_DECIMAL_NO_INLINE constexpr auto fx_sub(const fx<N>& a, const fx<N>& b) noexcept -> std::enable_if_t<(N > 3), fx<N>>
{
    return fx_sub_body(a, b);
}

// a + b modulo 2^(64N), which is a + b for a + b < 4.
template <int N>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_add_body(const fx<N>& a, const fx<N>& b) noexcept -> fx<N>
{
    fx<N> r {a};
    fx_add_to(fx_make_span(r.w), fx_make_span(b.w));
    return r;
}

// The arguments are passed as for fx_mul.
template <int N>
constexpr auto fx_add(const fx<N> a, const fx<N> b) noexcept -> std::enable_if_t<(N < 3), fx<N>>
{
    return fx_add_body(a, b);
}

template <int N>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_add(const fx<N>& a, const fx<N>& b) noexcept -> std::enable_if_t<(N == 3), fx<N>>
{
    return fx_add_body(a, b);
}

// More words are for a last step that is rare: one copy of the code
template <int N>
BOOST_DECIMAL_NO_INLINE constexpr auto fx_add(const fx<N>& a, const fx<N>& b) noexcept -> std::enable_if_t<(N > 3), fx<N>>
{
    return fx_add_body(a, b);
}

// a / 2^s, truncated, for s < 64.
template <int N>
constexpr auto fx_shr(const fx<N>& a, const unsigned s) noexcept -> fx<N>
{
    if (s == 0U)
    {
        return a;
    }
    fx<N> r {};
    fx_shr_words(fx_make_span(r.w), fx_make_span(a.w), 0U, s);
    return r;
}

// a * 2^-s for s of 0 or 1 with no branch, as a product of two values in [1, 2) is at least 2 for about half of them
template <int N>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_shr01(const fx<N>& a, const unsigned s) noexcept -> fx<N>
{
    fx<N> r {};
    BOOST_DECIMAL_FX_UNROLL
    for (int i {}; i < N - 1; ++i)
    {
        r.w[i] = (a.w[i] >> s) | ((a.w[i + 1] << 63U) & (0U - std::uint64_t {s}));
    }
    r.w[N - 1] = a.w[N - 1] >> s;
    return r;
}

// a * 2^s, for a * 2^s < 4 and 0 < s < 64.
template <int N>
constexpr auto fx_shl(fx<N> a, const unsigned s) noexcept -> fx<N>
{
    BOOST_DECIMAL_ASSERT(0U < s && s < 64U);
    for (int i {N - 1}; i > 0; --i)
    {
        a.w[i] = (a.w[i] << s) | (a.w[i - 1] >> (64U - s));
    }
    a.w[0] <<= s;
    return a;
}

// a * n / 2^s, truncated, for 0 < s < 64 and a * n / 2^s < 4.
template <int N>
constexpr auto fx_mul_shr(const fx<N>& a, const std::uint64_t n, const unsigned s) noexcept -> fx<N>
{
    std::uint64_t p[static_cast<std::size_t>(N + 1)] {};
    const auto carry {fx_mul_add(fx_make_span<N>(p), fx_make_span(a.w), n)};
    p[N] = carry;
    fx<N> r {};
    fx_shr_words(fx_make_span(r.w), fx_make_span<N>(p), p[N], s);
    return r;
}

// The low N words of the words a
template <int N, std::size_t M>
constexpr auto fx_low(const std::uint64_t (&a)[M]) noexcept -> fx<N>
{
    static_assert(static_cast<std::size_t>(N) <= M, "a has N words");
    fx<N> r {};
    for (int i {}; i < N; ++i)
    {
        r.w[i] = a[i];
    }
    return r;
}

// The fraction of the value in the words a with the scale of fx<N>, below 1
template <int N, std::size_t M>
constexpr auto fx_frac(const std::uint64_t (&a)[M]) noexcept -> fx<N>
{
    auto r {fx_low<N>(a)};
    r.w[N - 1] &= (UINT64_C(1) << 62U) - 1U;
    return r;
}

// a * n, truncated to N words, for a * n < 4
template <int N>
constexpr auto fx_mul_small(const fx<N>& a, const std::uint64_t n) noexcept -> fx<N>
{
    fx<N> r {};
    fx_mul_add(fx_make_span(r.w), fx_make_span(a.w), n);
    return r;
}

// a / d, truncated, for d > 0
template <int N>
constexpr auto fx_div_small(const fx<N>& a, const std::uint64_t d) noexcept -> fx<N>
{
    fx<N> r {};
    std::uint64_t rem {};
    for (int i {N - 1}; i >= 0; --i)
    {
        r.w[i] = boost::int128::detail::udiv_2by1(rem, a.w[i], d, rem);
    }
    return r;
}

// n / d, truncated, for n < d: n * 2^(64N - 2) / d word by word, with n / 4 above the top word
template <int N>
constexpr auto fx_ratio(const std::uint64_t n, const std::uint64_t d) noexcept -> fx<N>
{
    fx<N> r {};
    std::uint64_t rem {n >> 2U};
    for (int i {N - 1}; i >= 0; --i)
    {
        r.w[i] = boost::int128::detail::udiv_2by1(rem, i == N - 1 ? n << 62U : 0U, d, rem);
    }
    return r;
}

template <int N>
constexpr auto fx_is_zero(const fx<N>& a) noexcept -> bool
{
    for (int i {}; i < N; ++i)
    {
        if (a.w[i] != 0U)
        {
            return false;
        }
    }
    return true;
}

// The top N words of a, which truncates it to N words
template <int N, int M>
constexpr auto fx_top(const fx<M>& a) noexcept -> fx<N>
{
    static_assert(N <= M, "a has N words");
    fx<N> r {};
    for (int i {}; i < N; ++i)
    {
        r.w[i] = a.w[M - N + i];
    }
    return r;
}

// The top word of a * 2^s for 0 < s < 64, truncated
constexpr auto fx_top_shl(const fx<2>& a, const unsigned s) noexcept -> fx<1>
{
    return {{(a.w[1] << s) | (a.w[0] >> (64U - s))}};
}

// a with M words as N >= M words, with the low words zero
template <int N, int M>
constexpr auto fx_extend(const fx<M>& a) noexcept -> fx<N>
{
    static_assert(N >= M, "a fits in N words");
    fx<N> r {};
    for (int i {}; i < M; ++i)
    {
        r.w[N - M + i] = a.w[i];
    }
    return r;
}

// The words of the start value of a Newton step in N words: N - 1 words, or N / 2 + 1 words for more than three words,
// which hold more than half of the bits
constexpr auto fx_seed_words(const int n) noexcept -> int { return n > 3 ? n / 2 + 1 : n > 1 ? n - 1 : 1; }

// 1 / d for 1/2 <= d < 2. The guess floor(2^124 / top word) in one word has an error below 2^-60, and a Newton
// step r * (2 - d * r) in N words from 1 / d in fx_seed_words(N) words doubles the correct bits: the error is below
// 2^-60N.
template <int N>
constexpr auto fx_recip(const fx<N>& d) noexcept -> fx<N>
{
    fx<N> r {};
    if (N == 1)
    {
        std::uint64_t rem {};
        r.w[0] = boost::int128::detail::udiv_2by1(UINT64_C(1) << 60U, 0U, d.w[N - 1], rem);
        return r;
    }
    r = fx_extend<N>(fx_recip(fx_top<fx_seed_words(N)>(d)));
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(N > 3))
    {
        return fx_mul(r, fx_sub(fx_int<N>(2U), fx_mul(d, r)));
    }
    else
    {
        return fx_mul_body(r, fx_sub(fx_int<N>(2U), fx_mul_body(d, r)));
    }
}

// a / b for a / b < 4, with one division in one word, else for 1/2 <= b < 2 as a * (1 / b)
template <int N>
constexpr auto fx_div(const fx<N>& a, const fx<N>& b) noexcept -> fx<N>
{
    if (N == 1)
    {
        fx<N> r {};
        std::uint64_t rem {};
        r.w[0] = boost::int128::detail::udiv_2by1(a.w[0] >> 2U, a.w[0] << 62U, b.w[0], rem);
        return r;
    }
    return fx_mul(a, fx_recip(b));
}

// The Newton step r * (3 - d * r^2) / 2 toward 1 / sqrt(d), which doubles the correct bits of r. Forced inline:
// else GCC 16.2 at -O2 for x86-64 gives each decimal128_t acosh call more instructions.
template <int N>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_rsqrt_step(const fx<N>& d, const fx<N>& r) noexcept -> fx<N>
{
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(N > 3))
    {
        return fx_shr(fx_mul(r, fx_sub(fx_int<N>(3U), fx_mul(d, fx_mul(r, r)))), 1U);
    }
    else
    {
        return fx_shr(fx_mul_body(r, fx_sub(fx_int<N>(3U), fx_mul_body(d, fx_mul_body(r, r)))), 1U);
    }
}

// 1 / sqrt(d) for 1 <= d < 4. A table guess within 2^-9 and a first step in 64 bits, lowered by 2^-27, leave r below
// 1 / sqrt(d) by 2^-28 to 2^-17: Steps - 1 more steps in one word, then one in N words from 1 / sqrt(d) in
// fx_seed_words(N) words. The table index is the top 7 bits below the leading one of d, whose place h is bit 62 for
// d < 2 and bit 63 above.
template <int N, int Steps = 3>
constexpr auto fx_rsqrt(const fx<N>& d) noexcept -> fx<N>
{
    fx<N> r {};
    if (N == 1)
    {
        const auto h {static_cast<unsigned>(d.w[0] >> 63U)};
        const std::uint64_t g {fx_table::rsqrt_guess[(h << 7U) | ((d.w[0] >> (55U + h)) & 127U)]};
        r.w[0] = (g * (((UINT64_C(3) << 60U) - (UINT64_C(1) << 34U) - (d.w[0] >> 34U) * (g * g)) >> 30U)) << 15U;
        for (int i {1}; i < Steps; ++i)
        {
            r = fx_rsqrt_step(d, r);
        }
        return r;
    }
    r = fx_extend<N>(fx_rsqrt<fx_seed_words(N), Steps>(fx_top<fx_seed_words(N)>(d)));
    return fx_rsqrt_step(d, r);
}

// sqrt(d) for 0 < d < 4 with d >= 2^-62: d * 4^k is in [1, 4), and sqrt(d) = sqrt(d * 4^k) / 2^k.
template <int N, int Steps = 2>
constexpr auto fx_sqrt(const fx<N>& d) noexcept -> fx<N>
{
    const auto k {static_cast<unsigned>(countl_zero(d.w[N - 1]) / 2)};
    const auto m {k == 0U ? d : fx_shl(d, 2U * k)};

    // One word: r = 1 / sqrt(m) to 34 bits from below, s = m * r, and s + r * (m - s^2) / 2 with m - s^2 >= 0.
    // With Steps = 1, r has 17 bits and the result about 33.
    if (N == 1)
    {
        const auto r {fx_rsqrt<N, Steps>(m)};
        const auto s {fx_mul(m, r)};
        return fx_shr(fx_add(s, fx_shr(fx_mul(r, fx_sub(m, fx_mul(s, s))), 1U)), k);
    }
    return fx_shr(fx_mul(m, fx_rsqrt(m)), k);
}

// a * 2^s, truncated, for any s and a * 2^s < 4
template <int N>
constexpr auto fx_shift(const fx<N>& a, const int s) noexcept -> fx<N>
{
    // |s| in unsigned, as -s overflows for INT_MIN
    const unsigned u {s < 0 ? 0U - static_cast<unsigned>(s) : static_cast<unsigned>(s)};
    const auto q {static_cast<int>(u / 64U)};
    const unsigned b {u % 64U};
    fx<N> r {};
    for (int i {}; i < N; ++i)
    {
        const int j {s < 0 ? i + q : i - q};
        r.w[i] = (j >= 0 && j < N) ? a.w[j] : 0U;
    }
    if (b == 0U)
    {
        return r;
    }
    return s < 0 ? fx_shr(r, b) : fx_shl(r, b);
}

// The count of leading zero bits, 64N for zero
template <int N>
constexpr auto fx_countl_zero(const fx<N>& a) noexcept -> int
{
    int n {};
    for (int i {N - 1}; i >= 0; --i)
    {
        if (a.w[i] != 0U)
        {
            return n + countl_zero(a.w[i]);
        }
        n += 64;
    }
    return n;
}

// a < b
template <int N>
constexpr auto fx_less(const fx<N>& a, const fx<N>& b) noexcept -> bool
{
    for (int i {N - 1}; i > 0; --i)
    {
        if (a.w[i] != b.w[i])
        {
            return a.w[i] < b.w[i];
        }
    }
    return a.w[0] < b.w[0];
}

// min(a, 1 - 2^-(64N - 2)): a value that must be below one stays below one.
template <int N>
constexpr auto fx_clamp_below_one(const fx<N>& a) noexcept -> fx<N>
{
    if (a.w[N - 1] < (UINT64_C(1) << 62U))
    {
        return a;
    }
    fx<N> r {};
    for (int i {}; i < N - 1; ++i)
    {
        r.w[i] = ~UINT64_C(0);
    }
    r.w[N - 1] = (UINT64_C(1) << 62U) - 1U;
    return r;
}

// |c0| - z*(|c1| - z*(|c2| - ...)), for coefficients that alternate in sign.
template <int N, std::size_t M>
constexpr auto fx_alternating(const fx<N>& z, const fx<N> (&c)[M]) noexcept -> fx<N>
{
    fx<N> s {c[M - 1]};
    for (std::size_t i {M - 1}; i-- > 0U;)
    {
        s = fx_sub(c[i], fx_mul(z, s));
    }
    return s;
}

// c0 - u c1 + u^2 c2 - ..., or c0 + u c1 + ... with add, for two or more coefficients in one word: the even terms
// and the odd terms as two chains in u^2, which run in parallel.
template <int M, std::size_t Extent>
constexpr auto fx_even_odd(const fx<1>& u, const fx_span<const fx<M>, Extent> c, const bool add) noexcept -> fx<1>
{
    BOOST_DECIMAL_ASSERT(c.size() >= 2U);
    const auto v {fx_mul(u, u)};
    std::size_t k {c.size() - 1U};
    auto s0 {fx_top<1>(c[k])};
    auto s1 {fx_top<1>(c[k - 1U])};
    while (k >= 3U)
    {
        k -= 2U;
        s0 = fx_add(fx_top<1>(c[k]), fx_mul(v, s0));
        s1 = fx_add(fx_top<1>(c[k - 1U]), fx_mul(v, s1));
    }
    auto even {s1};
    auto odd {s0};
    if (k == 2U)
    {
        even = fx_add(fx_top<1>(c[0]), fx_mul(v, s0));
        odd = s1;
    }
    const auto uo {fx_mul(u, odd)};
    return add ? fx_add(even, uo) : fx_sub(even, uo);
}

// c0 + z*(c1 + z*(c2 + ...)), for coefficients that are all positive.
template <int N, std::size_t M>
constexpr auto fx_horner(const fx<N>& z, const fx<N> (&c)[M]) noexcept -> fx<N>
{
    fx<N> s {c[M - 1]};
    for (std::size_t i {M - 1}; i-- > 0U;)
    {
        s = fx_add(c[i], fx_mul(z, s));
    }
    return s;
}

// c[lo] + t*(c[lo + 1] + ... + t*(c[hi - 1] + t*s)) in W words, from a table of three words. With Alt the
// terms alternate in sign: |c[lo]| - t*(|c[lo + 1]| - ...).
template <bool Alt, int W, std::size_t M>
constexpr auto fx_horner_range(const fx<W>& t, const fx<3> (&c)[M], const std::size_t lo, std::size_t hi, fx<W> s) noexcept -> fx<W>
{
    while (hi > lo)
    {
        --hi;
        s = Alt ? fx_sub(fx_top<W>(c[hi]), fx_mul(t, s)) : fx_add(fx_top<W>(c[hi]), fx_mul(t, s));
    }
    return s;
}

// The series of K terms c[0] + t*(c[1] + ...) for a small t. The terms from A on are below t^A and take
// two words, and the terms from B on take one word: the error of each part stays below that of the sum.
template <bool Alt, std::size_t K, std::size_t A, std::size_t B, std::size_t M>
constexpr auto fx_series(const fx<1>& t, const fx<3> (&c)[M]) noexcept -> fx<1>
{
    static_assert(K <= M, "the table has K terms");
    return fx_horner_range<Alt>(t, c, 0U, K, fx<1> {});
}

template <bool Alt, std::size_t K, std::size_t A, std::size_t B, std::size_t M>
constexpr auto fx_series(const fx<2>& t, const fx<3> (&c)[M]) noexcept -> fx<2>
{
    static_assert(A <= K && K <= M, "the table has K terms, and the split A is in order");
    const auto low {fx_horner_range<Alt>(fx_top<1>(t), c, A, K, fx<1> {})};
    return fx_horner_range<Alt>(t, c, 0U, A, fx_extend<2>(low));
}

template <bool Alt, std::size_t K, std::size_t A, std::size_t B, std::size_t M>
constexpr auto fx_series(const fx<3>& t, const fx<3> (&c)[M]) noexcept -> fx<3>
{
    static_assert(A <= B && B <= K && K <= M, "the table has K terms, and the splits A and B are in order");
    const auto low {fx_horner_range<Alt>(fx_top<1>(t), c, B, K, fx<1> {})};
    const auto mid {fx_horner_range<Alt>(fx_top<2>(t), c, A, B, fx_extend<2>(low))};
    return fx_horner_range<Alt>(t, c, 0U, A, fx_extend<3>(mid));
}

// The alternating sum of the tail terms by Horner's rule in one word, for the top word z1 of z
template <std::size_t K>
constexpr auto fx_tail_sum(const std::uint64_t z1, const std::uint64_t (&tail)[K]) noexcept -> std::uint64_t
{
    std::uint64_t t {tail[K - 1]};
    for (std::size_t i {K - 1}; i-- > 0U;)
    {
        t = tail[i] - ((static_cast<boost::int128::uint128_t>(z1) * t).high << 2U);
    }
    return t;
}

// fx_alternating, with the terms from z^M on in one word scaled by 2^(62 + Shift): their weight is small
// enough that 64 bits of them keep the error of the sum below 2^-(64N - 2).
template <int Shift, int N, std::size_t M, std::size_t K>
constexpr auto fx_alternating_split(const fx<N>& z, const fx<N> (&head)[M], const std::uint64_t (&tail)[K]) noexcept -> fx<N>
{
    static_assert(0 <= Shift && Shift < 64 * (N - 1), "the tail must fit in the N words");

    const std::uint64_t t {fx_tail_sum(z.w[N - 1], tail)};

    // t * 2^-(62 + Shift) in N words
    fx<N> s {};
    constexpr int pos {64 * (N - 1) - Shift};
    constexpr int word {pos / 64};
    constexpr int bit {pos % 64};
    s.w[word] = t << bit;
    if (bit != 0 && word + 1 < N)
    {
        s.w[word + 1] = t >> (64 - bit);
    }
    for (std::size_t i {M}; i-- > 0U;)
    {
        s = fx_sub(head[i], fx_mul(z, s));
    }
    return s;
}

// The high 128 bits of a * b.
constexpr auto fx_mul_high(const boost::int128::uint128_t& a, const boost::int128::uint128_t& b) noexcept -> boost::int128::uint128_t
{
    std::uint64_t ll {};
    std::uint64_t lh {};
    std::uint64_t hl {};
    std::uint64_t hh {};
    boost::int128::detail::umul(a.low, b.low, ll);
    const auto mid {mul_add(a.low, b.high, ll, lh)};
    mul_add(a.high, b.low, mid, hl);
    const auto low {mul_add(a.high, b.high, lh, hh)};
    const auto sum {low + hl};
    return {hh + (sum < hl ? 1U : 0U), sum};
}

// The middle terms and the tail of fx_alternating_split for three words, for the top two words z2 of z
template <int MidShift, int TailShift, std::size_t K, std::size_t L>
constexpr auto fx_mid_sum(const boost::int128::uint128_t& z2, const boost::int128::uint128_t (&mid)[K], const std::uint64_t (&tail)[L]) noexcept -> boost::int128::uint128_t
{
    static_assert(0 < MidShift && MidShift < 64, "the middle terms must fit in the three words");
    static_assert(0 <= 64 + MidShift - TailShift && 64 + MidShift - TailShift < 64, "the tail must fit in 128 bits");

    const std::uint64_t t {fx_tail_sum(z2.high, tail)};
    auto u {static_cast<boost::int128::uint128_t>(t) << (64 + MidShift - TailShift)};
    for (std::size_t i {K}; i-- > 0U;)
    {
        u = mid[i] - (fx_mul_high(z2, u) << 2U);
    }
    return u;
}

// For three words: the terms from z^M on in 128 bits scaled by 2^(126 + MidShift), and the terms
// after those in one word scaled by 2^(62 + TailShift).
template <int MidShift, int TailShift, std::size_t M, std::size_t K, std::size_t L>
constexpr auto fx_alternating_split(const fx<3>& z, const fx<3> (&head)[M], const boost::int128::uint128_t (&mid)[K],
                                    const std::uint64_t (&tail)[L]) noexcept -> fx<3>
{
    const auto u {fx_mid_sum<MidShift, TailShift>(boost::int128::uint128_t {z.w[2], z.w[1]}, mid, tail)};

    // u * 2^-(126 + MidShift) in three words
    constexpr int pos {64 - MidShift};
    fx<3> s {};
    s.w[0] = u.low << pos;
    s.w[1] = (u.low >> (64 - pos)) | (u.high << pos);
    s.w[2] = u.high >> (64 - pos);
    for (std::size_t i {M}; i-- > 0U;)
    {
        s = fx_sub(head[i], fx_mul(z, s));
    }
    return s;
}

// fx_alternating_split for three words in two words, with the top two words of each head term
template <int MidShift, int TailShift, std::size_t M, std::size_t K, std::size_t L>
constexpr auto fx_alternating_top(const fx<2>& z, const fx<3> (&head)[M], const boost::int128::uint128_t (&mid)[K],
                                  const std::uint64_t (&tail)[L]) noexcept -> fx<2>
{
    const auto u {fx_mid_sum<MidShift, TailShift>(boost::int128::uint128_t {z.w[1], z.w[0]}, mid, tail)};
    fx<2> s {{(u.low >> MidShift) | (u.high << (64 - MidShift)), u.high >> MidShift}};
    for (std::size_t i {M}; i-- > 0U;)
    {
        s = fx_sub(fx_top<2>(head[i]), fx_mul(z, s));
    }
    return s;
}

// sig * 10^-k as fixed point, for 38 <= k < 110, else 0. With k = 38 + 9a + b, sig * 10^(8 - b) is exact in
// three words; times 2^(64N + 190) / 10^(46 + 9a) it is sig * 10^-k * 2^(64N + 190): drop 192 bits.
template <int N>
constexpr auto fx_from_far(const boost::int128::uint128_t& sig, const int k) noexcept -> fx<N>
{
    constexpr int rows {static_cast<int>(sizeof(fx_table::pow10_neg) / sizeof(fx_table::pow10_neg[0]))};
    static_assert(N <= 3, "the table rows have N + 1 words");

    fx<N> r {};
    if (k < 38 || k >= 38 + 9 * rows)
    {
        return r;
    }
    const auto f {pow10(static_cast<std::uint64_t>(8 - (k - 38) % 9))};
    const auto lo {static_cast<boost::int128::uint128_t>(sig.low) * f};
    const auto hi {static_cast<boost::int128::uint128_t>(sig.high) * f + lo.high};
    const std::uint64_t g[3] {lo.low, hi.low, hi.high};
    const auto& q {fx_table::pow10_neg[(k - 38) / 9]};

    std::uint64_t p[static_cast<std::size_t>(N + 4)] {};
    BOOST_DECIMAL_FX_UNROLL
    for (int i {}; i < 3; ++i)
    {
        const auto carry {fx_mul_add(fx_make_span<N + 1>(p, i), fx_make_span<N + 1>(q.w, 3 - N), g[i])};
        p[i + N + 1] = carry;
    }
    for (int i {}; i < N; ++i)
    {
        r.w[i] = p[i + 3];
    }
    return r;
}

// sig * 10^-k as fixed point, for sig * 10^-k < 1 and k < 110, else 0 for k >= 110
template <int N>
constexpr auto fx_from_decimal(boost::int128::uint128_t sig, int k) noexcept -> fx<N>
{
    // One word, k <= 19: g = sig * 10^(19 - k) < 10^19 times ceil(2^190 / 10^19) / 2^128 is above sig * 2^62 / 10^k
    // by less than 2^-64, and a fraction of sig * 2^(62 - k) / 5^k is at least 5^-19: the floor is exact
    BOOST_DECIMAL_IF_CONSTEXPR (N == 1)
    {
        if (k <= 19)
        {
            const auto g {sig.low * pow10(static_cast<std::uint64_t>(19 - k))};
            const auto lo {static_cast<boost::int128::uint128_t>(g) * UINT64_C(0x9598F4F1E8361973)};
            fx<N> r {};
            r.w[0] = (static_cast<boost::int128::uint128_t>(g) * UINT64_C(0x760F253EDB4AB0D2) + lo.high).high;
            return r;
        }
    }
    if (k < 38)
    {
        sig *= pow10(static_cast<boost::int128::uint128_t>(38 - k));
        k = 38;
    }
    return fx_from_far<N>(sig, k);
}

// floor(sig * f) for the value f of the words, which is the integer of the words over 2^(64N - 2), and the next 64 bits
// of the fraction in rest. The caller keeps sig * f below 2^128: for example sig < 10^38 and f <= 1.5.
template <int N>
constexpr auto fx_scale(const boost::int128::uint128_t& sig, const fx<N>& f, std::uint64_t& rest) noexcept -> boost::int128::uint128_t
{
    std::uint64_t p[static_cast<std::size_t>(N + 2)] {};
    const std::uint64_t g[2] {sig.low, sig.high};
    BOOST_DECIMAL_FX_UNROLL
    for (int i {}; i < 2; ++i)
    {
        const auto carry {fx_mul_add(fx_make_span<N>(p, i), fx_make_span(f.w), g[i])};
        p[i + N] = carry;
    }
    std::uint64_t r[2] {};
    fx_shr_words(fx_make_span(r), fx_make_span<2>(p, N - 1), p[N + 1], 62U);
    rest = (p[N - 1] << 2U) + (N > 1 ? p[N > 1 ? N - 2 : 0] >> 62U : 0U);
    return boost::int128::uint128_t {r[1], r[0]};
}

// The same without the fraction
template <int N>
constexpr auto fx_scale(const boost::int128::uint128_t& sig, const fx<N>& f) noexcept -> boost::int128::uint128_t
{
    std::uint64_t rest {};
    return fx_scale(sig, f, rest);
}

// floor(m + c), or floor(m - c) for sub, with c = m * g * 10^-s > 0: the rest of a series past its exact lead term m,
// with g in its own precision. A transcendental value is never an exact multiple of the unit, so c is not an integer.
template <int N>
constexpr auto fx_lead_digits(const boost::int128::uint128_t& m, const fx<N>& g, const int s, const bool sub) noexcept -> boost::int128::uint128_t
{
    const auto d {fx_scale(m, g)};
    const auto q {s < 39 ? d / pow10(static_cast<boost::int128::uint128_t>(s)) : boost::int128::uint128_t {}};
    return sub ? m - q - 1U : m + q;
}

// The same with the next 64 bits of the fraction in rest
template <int N>
constexpr auto fx_lead_digits(const boost::int128::uint128_t& m, const fx<N>& g, const int s, const bool sub, std::uint64_t& rest) noexcept -> boost::int128::uint128_t
{
    std::uint64_t f {};
    const auto d {fx_scale(m, g, f)};
    boost::int128::uint128_t q {};
    if (s < 39)
    {
        // d + f / 2^64 over 10^s: the quotient and the first 64 bits of its fraction
        const auto ten {pow10(static_cast<boost::int128::uint128_t>(s))};
        q = d / ten;
        const auto left {d - q * ten};
        f = impl::div_mod(u256 {0U, left.high, left.low, f}, ten).quotient.bytes[0];
    }
    else
    {
        f = 0U;
    }
    rest = sub ? ~f : f;
    return sub ? m - q - 1U : m + q;
}

// x = sig * 10^-k = t * 10^-a with t in [0.1, 1), as t in N words, and a in a
template <int N>
constexpr auto fx_lead_t(const boost::int128::uint128_t& sig, const int k, int& a) noexcept -> fx<N>
{
    const int nd {num_digits(sig)};
    a = k - nd;
    return fx_from_decimal<N>(sig, nd);
}

// fx_scale for sig + tail / 2^64, with the next 64 bits of the fraction in rest
template <int N>
constexpr auto fx_scale(const boost::int128::uint128_t& sig, const std::uint64_t tail, const fx<N>& f, std::uint64_t* const rest = nullptr) noexcept -> boost::int128::uint128_t
{
    std::uint64_t p[static_cast<std::size_t>(N + 3)] {};
    const std::uint64_t g[3] {tail, sig.low, sig.high};
    BOOST_DECIMAL_FX_UNROLL
    for (int i {}; i < 3; ++i)
    {
        const auto carry {fx_mul_add(fx_make_span<N>(p, i), fx_make_span(f.w), g[i])};
        p[i + N] = carry;
    }
    if (rest != nullptr)
    {
        *rest = (p[N] << 2U) | (p[N - 1] >> 62U);
    }
    std::uint64_t r[2] {};
    fx_shr_words(fx_make_span(r), fx_make_span<2>(p, N), p[N + 2], 62U);
    return boost::int128::uint128_t {r[1], r[0]};
}

// s * 10^e with precision digits in s and a rest of an inexact value below them, not zero and not one half, rounded in
// the current mode for a result in the normal range: above_half says that the rest is above one half of a unit of s
template <typename T>
constexpr auto fx_round_rest(typename T::significand_type s, int e, const bool neg, const bool above_half) noexcept -> T
{
    // With a rest that is not zero or a tie, the nearest modes round up above half, and the directed modes by the sign
    // Not const, as current_rounding_mode says
    auto mode {current_rounding_mode()};
    if (mode == rounding_mode::fe_dec_upward ? !neg
        : mode == rounding_mode::fe_dec_downward ? neg : mode != rounding_mode::fe_dec_toward_zero && above_half)
    {
        if (s == max_significand_v<T>)
        {
            s = max_significand_v<T> / 10U;
            ++e;
        }
        ++s;
    }
    return pack_in_range<T>(s, e, neg);
}

// The same for q with precision + 1 digits: its last digit 5 or more gives above_half, as the rest below q is not zero
template <typename T, typename U>
constexpr auto fx_round_kept(const U q, const int e, const bool neg) noexcept -> T
{
    const auto d {impl::divmod10(static_cast<typename T::significand_type>(q))};
    return fx_round_rest<T>(d.quotient, e + 1, neg, d.remainder >= 5U);
}

// sig * 10^e rounded once, for a sig of 37 to 39 digits that truncates an inexact value: precision + 1 digits and
// a sticky rest. Near the subnormals the constructor rounds, and sig + 1 rounds the same where sig ends in 0.
template <typename T>
constexpr auto fx_round(boost::int128::uint128_t sig, int e, const bool neg) noexcept -> T
{
    constexpr int p {precision_v<T>};
    constexpr auto p37 {pow10(static_cast<boost::int128::uint128_t>(37))};
    if (sig >= pow10(static_cast<boost::int128::uint128_t>(36)) && e + 37 - p >= etiny_v<T>)
    {
        const int len {sig >= p37 * 10U ? 39 : sig >= p37 ? 38 : 37};
        const int drop {len - p - 1};
        const auto d {impl::divmod_pow10_dispatch(sig, drop + (p > 19), pow10(static_cast<boost::int128::uint128_t>(drop + (p > 19))))};
        if (p > 19)
        {
            // One division for a significand of two words: the rest gives the digit that the nearest modes round by
            const bool above_half {d.remainder.low >= 5U * pow10(static_cast<std::uint64_t>(drop))};
            return fx_round_rest<T>(static_cast<typename T::significand_type>(d.quotient), e + drop + 1, neg, above_half);
        }
        return fx_round_kept<T>(d.quotient, e + drop, neg);
    }

    if (sig < p37)
    {
        sig *= 10U;
        --e;
    }

    // The constructor drops 4 digits or more, so a last 0 can give an exact value or a tie but a last 5 cannot.
    // 2^64 = 1 (mod 5), thus sig = high + low (mod 5). The maximum ends in 5, thus sig + 1 does not wrap.
    if ((sig.low & 1U) == 0U && (sig.high % 5U + sig.low % 5U) % 5U == 0U)
    {
        sig += 1U;
    }
    return T {sig, e, neg};
}

// The same for a sig of 17 to 20 digits from one word, for decimal32_t: keep 8 digits
template <typename T>
constexpr auto fx_round(std::uint64_t sig, const int e, const bool neg) noexcept -> T
{
    static_assert(precision_v<T> == 7, "one word is for decimal32_t");
    if (e + 10 >= etiny_v<T>)
    {
        // Keep 8 of the 20, 19, 18 or 17 digits
        if (sig >= pow10(static_cast<std::uint64_t>(19)))
        {
            return fx_round_kept<T>(sig / pow10(static_cast<std::uint64_t>(12)), e + 12, neg);
        }
        if (sig >= pow10(static_cast<std::uint64_t>(18)))
        {
            return fx_round_kept<T>(sig / pow10(static_cast<std::uint64_t>(11)), e + 11, neg);
        }
        if (sig >= pow10(static_cast<std::uint64_t>(17)))
        {
            return fx_round_kept<T>(sig / pow10(static_cast<std::uint64_t>(10)), e + 10, neg);
        }
        if (sig >= pow10(static_cast<std::uint64_t>(16)))
        {
            return fx_round_kept<T>(sig / pow10(static_cast<std::uint64_t>(9)), e + 9, neg);
        }
    }

    // As above: the constructor drops 10 digits or more, and the maximum ends in 5
    if (sig % 10U == 0U)
    {
        sig += 1U;
    }
    return T {sig, e, neg};
}

// sig * 10^e * s rounded once, for s in (0, 1] and a result below |x| = sig * 10^e
template <typename T, int N>
constexpr auto fx_round_below_x(const boost::int128::uint128_t& sig, const int e, const fx<N>& s, const bool neg) noexcept -> T
{
    constexpr int shift {fx_scale10(N) + 1 - precision_v<T>};
    const auto m {sig * pow10(static_cast<boost::int128::uint128_t>(shift))};
    auto digits {fx_scale(m, s)};
    if (digits >= m)
    {
        digits = m - 1U;
    }
    return fx_round<T>(static_cast<fx_digits_t<N>>(digits), e - shift, neg);
}

// For |x| < 10^-t with these t digits, x^2 is below 10^-p: f(x) = x + c x^3 + ... with |c| <= 1/3 rounds as a
// value next to x.
constexpr auto fx_tiny_digits(const int p) noexcept -> int
{
    return (p + 1) / 2;
}

// A value next above |x| = sig * 10^e with up, else next below it, rounded once, for a sig of precision digits
template <typename T>
constexpr auto fx_round_next_to_x(const boost::int128::uint128_t& sig, const int e, const bool neg, const bool up) noexcept -> T
{
    constexpr int words {fx_words(precision_v<T>)};
    constexpr int shift {fx_scale10(words) + 1 - precision_v<T>};
    const auto m {sig * pow10(static_cast<boost::int128::uint128_t>(shift))};
    return fx_round<T>(static_cast<fx_digits_t<words>>(up ? m : m - 1U), e - shift, neg);
}

// sig modulo m, the distance of the boundaries for decimal128_t where sig has 37 to 39 digits: 500, 5000 or 50000
constexpr auto fx_boundary_rest(const boost::int128::uint128_t& sig, std::uint64_t& m) noexcept -> std::uint64_t
{
    // 2^64 = 1616 (mod 50000), and 500 and 5000 divide 50000.
    // Constant divisors, as a division by m takes a divide instruction
    const std::uint64_t r50 {((sig.high % 50000U) * 1616U + sig.low % 50000U) % 50000U};
    const bool d37 {sig < pow10(static_cast<boost::int128::uint128_t>(37))};
    const bool d38 {sig < pow10(static_cast<boost::int128::uint128_t>(38))};
    m = d37 ? UINT64_C(500) : d38 ? UINT64_C(5000) : UINT64_C(50000);
    return d37 ? r50 % 500U : d38 ? r50 % 5000U : r50;
}

// Whether sig of 37 to 39 digits, with an error below w units, can round to another value than the exact one for
// decimal128_t: the boundaries are the multiples of 500, 5000 or 50000.
constexpr auto fx_near_boundary(const boost::int128::uint128_t& sig, const std::uint64_t w = 8U) noexcept -> bool
{
    std::uint64_t m {};
    const auto r {fx_boundary_rest(sig, m)};
    return r < w || r > m - w;
}

// fx_near_boundary with the boundaries of the current mode only, for decimal128_t: the odd multiples of m for the nearest
// modes, else the even ones, and for the nearest modes sig within w above 10^36, 10^37 or 10^38, below which the
// boundaries are closer. Fewer digits round at multiples of m of either parity.
template <typename T>
constexpr auto fx_near_boundary_mode(const boost::int128::uint128_t& sig, const std::uint64_t w = 8U) noexcept -> bool
{
    BOOST_DECIMAL_IF_CONSTEXPR (precision_v<T> < 34)
    {
        return fx_near_boundary(sig, w);
    }
    else
    {
        // sig modulo 2m from sig modulo 100000, with 2^64 = 51616 (mod 100000): for x below 2^18 the quotient by 2m is
        // (x * c) >> 40 with c = ceil(2^40 / 2m), as x / 2^40 is below 1 / 2m
        constexpr std::uint64_t mod[3] {UINT64_C(1000), UINT64_C(10000), UINT64_C(100000)};
        constexpr std::uint64_t inv[3] {UINT64_C(1099511628), UINT64_C(109951163), UINT64_C(10995117)};
        const std::size_t i {sig < pow10(static_cast<boost::int128::uint128_t>(37)) ? 0U : sig < pow10(static_cast<boost::int128::uint128_t>(38)) ? 1U : 2U};
        // Not const, as current_rounding_mode says
        auto mode {current_rounding_mode()};
        const bool nearest {mode == rounding_mode::fe_dec_to_nearest || mode == rounding_mode::fe_dec_to_nearest_from_zero};
        const std::uint64_t x {((sig.high % 100000U) * 51616U + sig.low % 100000U) % 100000U + (nearest ? mod[i] / 2U : 0U)};
        const std::uint64_t r {x - ((x * inv[i]) >> 40U) * mod[i]};
        return r < w || r > mod[i] - w || (nearest && sig < pow10(static_cast<boost::int128::uint128_t>(36 + static_cast<int>(i))) + w);
    }
}

// For decimal32_t and decimal64_t, sig * 10^e with an error below w units, rounded once in out where sig has 19 digits,
// no multiple of 5 * 10^k (a rounding boundary, with k = 18 - precision) is next to it, and the result is not subnormal
template <typename T>
constexpr auto fx_try_round(const std::uint64_t sig, const int e, const bool neg, const std::uint64_t w, T& out) noexcept -> bool
{
    constexpr int k {precision_v<T> < 18 ? 18 - precision_v<T> : 0};
    const auto unit {pow10(static_cast<std::uint64_t>(k))};
    const std::uint64_t r {sig % (5U * unit)};
    if (r < w || r > 5U * unit - w || e + k + 1 < etiny_v<T>)
    {
        return false;
    }
    out = fx_round_kept<T>(sig / unit, e + k, neg);
    return true;
}

// fx_try_round with the boundaries of the current mode only: the odd multiples of 5 * 10^k for the nearest modes, else
// the even ones. The nearest modes also need sig w above 10^18, as the value below it has boundaries 10 times as close.
template <typename T>
constexpr auto fx_try_round_mode(const std::uint64_t sig, const int e, const bool neg, const std::uint64_t w, T& out) noexcept -> bool
{
    constexpr int k {precision_v<T> < 18 ? 18 - precision_v<T> : 0};
    const auto unit {pow10(static_cast<std::uint64_t>(k))};
    // Not const, as current_rounding_mode says
    auto mode {current_rounding_mode()};
    const bool nearest {mode == rounding_mode::fe_dec_to_nearest || mode == rounding_mode::fe_dec_to_nearest_from_zero};
    const std::uint64_t r {(nearest ? sig + 5U * unit : sig) % (10U * unit)};
    if (r < w || r > 10U * unit - w || (nearest && sig < pow10(static_cast<std::uint64_t>(18)) + w) || e + k + 1 < etiny_v<T>)
    {
        return false;
    }
    out = fx_round_kept<T>(sig / unit, e + k, neg);
    return true;
}

// For decimal32_t and decimal64_t, m * s * 10^e10 for an exact m and s with an error below err units of 2^-62, rounded
// once in out where it cannot be next to a rounding boundary: 19 digits from m * s with m * s in [10^17, 10^20)
template <typename T>
constexpr auto fx_try_scale(boost::int128::uint128_t m, const fx<1>& s, int e10, const bool neg, const std::uint64_t err, T& out) noexcept -> bool
{
    using sig_type = boost::int128::uint128_t;

    auto d {fx_scale(m, s)};
    if (d < pow10(static_cast<sig_type>(18)))
    {
        m *= 10U;
        --e10;
        d = fx_scale(m, s);
    }
    auto w {((m * err) >> 62U).low + 2U};
    if (d >= pow10(static_cast<sig_type>(19)))
    {
        d /= 10U;
        ++e10;
        w = w / 10U + 2U;
    }
    return fx_try_round(d.low, e10, neg, w, out);
}

// The same for sig * 10^e * s, where sig has the digits of T: for decimal128_t, sig stays as it is and no try rounds
template <typename T>
constexpr auto fx_try_scale1(const boost::int128::uint128_t& sig, const int e, const fx<1>& s, const bool neg, const std::uint64_t err, T& out) noexcept -> bool
{
    constexpr int up {precision_v<T> < 19 ? 19 - precision_v<T> : 0};
    return fx_try_scale(sig * pow10(static_cast<boost::int128::uint128_t>(up)), s, e - up, neg, err, out);
}

// N + 1 words in two's complement with the scale of fx<N>: the extra word and the two top bits of word N - 1 hold the
// integer part. fx<N + 1> stays below 4, but logs, exp arguments and Stirling sums need an integer part up to 2^65.
template <int N>
struct fx_wide
{
    std::uint64_t w[static_cast<std::size_t>(N + 1)];
};

template <int N>
constexpr auto fx_widen(const fx<N>& a) noexcept -> fx_wide<N>
{
    fx_wide<N> r {};
    for (int i {}; i < N; ++i)
    {
        r.w[i] = a.w[i];
    }
    return r;
}

template <int N>
constexpr auto fx_wide_add(const fx_wide<N>& a, const fx_wide<N>& b) noexcept -> fx_wide<N>
{
    // Word by word with the carry first: a copy of a, or a sum of two words at a time, loads two words at once, which
    // stalls after the stores of the single words (GCC 16.2 at -O2 for x86-64, the decimal128_t log family)
    fx_wide<N> r {};
    std::uint64_t c {};
    for (int i {}; i <= N; ++i)
    {
        const std::uint64_t t {a.w[i] + c};
        r.w[i] = t + b.w[i];
        c = (t < c ? 1U : 0U) + (r.w[i] < t ? 1U : 0U);
    }
    return r;
}

template <int N>
constexpr auto fx_wide_negate(const fx_wide<N>& a) noexcept -> fx_wide<N>
{
    fx_wide<N> r {};
    std::uint64_t carry {1U};
    for (int i {}; i <= N; ++i)
    {
        r.w[i] = ~a.w[i] + carry;
        carry = static_cast<std::uint64_t>(carry == 1U && r.w[i] == 0U);
    }
    return r;
}

// |a|, with neg set to whether a < 0
template <int N>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_wide_abs(const fx_wide<N>& a, bool& neg) noexcept -> fx_wide<N>
{
    neg = (a.w[N] >> 63U) != 0U;
    return neg ? fx_wide_negate(a) : a;
}

// a + b, or a - b for neg
template <int N>
constexpr auto fx_wide_add(const fx_wide<N>& a, const fx_wide<N>& b, const bool neg) noexcept -> fx_wide<N>
{
    const auto t {neg ? fx_wide_negate(b) : fx_wide<N> {}};
    return fx_wide_add(a, neg ? t : b);
}

// a / 2^s as fixed point for 0 < s < 64, for a wide a >= 0 below 2^(s + 2)
template <int N>
constexpr auto fx_wide_shr(const fx_wide<N>& a, const unsigned s) noexcept -> fx<N>
{
    fx<N> r {};
    fx_shr_words(fx_make_span(r.w), fx_make_span<N>(a.w), a.w[N], s);
    return r;
}

// a * 2^s for 0 < s < 64, where the result fits
template <int N>
constexpr auto fx_wide_shl(fx_wide<N> a, const unsigned s) noexcept -> fx_wide<N>
{
    BOOST_DECIMAL_ASSERT(0U < s && s < 64U);
    for (int i {N}; i > 0; --i)
    {
        a.w[i] = (a.w[i] << s) | (a.w[i - 1] >> (64U - s));
    }
    a.w[0] <<= s;
    return a;
}

// a * c, truncated, for a >= 0 and c < 4 in N words
template <int N>
constexpr auto fx_wide_mul(const fx_wide<N>& a, const fx<N>& c) noexcept -> fx_wide<N>
{
    std::uint64_t p[static_cast<std::size_t>(2 * N + 2)] {};
    for (int i {}; i < N; ++i)
    {
        const auto carry {fx_mul_add(fx_make_span<N + 1>(p, i), fx_make_span(a.w), c.w[i])};
        p[i + N + 1] = carry;
    }
    fx_wide<N> r {};
    fx_shr_words(fx_make_span(r.w), fx_make_span<N + 1>(p, N - 1), p[2 * N], 62U);
    return r;
}

// The integer part of a >= 0
template <int N>
constexpr auto fx_wide_whole(const fx_wide<N>& a) noexcept -> std::uint64_t
{
    return (a.w[N] << 2U) | (a.w[N - 1] >> 62U);
}

template <int N>
constexpr auto fx_wide_int(const std::uint64_t n) noexcept -> fx_wide<N>
{
    fx_wide<N> r {};
    r.w[N - 1] = n << 62U;
    r.w[N] = n >> 2U;
    return r;
}

// u * 2^s in [1, 2) for u in [0.1, 1)
template <int N>
constexpr auto fx_normalize(const fx<N>& u, unsigned& s) noexcept -> fx<N>
{
    s = static_cast<unsigned>(countl_zero(u.w[N - 1]) - 1);
    return fx_shl(u, s);
}

// |r| * 10^e10 as digits * 10^exp10, and neg flipped by the sign of r. |r| > 0 has 37 or 38 digits (18 or 19
// for one word) from the integer part and the fraction times 10 while it is below 0.1. The integer part of |r| must fit
// in 64 bits. r = 0 gives 0, as the loop stops after the 20 N steps that the smallest fraction 2^-64N takes.
template <int N>
constexpr auto fx_wide_digits(const fx_wide<N>& v, bool& neg, int& exp10, std::uint64_t& rest, const int e10 = 0) noexcept -> fx_digits_t<N>
{
    constexpr int scale10 {fx_scale10(N)};

    // No copy of v where it is not negative, for the same reason as in fx_wide_add
    const bool flip {(v.w[N] >> 63U) != 0U};
    const auto t {flip ? fx_wide_negate(v) : fx_wide<N> {}};
    const auto& r {flip ? t : v};
    neg = neg != flip;
    const std::uint64_t whole {(r.w[N] << 2U) | (r.w[N - 1] >> 62U)};
    auto f {fx_frac<N>(r.w)};
    BOOST_DECIMAL_ASSERT((r.w[N] >> 62U) == 0U);

    int shift {};
    while (whole == 0U && f.w[N - 1] < UINT64_C(0x0666666666666666) && shift < 20 * N) // 0.1 * 2^62, rounded down
    {
        f = fx_mul_small(f, 10U);
        ++shift;
    }
    const int s10 {scale10 + 1 - (whole == 0U ? 0 : num_digits(whole))};

    exp10 = e10 - s10 - shift;
    if (N == 1)
    {
        // One word: the 19 digits fit in 64 bits, and 62 bits of the fraction are left
        const auto scale {pow10(static_cast<std::uint64_t>(s10))};
        const auto low {static_cast<boost::int128::uint128_t>(scale) * f.w[0]};
        rest = low.low << 2U;
        return static_cast<fx_digits_t<N>>(whole * scale + (low >> 62U).low);
    }
    const auto scale {pow10(static_cast<boost::int128::uint128_t>(s10))};
    return static_cast<fx_digits_t<N>>(static_cast<boost::int128::uint128_t>(whole) * scale + fx_scale(scale, f, rest));
}

// The same without the next 64 bits of the fraction in rest
template <int N>
constexpr auto fx_wide_digits(const fx_wide<N>& v, bool& neg, int& exp10, const int e10 = 0) noexcept -> fx_digits_t<N>
{
    std::uint64_t rest {};
    return fx_wide_digits(v, neg, exp10, rest, e10);
}

// r * 10^e10 for r != 0 rounded once in the current mode, with the sign flipped by neg
template <typename T, int N>
constexpr auto fx_wide_round(const fx_wide<N>& r, bool neg, const int e10 = 0) noexcept -> T
{
    int exp10 {};
    const auto digits {fx_wide_digits(r, neg, exp10, e10)};
    return fx_round<T>(digits, exp10, neg);
}

// pi / 2 in five words
constexpr auto fx_half_pi_wide() noexcept -> fx<5>
{
    return {{fx_table::half_pi_low.w[1], fx_table::half_pi_low.w[2], fx_table::half_pi.w[0], fx_table::half_pi.w[1], fx_table::half_pi.w[2]}};
}

// Whether sig of 37 to 39 digits is within w units of a rounding boundary of decimal128_t, and then that boundary in b
constexpr auto fx_boundary_near(const boost::int128::uint128_t& sig, boost::int128::uint128_t& b, const std::uint64_t w = 2U) noexcept -> bool
{
    std::uint64_t m {};
    const auto r {fx_boundary_rest(sig, m)};
    if (r > w && r < m - w)
    {
        return false;
    }
    b = r <= w ? sig - r : sig + (m - r);
    return true;
}

// For decimal128_t, the window of the next 64 bits of the fraction below the digits of a three-word result, in which a
// wider step decides the rounding: 2^-16 units of the digits, far above the error of three words
constexpr std::uint64_t fx_wide_window {UINT64_C(1) << 48U};

// Whether digits of 37 to 39 digits can be next to a rounding boundary of decimal128_t, with an error below w units of
// rest, the next 64 bits of the fraction below the digits: only where the digits are next to a boundary
constexpr auto fx_near_rounding(const boost::int128::uint128_t& digits, const std::uint64_t rest, const std::uint64_t w) noexcept -> bool
{
    std::uint64_t m {};
    const auto r {fx_boundary_rest(digits, m)};
    // ~w = 2^64 - 1 - w: at a digit rest of m - 1, the fraction is then within w units below the next boundary
    return (r == 0U && rest < w) || (r == m - 1U && rest > ~w);
}

// The same with that boundary in b. The first test of the fraction alone is false for most values.
constexpr auto fx_boundary_near(const boost::int128::uint128_t& digits, const std::uint64_t rest, boost::int128::uint128_t& b, const std::uint64_t window = fx_wide_window) noexcept -> bool
{
    if ((rest >= window && rest <= ~window) || !fx_near_rounding(digits, rest, window))
    {
        return false;
    }
    b = rest < window ? digits : digits + 1U;
    return true;
}

// 10^k * 2^(bits - 126) + 1 rounded up, for 0 <= k <= 41 and bits <= 53, which keeps it below 2^64: the units of
// 10^-k of an error below 2^bits units of 2^-126, plus one
constexpr auto fx_error_units(const int k, const unsigned bits) noexcept -> std::uint64_t
{
    BOOST_DECIMAL_ASSERT(k >= 0 && k <= 41 && bits <= 53U);
    const int a {k < 38 ? k : 38};
    const auto w {static_cast<std::uint64_t>(pow10(static_cast<boost::int128::uint128_t>(a)) >> (126U - bits)) + 1U};
    return w * pow10(static_cast<std::uint64_t>(k - a)) + 1U;
}

// For decimal128_t, r in two words with an error below 2^bits units of 2^-126, the last bit of the 126 fraction bits,
// which is 10^-exp10 * 2^(bits - 126) units of the digits, rounded once in out where it cannot be next to a rounding
// boundary. The window in whole digits takes ten times the floor of a tenth of these units, so it adds 10 for that
// floor, 1 for the truncation of the digits and 1 to spare. 10^(-exp10 - 1) must be below 2^128, thus exp10 >= -39.
template <typename T>
constexpr auto fx_wide_try_round(const fx_wide<2>& r, bool neg, T& out, const unsigned bits = 6U) noexcept -> bool
{
    int exp10 {};
    const auto digits {fx_wide_digits(r, neg, exp10)};
    if (exp10 < -39 || fx_near_boundary(digits, static_cast<std::uint64_t>(pow10(static_cast<boost::int128::uint128_t>(-exp10 - 1)) >> (126U - bits)) * 10U + 12U))
    {
        return false;
    }
    out = fx_round<T>(digits, exp10, neg);
    return true;
}

// For decimal128_t, r in three words with an error below 2^bits units of 2^-190. The 38 digits keep only 4 digits past
// the 34 of the result, so the test also takes the next 64 bits of the fraction: the error is below w units of them,
// and the rounding is open only where the digits with the fraction are within w of a multiple of the boundary distance.
// The window in units of the 64 bits of the fraction is fx_error_units(-exp10, bits), defined for exp10 >= -41.
template <typename T>
constexpr auto fx_wide_try_round(const fx_wide<3>& r, bool neg, T& out, const unsigned bits = 6U) noexcept -> bool
{
    int exp10 {};
    std::uint64_t g {};
    const auto digits {fx_wide_digits(r, neg, exp10, g)};
    if (exp10 < -41 || fx_near_rounding(digits, g, fx_error_units(-exp10, bits)))
    {
        return false;
    }
    out = fx_round<T>(digits, exp10, neg);
    return true;
}

// The same for decimal32_t and decimal64_t in one word and units of 2^-62, for |r| >= 0.1: the digits are 19 with
// exp10 >= -19
template <typename T>
constexpr auto fx_wide_try_round(const fx_wide<1>& r, bool neg, T& out, const unsigned bits = 6U) noexcept -> bool
{
    int exp10 {};
    const auto digits {fx_wide_digits(r, neg, exp10)};
    return fx_try_round(digits, exp10, neg, (pow10(static_cast<std::uint64_t>(-exp10)) >> (62U - bits)) + 2U, out);
}

// The same for r >= 0.1 without a sign from its word: a wide r in memory stalls the loads after its stores
template <typename T>
constexpr auto fx_unsigned_try_round(const fx<1>& r, const bool neg, T& out, const unsigned bits = 6U) noexcept -> bool
{
    const std::uint64_t whole {r.w[0] >> 62U};
    const int s10 {whole == 0U ? 19 : 18};
    const auto scale {pow10(static_cast<std::uint64_t>(s10))};
    const auto low {(static_cast<boost::int128::uint128_t>(scale) * (r.w[0] & ((UINT64_C(1) << 62U) - 1U))) >> 62U};
    return fx_try_round(whole * scale + low.low, -s10, neg, (scale >> (62U - bits)) + 2U, out);
}

// The same in two words
template <typename T>
constexpr auto fx_unsigned_try_round(const fx<2>& r, const bool neg, T& out, const unsigned bits = 6U) noexcept -> bool
{
    return fx_wide_try_round(fx_widen(r), neg, out, bits);
}

// x = sig * 10^e with p digits is at least c * 10^(n - 2), for 10 <= c < 100
constexpr auto decimal_at_least(const boost::int128::uint128_t& sig, const int e, const int p, const unsigned c, const int n) noexcept -> bool
{
    return e + p > n || (e + p == n && sig >= pow10(static_cast<boost::int128::uint128_t>(p - 2)) * c);
}

// |x| < 1/d for x = sig * 10^e
constexpr auto decimal_tiny(const boost::int128::uint128_t& sig, const int e, const unsigned d = 256U) noexcept -> bool
{
    return e < 0 && (e < -38 || sig * d < pow10(static_cast<boost::int128::uint128_t>(-e)));
}

// For decimal128_t, sig * 10^e * s with s in two words, rounded once in out away from a rounding boundary with a
// window of w units of 38 digits, where the result is not subnormal
template <typename T>
constexpr auto fx_try_scale2(const boost::int128::uint128_t& sig, const int e, const fx<2>& s, const bool neg, const std::uint64_t w, T& out) noexcept -> bool
{
    const auto d {fx_scale(sig * 10000U, s)};
    if (e + 1 < etiny_v<T> || fx_near_boundary(d, w))
    {
        return false;
    }
    out = fx_round<T>(static_cast<fx_digits_t<2>>(d), e - 4, neg);
    return true;
}

// x (1 + x^2 R(x^2)) for 0 < |x| < 0.1, as asin and atanh, with c the coefficients of 1 + t R(t): a first try in one
// word, and for decimal128_t in two words for |x| < 1/64, then the result for |x| < 1/256. false for a larger |x|.
template <typename T, std::size_t M>
BOOST_DECIMAL_FORCE_INLINE constexpr auto fx_odd_series_small(const boost::int128::uint128_t& sig, const int e, const bool neg, const fx<3> (&c)[M], T& out) noexcept -> bool
{
    static_assert(M >= 12U, "the series takes 12 coefficients");
    constexpr int p {precision_v<T>};
    constexpr int words {fx_words(p)};
    constexpr int scale10 {fx_scale10(words)};
    using digits_type = fx_digits_t<words>;
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words <= 2))
    {
        // A first try in one word for |x| < 0.1, from 10 terms above 1/256: the series is 2 units of 2^-62 off
        if (!decimal_at_least(sig, e, p, 10U, 0) && (words == 2 || !decimal_tiny(sig, e)))
        {
            const auto u {fx_from_decimal<1>(sig, -e)};
            const auto t {fx_mul(u, u)};
            const auto s {decimal_tiny(sig, e) ? fx_series<false, 4U, 4U, 8U>(t, c) : fx_series<false, 10U, 4U, 8U>(t, c)};
            if (fx_try_scale1(sig, e, s, neg, 3U, out))
            {
                return true;
            }
        }
    }
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words == 3))
    {
        // The same in two words for |x| < 1/64, with 16 units for an error of 2 units of 2^-126 in the series
        if (decimal_tiny(sig, e, 64U))
        {
            const auto u {fx_from_decimal<2>(sig, -e)};
            if (fx_try_scale2(sig, e, fx_series<false, 11U, 6U, 11U>(fx_mul(u, u), c), neg, 16U, out))
            {
                return true;
            }
        }
    }
    if (!decimal_tiny(sig, e))
    {
        return false;
    }
    // For |x| < 1/256, the series is at least 1 and gives digits >= m
    const auto u {fx_from_decimal<words>(sig, -e)};
    const auto m {sig * pow10(static_cast<boost::int128::uint128_t>(scale10 - p))};
    const auto z {fx_mul(u, u)};
    const auto d {fx_scale(m, fx_series<false, words == 1 ? 4U : words == 2 ? 8U : 12U, 4U, 8U>(z, c))};
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words == 3))
    {
        // Next to a rounding boundary, the result is m (1 + x^2 R), and the rest t^2 R 10^-2a takes its own precision
        if (fx_near_boundary(d, 2U))
        {
            int a {};
            const auto t {fx_lead_t<words>(sig, -e, a)};
            const auto g {fx_mul(fx_mul(t, t), fx_horner_range<false>(z, c, 1U, 12U, fx<words> {}))};
            out = fx_round<T>(static_cast<digits_type>(fx_lead_digits(m, g, 2 * a, false)), e - (scale10 - p), neg);
            return true;
        }
    }
    out = fx_round<T>(static_cast<digits_type>(d), e - (scale10 - p), neg);
    return true;
}

// acosh(1 + w) = sqrt(2w) * S(t) rounded once for an exact w = ws * 10^e < 2^-15, with t = w/2 and the series
// S(t) = 1 - t/6 + 3t^2/40 - ... of the coefficients of asinh, or without Alt acos(1 - w), whose series has the same
// coefficients with + signs. The root takes 2w = q * 10^(ek + nk) with q in [0.01, 1): the exponent ek is even, so that
// 10^(ek/2) is exact, and nk, the digit count of 2w rounded up to an even count, puts q in that range.
template <typename T, bool Alt>
constexpr auto fx_near_one_round(const boost::int128::uint128_t& ws, const int e) noexcept -> T
{
    constexpr int words {fx_words(precision_v<T>)};
    constexpr std::size_t terms {words == 1 ? 4U : words == 2 ? 8U : 12U};

    // 2w = two_w * 10^ek, with one more digit in two_w where e is odd
    auto two_w {ws * 2U};
    int ek {e};
    if (ek % 2 != 0)
    {
        two_w *= 10U;
        --ek;
    }
    // The digit count of two_w rounded up to an even count
    const int nk {(num_digits(two_w) + 1) & ~1};
    const auto root {fx_sqrt(fx_from_decimal<words>(two_w, nk))};
    const auto t {fx_shr(fx_from_decimal<words>(ws, -e), 1U)};
    bool neg {false};
    int exp10 {};
    const auto digits {fx_wide_digits(fx_widen(fx_mul(root, fx_series<Alt, terms, 4U, 8U>(t, fx_table::asinh_coeff))), neg, exp10, (ek + nk) / 2)};
    BOOST_DECIMAL_IF_CONSTEXPR (words == 3)
    {
        // Next to a rounding boundary, for 2w = r^2 * 10^ek: r * 10^(ek/2) is an exact lead term, and the rest
        // r * 10^(ek/2) * (w/2) * R(w/2) with R = 1/6 + 3w/80 + ... takes its own precision
        if (fx_near_boundary(digits, 2U))
        {
            const auto r {fx_scale(pow10(static_cast<boost::int128::uint128_t>(nk / 2)), root)};
            const auto r1 {r * r == two_w ? r : r + 1U};
            if (r1 * r1 == two_w)
            {
                const int nr {num_digits(r1)};
                int a {};
                const auto g {fx_shr(fx_mul(fx_lead_t<words>(ws, -e, a), fx_horner_range<Alt>(t, fx_table::asinh_coeff, 1U, terms, fx<words> {})), 1U)};
                const auto m {r1 * pow10(static_cast<boost::int128::uint128_t>(37 - nr))};
                return fx_round<T>(static_cast<fx_digits_t<words>>(fx_lead_digits(m, g, a, Alt)), ek / 2 - (37 - nr), false);
            }
        }
    }
    return fx_round<T>(digits, exp10, false);
}

#ifdef _MSC_VER
#  pragma warning(pop)
#endif

} // namespace detail
} // namespace decimal
} // namespace boost

#endif // BOOST_DECIMAL_DETAIL_CMATH_IMPL_FIXED_POINT_HPP
