// Copyright 2023 Matt Borland
// Copyright 2023 - 2026 Christopher Kormanyos
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_CMATH_ACOSH_HPP
#define BOOST_DECIMAL_DETAIL_CMATH_ACOSH_HPP

#include <boost/decimal/fwd.hpp> // NOLINT(llvm-include-order)
#include <boost/decimal/detail/type_traits.hpp>
#include <boost/decimal/detail/cmath/impl/asinh_impl.hpp>
#include <boost/decimal/detail/cmath/impl/raw_coefficient.hpp>
#include <boost/decimal/detail/cmath/frexp10.hpp>
#include <boost/decimal/detail/concepts.hpp>
#include <boost/decimal/detail/check_non_finite.hpp>
#include <boost/decimal/detail/config.hpp>


#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <cmath>
#include <limits>
#include <type_traits>
#endif

namespace boost {
namespace decimal {

namespace detail {

namespace log_detail {

// acosh of a finite x != 0, rounded once in the current mode
template <typename T>
constexpr auto acosh_fixed(const T x) noexcept -> T
{
    constexpr int p {std::numeric_limits<T>::digits10};
    constexpr int words {fx_words(p)};

    int e {};
    auto sig {static_cast<boost::int128::uint128_t>(frexp10(x, &e))};

    // Only raw bits store a coefficient of p + 1 digits, which is below 1.3 * 10^p and which frexp10 rounds to a sig
    // below 2 * 10^(p - 1). Such an x keeps its coefficient, with digits = p + 1: the near 1 path takes it with e = -p,
    // the tries skip it, and the last words compute the rest.
    const bool raw {sig < 2U * pow10(static_cast<boost::int128::uint128_t>(p - 1)) && BOOST_DECIMAL_UNLIKELY(raw_inexact(x))};
    if (raw)
    {
        raw_coefficient(x, sig, e);
    }
    const int digits {p + static_cast<int>(raw)};

    // x < 1 is negative or has e + digits <= 0, and acosh(x) is -NaN, also with BOOST_DECIMAL_FAST_MATH
    if (signbit(x) || e + digits <= 0)
    {
        return -std::numeric_limits<T>::quiet_NaN();
    }

    // For x = 1 + w with w < 2^-15, w is exact
    if (e == 1 - digits)
    {
        const auto one {raw ? pow10(static_cast<boost::int128::uint128_t>(p)) : pow10(static_cast<boost::int128::uint128_t>(p - 1))};
        const auto w {sig - one};

        // acosh(1) = 0
        if (w == 0U)
        {
            return T {0};
        }
        if (w * 32768U < one)
        {
            return fx_near_one_round<T, true>(w, e);
        }
    }

    // acosh(x) = ln(x + sqrt(x^2 - 1)), from log_root_sum
    const int n10 {e + digits};
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words > 1))
    {
        // A first try in one word fewer: two words for x >= 2, and one word for x >= 1.1
        constexpr int first {words == 3 ? 2 : 1};
        const bool first_try_applies {decimal_at_least(sig, e, p, words == 3 ? 20U : 11U, 1)};

        // Two words have an error below 2^8 units of the last bit. One word has an error in (-21, 8.9) units of
        // 2^-62, which is below 2^5 units.
        const unsigned bits {words == 3 ? 8U : 5U};
        T r {};
        if (first_try_applies && !raw && fx_wide_try_round(log_root_sum<first, true>(sig, p, n10), false, r, bits))
        {
            return r;
        }

        // A second try in three words for decimal128_t: next to 1 the root of x^2 - 1 loses 7 bits, so its error is
        // below 2^11 units of the last bit. Where the value can still be next to a rounding boundary, it takes five.
        BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words == 3))
        {
            if (!raw && fx_wide_try_round(log_root_sum<words, true>(sig, p, n10), false, r, 11U))
            {
                return r;
            }
        }
    }
    BOOST_DECIMAL_IF_CONSTEXPR (fx_is(words == 1))
    {
        // The same first try as in asinh, for x >= 1.1
        T r {};
        if (decimal_at_least(sig, e, p, 11U, 1) && fx_wide_try_round(log_root_sum<1, true, 1>(sig, p, n10), false, r, 29U))
        {
            return r;
        }
    }
    // The last value, which acosh_fixed rounds with no check, takes the words of log_fixed
    constexpr int last {log_last_words(words)};
    return fx_wide_round<T, last>(log_root_sum<last, true>(sig, digits, n10), false);
}

} // namespace log_detail

template <typename T>
constexpr auto acosh_impl(const T x) noexcept
    BOOST_DECIMAL_REQUIRES(detail::is_decimal_floating_point_v, T)
{
    const auto fpc = fpclassify(x);

    T result { };

    #ifndef BOOST_DECIMAL_FAST_MATH
    if (fpc != FP_NORMAL)
    {
        if ((fpc == FP_INFINITE) && (!signbit(x)))
        {
            result = x;
        }
        else if (fpc != FP_NAN)
        {
            // Zero, a subnormal and -inf are below 1
            result = -std::numeric_limits<T>::quiet_NaN();
        }
        else
        {
            result = detail::check_non_finite(x);
        }
    }
    #else
    if (fpc == FP_ZERO)
    {
        result = T{0, 0};
    }
    #endif
    else
    {
        result = log_detail::acosh_fixed(x);
    }

    return result;
}

} // namespace detail

BOOST_DECIMAL_EXPORT template <typename T>
constexpr auto acosh(const T x) noexcept
    BOOST_DECIMAL_REQUIRES(detail::is_decimal_floating_point_v, T)
{
    using evaluation_type = detail::evaluation_type_t<T>;

    return static_cast<T>(detail::acosh_impl(static_cast<evaluation_type>(x)));
}

} // namespace decimal
} // namespace boost

#endif // BOOST_DECIMAL_DETAIL_CMATH_ACOSH_HPP
