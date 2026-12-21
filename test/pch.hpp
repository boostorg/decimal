// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

// Precompiled by b2 once per build variant and force-included into each test (see Jamfile)

// The MSVC standard library reads this when the pch parses <limits>, not when the Boost.Math
// tests define it later, so it must come first here (the define in those tests is the same)
#define _SILENCE_CXX23_DENORM_DEPRECATION_WARNING

#include <boost/decimal.hpp>

// GCC instantiates templates after it writes the pch, so each test would do it again.
// A constant expression makes GCC instantiate what it evaluates while it builds the pch.
#if defined(__GNUC__) && !defined(__clang__)

namespace boost {
namespace decimal {
namespace pch_detail {

template <typename T, typename Integer>
constexpr bool use_integer(const T a, const Integer i)
{
    const bool compared {static_cast<T>(i) == i && !(a < i) && !(i > a) && a != i};
    const T result {(a + i) * i - (i + a) / i + (i * a) - (i - a) + i / a};
    return compared && result != a && static_cast<Integer>(T{i}) == i;
}

template <typename T>
constexpr bool use_arithmetic()
{
    const T a {75, -1};
    const T b {2};
    const T r {a + b - a * b / (a - b)};
    T c {a};
    ++c;
    --c;
    c += b;
    c -= b;
    c *= b;
    c /= b;
    const T d {fma(a, b, r) + (a % b) + floor(r) + ceil(r) + trunc(r) + scalbn(a, 2) + fabs(-a) + sqrt(a)};
    const bool compared {a > b && a >= b && a != b && !(a < b) && !(a <= b) && !(a == b)};
    const bool classified {isfinite(a) && !isnan(a) && !isinf(a) && !signbit(a)};
    return compared && classified && d != c &&
           use_integer(a, 3) && use_integer(a, 3L) && use_integer(a, 3LL) &&
           use_integer(a, 3U) && use_integer(a, 3UL) && use_integer(a, 3ULL);
}

template <typename T>
constexpr bool use_cmath()
{
    const T a {75, -1};
    return exp(a) + log(a) + sin(a) + cos(a) + tan(a) + atan(a) + pow(a, a) + hypot(a, a) + cbrt(a) +
           sinh(a) + cosh(a) + tanh(a) > a;
}

template <typename T>
constexpr bool use_all()
{
    return use_arithmetic<T>() && use_cmath<T>();
}

static_assert(use_all<decimal32_t>(), "");
static_assert(use_all<decimal64_t>(), "");
static_assert(use_all<decimal128_t>(), "");
static_assert(use_all<decimal_fast32_t>(), "");
static_assert(use_all<decimal_fast64_t>(), "");
static_assert(use_all<decimal_fast128_t>(), "");

} // namespace pch_detail
} // namespace decimal
} // namespace boost

#endif
