// Copyright 2023 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_FREXP10_HPP
#define BOOST_DECIMAL_DETAIL_FREXP10_HPP

#include <boost/decimal/fwd.hpp>
#include <boost/decimal/detail/type_traits.hpp>
#include <boost/decimal/detail/normalize.hpp>
#include "../int128.hpp"
#include <boost/decimal/detail/concepts.hpp>
#include <boost/decimal/detail/config.hpp>

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <limits>
#include <type_traits>
#endif

namespace boost {
namespace decimal {

namespace detail {

// Hopefully the compiler makes this NOOP for the fast case
template <BOOST_DECIMAL_DECIMAL_FLOATING_TYPE TargetType, BOOST_DECIMAL_INTEGRAL T1, BOOST_DECIMAL_INTEGRAL T2>
BOOST_DECIMAL_FORCE_INLINE BOOST_DECIMAL_CUDA_CONSTEXPR auto frexp10_normalize(T1&, T2&) noexcept -> std::enable_if_t<is_fast_type_v<TargetType>, void> {}

template <BOOST_DECIMAL_DECIMAL_FLOATING_TYPE TargetType, BOOST_DECIMAL_INTEGRAL T1, BOOST_DECIMAL_INTEGRAL T2>
BOOST_DECIMAL_FORCE_INLINE BOOST_DECIMAL_CUDA_CONSTEXPR auto frexp10_normalize(T1& sig, T2& exp) noexcept -> std::enable_if_t<!is_fast_type_v<TargetType>, void>
{
    // A non-canonical significand above 10^p - 1, which only raw bits give, narrows as before
    if (BOOST_DECIMAL_UNLIKELY(sig > static_cast<T1>(detail::impl::max_significand_v<TargetType>())))
    {
        detail::normalize<TargetType>(sig, exp);
        return;
    }
    detail::expand_significand<TargetType>(sig, exp);
}

} // namespace detail

// Returns the significand of num and sets *expptr to its base-10 exponent, the same for each member of a cohort. For a
// finite num != 0 in the canonical encoding, the significand is unsigned with num = +-significand * 10^*expptr, in the
// range
//   [1e06, 1e07 - 1] for decimal32_t and decimal_fast32_t
//   [1e15, 1e16 - 1] for decimal64_t and decimal_fast64_t
//   [1e33, 1e34 - 1] for decimal128_t and decimal_fast128_t
// Raw bits can store a coefficient above 10^p - 1, which frexp10 rounds to p digits in the current mode. For a zero num,
// returns 0 and *expptr = 0. Where BOOST_DECIMAL_FAST_MATH is not defined, for infinity and NaN
// returns the maximum of the significand type and *expptr = 0.
BOOST_DECIMAL_EXPORT template <BOOST_DECIMAL_DECIMAL_FLOATING_TYPE T>
BOOST_DECIMAL_FORCE_INLINE BOOST_DECIMAL_CUDA_CONSTEXPR auto frexp10(const T num, int* expptr) noexcept -> typename T::significand_type
{
    #ifndef BOOST_DECIMAL_FAST_MATH
    if (isinf(num) || isnan(num))
    {
        *expptr = 0;
        return (std::numeric_limits<typename T::significand_type>::max)();
    }
    #endif

    auto num_exp {num.biased_exponent()};
    auto num_sig {num.full_significand()};

    // Normalize the handling of zeros
    if (num_sig == 0U)
    {
        *expptr = 0;
        return 0U;
    }

    detail::frexp10_normalize<T>(num_sig, num_exp);

    *expptr = static_cast<int>(num_exp);

    return num_sig;
}

} //namespace decimal
} //namespace boost

#endif //BOOST_DECIMAL_DETAIL_FREXP10_HPP
