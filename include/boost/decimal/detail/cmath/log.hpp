// Copyright 2023 - 2024 Matt Borland
// Copyright 2023 - 2024 Christopher Kormanyos
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_CMATH_LOG_HPP
#define BOOST_DECIMAL_DETAIL_CMATH_LOG_HPP

#include <boost/decimal/fwd.hpp> // NOLINT(llvm-include-order)
#include <boost/decimal/detail/concepts.hpp>
#include <boost/decimal/detail/check_non_finite.hpp>
#include <boost/decimal/detail/config.hpp>
#include <boost/decimal/detail/type_traits.hpp>
#include <boost/decimal/detail/cmath/impl/fixed_point_log.hpp>
#include <boost/decimal/detail/cmath/impl/raw_coefficient.hpp>
#include <boost/decimal/detail/cmath/frexp10.hpp>

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <cmath>
#include <cstdint>
#include <limits>
#include <type_traits>
#endif

namespace boost {
namespace decimal {

namespace detail {

namespace log_detail {

// True where a first try in one word fewer serves x = sig * 10^e of p digits: x outside [0.9, 1.11), and outside
// [0.79, 1.3) for log10 in one word
BOOST_DECIMAL_FORCE_INLINE constexpr auto log_first_try_far(const boost::int128::uint128_t& sig, const int e, const int p, const log_base base) noexcept -> bool
{
    const bool near_one {(e == -p && sig >= pow10(static_cast<boost::int128::uint128_t>(p - 1)) * 9U)
                         || (e == 1 - p && sig < pow10(static_cast<boost::int128::uint128_t>(p - 3)) * 111U)};
    return fx_words(p) == 3 || base != log_base::ten ? !near_one : decimal_at_least(sig, e, p, 13U, 1) || !decimal_at_least(sig, e, p, 79U, 0);
}

// Whether x = sig * 10^e with sig < 2^127 is a power of 2, 2^k. A power of 2 is 2^c * 5^-e * 10^e, thus
// sig is 2^c times 5^-e, and k = c + e. 5^48 is the largest power of 5 with at most 34 digits, 5^27 is the largest in
// one word, and 10^38 is the largest power of 10 in two words. Forced inline, as the first test rejects most x.
BOOST_DECIMAL_FORCE_INLINE constexpr auto log_is_pow2(const boost::int128::uint128_t& sig, const int e, int& k) noexcept -> bool
{
    constexpr unsigned max_pow5 {48U};
    constexpr unsigned word_pow5 {27U};
    constexpr unsigned max_pow10 {38U};
    // The first test gives 0 <= ne <= 48 for ne = -e, which each shift by ne below needs
    if (static_cast<unsigned>(-e) > max_pow5)
    {
        return false;
    }
    const auto ne {static_cast<unsigned>(-e)};
    const int zeros {boost::int128::countr_zero(sig)};
    // A test of one word first, where zeros < 64 is a shift of one word and ne <= 38 gives 10^ne from the table: the
    // low words of sig * 2^ne and 10^ne * 2^zeros differ for most x that are not a power of 2
    if (zeros < 64 && ne <= max_pow10 && (sig.low << ne) != (pow10(static_cast<boost::int128::uint128_t>(ne)).low << static_cast<unsigned>(zeros)))
    {
        return false;
    }
    // 5^ne is 10^ne / 2^ne, in two factors where 10^ne is above 10^27
    const auto pow5 {ne > word_pow5 ? (pow10(static_cast<boost::int128::uint128_t>(word_pow5)) >> word_pow5) * (pow10(static_cast<boost::int128::uint128_t>(ne - word_pow5)) >> (ne - word_pow5))
                                    : pow10(static_cast<boost::int128::uint128_t>(ne)) >> ne};
    k = zeros + e;
    return (sig >> static_cast<unsigned>(zeros)) == pow5;
}

// log of a finite x > 0, rounded once in the current mode
template <typename T>
constexpr auto log_fixed(const T x, const log_base base) noexcept -> T
{
    constexpr int p {std::numeric_limits<T>::digits10};
    constexpr int words {fx_words(p)};

    int e {};
    auto sig {static_cast<boost::int128::uint128_t>(frexp10(x, &e))};

    // Only raw bits store a coefficient of p + 1 digits, which is below 1.3 * 10^p and which frexp10 rounds to a sig
    // below 2 * 10^(p - 1). Such an x keeps its coefficient: it is not a power of 10, it is a power of 2 only for the
    // decimal128_t coefficient 2^113, the near 1 path takes it with e = -p, and the first try in one word fewer skips it.
    const bool raw {sig < 2U * pow10(static_cast<boost::int128::uint128_t>(p - 1)) && BOOST_DECIMAL_UNLIKELY(raw_inexact(x))};
    if (raw)
    {
        raw_coefficient(x, sig, e);
    }

    // log10 of a power of 10 and log2 of a power of 2 are exact
    if (base == log_base::ten && sig == pow10(static_cast<boost::int128::uint128_t>(p - 1)))
    {
        return T {e + p - 1};
    }
    int k {};
    if (base == log_base::two && log_is_pow2(sig, e, k))
    {
        return T {k};
    }

    // Near 1, x - 1 is exact with the exponent e of x
    if (e == -p || e == 1 - p)
    {
        const auto one {pow10(static_cast<boost::int128::uint128_t>(-e))};
        const bool below {sig < one};
        const auto d {below ? one - sig : sig - one};
        if (d == 0U)
        {
            return T {0};
        }
        if (decimal_tiny(d, e))
        {
            return log_near_round<T, words>(d, e, below, base);
        }
    }
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words > 1))
    {
        // A first try in one word fewer
        constexpr int first {words == 3 ? 2 : 1};
        const bool first_try_applies {log_first_try_far(sig, e, p, base)};

        // The error of the first try, in units of its last bit, and c units that center it below 2^bits:
        //   two words, each base: below 2^6, c = 0, bits = 6
        //   one word, ln:    (-9.1, 2.1), c = 4, bits = 3
        //   one word, log10: (-5.8, 0], c = 3, bits = 2
        //   one word, log2:  (-13, 1.1), c = 6, bits = 3
        const std::uint64_t c {words == 3 ? 0U : base == log_base::e ? 4U : base == log_base::ten ? 3U : 6U};
        const unsigned bits {words == 3 ? 6U : base == log_base::ten ? 2U : 3U};
        T r {};
        if (first_try_applies && !raw && fx_wide_try_round(log_center(log_wide_of<first>(sig, e, base), c), false, r, bits))
        {
            return r;
        }

        // A second try in three words for decimal128_t, with an error below 2^6 units of the last bit. Where the value
        // can still be next to a rounding boundary, it takes five words.
        BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words == 3))
        {
            if (fx_wide_try_round(log_wide_of<words>(sig, e, base), false, r))
            {
                return r;
            }
        }
    }
    return fx_wide_round<T, log_last_words(words)>(log_wide_of<log_last_words(words)>(sig, e, base), false);
}

} // namespace log_detail

template <typename T>
constexpr auto log_impl(const T x, const log_detail::log_base base = log_detail::log_base::e) noexcept
    BOOST_DECIMAL_REQUIRES(detail::is_decimal_floating_point_v, T)
{
    T result { };

    const auto fpc = fpclassify(x);

    if (fpc == FP_ZERO)
    {
        // With BOOST_DECIMAL_FAST_MATH, log10(0) is 0 as before, and log(0) and log2(0) are -infinity
        #ifndef BOOST_DECIMAL_FAST_MATH
        result = -std::numeric_limits<T>::infinity();
        #else
        result = base == log_detail::log_base::ten ? T{0} : -std::numeric_limits<T>::infinity();
        #endif
    }
    else if (fpc == FP_NAN)
    {
        result = detail::check_non_finite(x);
    }
    else if (signbit(x))
    {
        #ifndef BOOST_DECIMAL_FAST_MATH
        result = std::numeric_limits<T>::quiet_NaN();
        #else
        result = T{0};
        #endif
    }
    #ifndef BOOST_DECIMAL_FAST_MATH
    else if (fpc == FP_INFINITE)
    {
        result = std::numeric_limits<T>::infinity();
    }
    #endif
    else
    {
        result = log_detail::log_fixed(x, base);
    }

    return result;
}

} //namespace detail

BOOST_DECIMAL_EXPORT template <typename T>
constexpr auto log(const T x) noexcept
    BOOST_DECIMAL_REQUIRES(detail::is_decimal_floating_point_v, T)
{
    using evaluation_type = detail::evaluation_type_t<T>;

    return static_cast<T>(detail::log_impl(static_cast<evaluation_type>(x)));
}

} // namespace decimal
} // namespace boost

#endif // BOOST_DECIMAL_DETAIL_CMATH_LOG_HPP
