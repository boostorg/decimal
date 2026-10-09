// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_CMATH_IMPL_TAN_IMPL_HPP
#define BOOST_DECIMAL_DETAIL_CMATH_IMPL_TAN_IMPL_HPP

#include <boost/decimal/fwd.hpp>
#include <boost/decimal/detail/config.hpp>
#include <boost/decimal/detail/int128.hpp>
#include <boost/decimal/detail/u256.hpp>
#include <boost/decimal/detail/cmath/impl/fixed_point.hpp>
#include <boost/decimal/detail/cmath/impl/trig_reduce.hpp>
#include <boost/decimal/detail/cmath/impl/sin_impl.hpp>
#include <boost/decimal/detail/cmath/impl/cos_impl.hpp>

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <cstddef>
#include <cstdint>
#endif

namespace boost {
namespace decimal {
namespace detail {
namespace trig {

// The digits of tan(r) for an even quadrant, else of -cot(r), from s = sin(r) / r and c = cos(r).
template <int N>
constexpr auto tan_digits(const trig_arg<N>& r, const fx<N>& s, const fx<N>& c) noexcept -> boost::int128::uint128_t
{
    if ((r.n & 1U) == 0U)
    {
        // tan(r) = r * (sin(r) / r) / cos(r), and the factor is above 1 for any r != 0.
        if (fx_is(N == 1))
        {
            // One word: floor(sig * s / c) in one division, below 1.28 * sig < 2^64. Without the tail, all
            // decimal32_t results stay the same.
            const auto num {static_cast<boost::int128::uint128_t>(s.w[0]) * r.sig.low};
            std::uint64_t rem {};
            const auto q {boost::int128::detail::udiv_2by1(num.high, num.low, c.w[0], rem)};
            return q > r.sig.low ? q : r.sig.low;
        }
        auto m {fx_div(s, c)};
        if (!fx_less(fx_one<N>(), m))
        {
            m = fx_one<N>();
            m.w[0] += 1U;
        }
        return fx_scale(r.sig, r.tail, m);
    }

    // -cot(r) = -(cos(r) / (sin(r) / r)) / r. One word: c * 10^37 / (s * (sig + tail / 2^64)), with sig of 19 digits,
    // has 18 or 19 digits. Both shift left by sh = countl_zero(den.high), 0 <= sh <= 6, to set the top bit of den.
    if (fx_is(N == 1))
    {
        constexpr auto ten37 {pow10(static_cast<boost::int128::uint128_t>(37))};
        const auto lo {static_cast<boost::int128::uint128_t>(c.w[0]) * ten37.low};
        const auto hi {static_cast<boost::int128::uint128_t>(c.w[0]) * ten37.high + lo.high};
        const boost::int128::uint128_t s0 {s.w[0]};
        const auto den {s0 * r.sig.low + ((s0 * r.tail) >> 64U)};
        const auto sh {static_cast<unsigned>(countl_zero(den.high))};
        std::uint64_t rem {};
        return boost::int128::detail::udiv_2by1((hi.high << sh) | ((hi.low >> 1U) >> (63U - sh)), (hi.low << sh) | ((lo.low >> 1U) >> (63U - sh)), (den << sh).high, rem);
    }

    // cos(r) / (sin(r) / r) is below 1 for any r != 0.
    const auto m {fx_clamp_below_one(fx_mul(c, fx_recip(s)))};

    // floor(m * 10^75 / 2^(64N - 2)), then divide by sig: for m >= 0.7, the quotient has 37 or 38 digits.
    std::uint64_t p[static_cast<std::size_t>(N + 4)] {};
    for (int i {}; i < N; ++i)
    {
        std::uint64_t carry {};
        for (int j {}; j < 4; ++j)
        {
            const auto t {static_cast<boost::int128::uint128_t>(m.w[i]) * fx_table::pow10_75[j] + p[i + j] + carry};
            p[i + j] = t.low;
            carry = t.high;
        }
        p[i + 4] = carry;
    }
    std::uint64_t num[4] {};
    for (int i {}; i < 4; ++i)
    {
        num[i] = (p[N - 1 + i] >> 62U) | (p[N + i] << 2U);
    }
    const auto dm {impl::div_mod(u256 {num[3], num[2], num[1], num[0]}, r.sig)};
    auto q {boost::int128::uint128_t {dm.quotient.bytes[1], dm.quotient.bytes[0]}};

    // num / (sig + tail / 2^64) = q - (q * tail / 2^64 - rem) / sig, to far below one unit, and
    // q * tail / 2^64 is below 10 * sig: subtract 1 for each sig in it, rounded up. Only three words need it.
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(N == 3))
    {
        const boost::int128::uint128_t rem {dm.remainder.bytes[1], dm.remainder.bytes[0]};
        std::uint64_t carry {};
        boost::int128::detail::umul(q.low, r.tail, carry);
        auto excess {static_cast<boost::int128::uint128_t>(q.high) * r.tail + carry};
        while (excess > rem)
        {
            --q;
            excess -= excess - rem > r.sig ? r.sig : excess - rem;
        }
    }
    return q;
}

// floor(tan(r) * 10^k) for an exact r = sig * 10^-k: tan(r) = r (1 + z R) with R = (q - p) / cos(r), for sin(r) =
// r (1 - z p) and cos(r) = 1 - z q from the Taylor series, and the rest t^2 R 10^-2a takes its own precision
template <int N>
constexpr auto tan_lead_digits(const trig_arg<N>& r, const fx<N>& z) noexcept -> boost::int128::uint128_t
{
    const auto d {fx_sub(fx_div_small(trig_taylor(z, true, 1U), 2U), fx_div_small(trig_taylor(z, false, 1U), 6U))};
    int a {};
    const auto t {fx_lead_t<N>(r.sig, r.k, a)};
    return fx_lead_digits(r.sig, fx_mul(fx_mul(t, t), fx_div(d, trig_taylor(z, true))), 2 * a, false);
}

// tan_digits from the Taylor series in one word, out of line as they are rare
template <int N>
BOOST_DECIMAL_NO_INLINE constexpr auto tan_taylor_digits(const trig_arg<N>& r, const fx<N>& z) noexcept -> boost::int128::uint128_t
{
    return tan_digits(r, trig_taylor(z, false), trig_taylor(z, true));
}

// For decimal128_t, the digits of tan(|r|), or with cot of cot(|r|), next to the rounding boundary B = b * 10^q, from r
// and the series in five words as in sin_cos_wide_digits: tan(r) >= B is sin(r) >= B cos(r), and cot(r) >= B is cos(r)
// >= (b * 10^-39) (sin(r) * 10^(q + 39)), with the second factor below 100
template <typename T>
BOOST_DECIMAL_NO_INLINE constexpr auto tan_wide_digits(const T x, const bool cot, const boost::int128::uint128_t& b, const int q, const boost::int128::uint128_t& v) noexcept -> boost::int128::uint128_t
{
    bool ok {};
    const auto r {trig_wide_r(x, ok)};
    if (!ok)
    {
        return v;
    }
    const auto z {fx_mul(r, r)};
    const auto s {fx_mul(r, trig_taylor_wide(z, false))};
    const auto c {trig_taylor_wide(z, true)};
    if (!cot)
    {
        return fx_less(s, fx_mul(log_detail::log_from_decimal<5>(b, -q), c)) ? b - 1U : b;
    }
    // sin(r) * 10^(q + 39) in steps of at most 10^19: the value stays below 4 before the last step
    auto t {fx_widen(s)};
    for (int j {q + 39}; j > 0;)
    {
        const int step {j > 19 ? 17 : j};
        const fx<5> low {{t.w[0], t.w[1], t.w[2], t.w[3], t.w[4]}};
        t = fx_wide<5> {};
        const auto carry {fx_mul_add(fx_make_span<5>(t.w), fx_make_span(low.w), pow10(static_cast<std::uint64_t>(step)))};
        t.w[5] = carry;
        j -= step;
    }
    return (fx_wide_add(fx_widen(c), fx_wide_mul(t, log_detail::log_from_decimal<5>(b, 39)), true).w[5] >> 63U) == 0U ? b : b - 1U;
}

// tan(r) for an even quadrant, else -cot(r), for r != 0. Near a rounding boundary the Taylor series
// decide, as in sin_cos_of.
template <typename T>
constexpr auto tan_of(const trig_arg<trig_traits<T>::words>& r, const T x) noexcept -> T
{
    // Only three words take x, which GCC 9 reports for fewer words as set but not used
    static_cast<void>(x);
    const auto rf {fixed_r(r)};
    const auto z {fx_mul(rf, rf)};
    auto v {tan_digits(r, sinc_fx(z), cos_fx(z))};
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(trig_traits<T>::words > 1))
    {
        if (trig_near_boundary<trig_traits<T>::words>(v))
        {
            if ((r.n & 1U) == 0U && !r.fixed && r.tail == 0U)
            {
                v = tan_lead_digits(r, z);
            }
            else if (z.w[trig_traits<T>::words - 1] != 0U)
            {
                const auto rt {fixed_r_with_tail(r)};
                const auto zt {fx_mul(rt, rt)};
                v = tan_digits(r, trig_taylor(zt, false), trig_taylor(zt, true));
            }
            BOOST_DECIMAL_IF_CONSTEXPR (fx_is(trig_traits<T>::words == 3))
            {
                // Still next to a rounding boundary, r and the series in five words decide for z from 2^-62 on, as in
                // sin_cos_of
                const bool cot {(r.n & 1U) != 0U};
                boost::int128::uint128_t b {};
                if (z.w[trig_traits<T>::words - 1] != 0U && fx_boundary_near(v, b))
                {
                    v = tan_wide_digits(x, cot, b, cot ? r.k - (2 * sig_digits(trig_traits<T>::words) - 1) : -r.k, v);
                }
            }
        }
    }
    constexpr int digits {sig_digits(trig_traits<T>::words)};
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(trig_traits<T>::words == 1))
    {
        // In one word sin and cos are good to a relative 5 * 10^-15: in a window of 2^-38 v from a rounding boundary
        // the Taylor series decides
        if (trig_near_boundary_word(static_cast<std::uint64_t>(v), 38U))
        {
            v = tan_taylor_digits(r, z);
        }
    }
    return (r.n & 1U) == 0U ? trig_round<T>(v, -r.k, r.neg) : trig_round<T>(v, r.k - (2 * digits - 1), !r.neg);
}

// tan_of in two words for decimal128_t, with the polynomials of the type: the error of v is in (-41.7 v 2^-126 - 1.3,
// 24.4 v 2^-126 + 0.3) for tan(r) and in (-34.9 v 2^-126 - 1.4, 26 v 2^-126 + 10.3) for -cot(r), without the tail of r.
template <typename T, int N>
constexpr auto tan_try(const trig_arg<N>& r, T& out) noexcept -> bool
{
    const auto rf {fixed_r(r)};
    const auto z {fx_mul(rf, rf)};
    const auto v {tan_digits(r, sinc_fx(z, sin_poly_top(z)), cos_fx(z, cos_poly_top(z)))};
    constexpr int digits {sig_digits(N)};
    const auto d {static_cast<fx_digits_t<N>>(v)};
    if ((r.n & 1U) == 0U)
    {
        return trig_try_round(d, -r.k, r.neg, static_cast<std::uint64_t>(v >> 120U) + 2U, out);
    }
    return trig_try_round(d, r.k - (2 * digits - 1), !r.neg, static_cast<std::uint64_t>(v >> 120U) + 11U, out);
}

// tan_try in one word for decimal64_t, with sin(r) / r and cos(r) times 2^64 from sin_rest_top and cos_rest_top. The
// error of the digits is in (-6.3, 1.7) units for tan(r), thus 2 more and w = 5, and in (-2.3, 3.2) for -cot(r).
template <typename T>
constexpr auto tan_try(const trig_arg<1>& r, T& out) noexcept -> bool
{
    const auto rf {fixed_r(r)};
    const auto z {fx_mul(rf, rf)};
    const fx<1> s {{~(sin_rest_top(z).w[0] >> 2U)}};
    const fx<1> c {{~(cos_rest_top(z).w[0] >> 1U)}};
    const auto d {static_cast<std::uint64_t>(tan_digits(r, s, c))};
    if ((r.n & 1U) == 0U)
    {
        return trig_try_round(d + 2U, -r.k, r.neg, 5U, out);
    }
    return trig_try_round(d, r.k - (2 * sig_digits(1) - 1), !r.neg, 4U, out);
}

} // namespace trig
} // namespace detail
} // namespace decimal
} // namespace boost

#endif // BOOST_DECIMAL_DETAIL_CMATH_IMPL_TAN_IMPL_HPP
