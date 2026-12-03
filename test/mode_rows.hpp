// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_TEST_MODE_ROWS_HPP
#define BOOST_DECIMAL_TEST_MODE_ROWS_HPP

#include <boost/decimal.hpp>
#include <boost/core/lightweight_test.hpp>
#include <cstddef>
#include <initializer_list>
#include <iostream>

// An argument and its results in the modes downward, to nearest, to nearest from zero, toward zero and upward. The
// rows of the log-family tests come from Python's decimal module at a precision of 1300 digits, plus 3 times the
// exponent for |x| < 1, which keeps the x^3 term of 1 + x + ... for a tiny x:
//   log x = x.ln(), log10 x = x.log10(), log2 x = x.ln() / Decimal(2).ln(), log1p x = (1 + x).ln(),
//   asinh x = (abs(x) + (x * x + 1).sqrt()).ln().copy_sign(x), acosh x = (x + (x * x - 1).sqrt()).ln(),
//   atanh x = ((1 + x) / (1 - x)).ln() / 2,
// each rounded with Context(prec=p, rounding=mode, Emin=emin, Emax=emax).plus(v) for the p, emin and emax of the
// type, and the modes ROUND_FLOOR, ROUND_HALF_EVEN, ROUND_HALF_UP, ROUND_DOWN and ROUND_CEILING. To check a row,
// compute it again with a higher precision, such as 2600 digits: the rounded results must not change.
template <typename T>
struct mode_row
{
    T x;
    T r[5];
};

// f(x) of each row in each rounding mode, or in the default mode only where fesetround has no effect. f is a
// function or a callable, such as the public boost::decimal::log<T>. An expected zero also needs its sign. The mode
// of the caller comes back at the end.
template <typename T, typename F>
void test_rows(F f, std::initializer_list<mode_row<T>> rows)
{
    using boost::decimal::rounding_mode;
    constexpr rounding_mode modes[] {rounding_mode::fe_dec_downward, rounding_mode::fe_dec_to_nearest, rounding_mode::fe_dec_to_nearest_from_zero,
                                     rounding_mode::fe_dec_toward_zero, rounding_mode::fe_dec_upward};
    constexpr const char* names[] {"downward", "to nearest", "to nearest from zero", "toward zero", "upward"};
    const auto entry {boost::decimal::fegetround()};
    for (std::size_t i {}; i < 5U; ++i)
    {
        #ifdef BOOST_DECIMAL_NO_CONSTEVAL_DETECTION
        if (modes[i] != rounding_mode::fe_dec_to_nearest)
        {
            continue;
        }
        #endif
        boost::decimal::fesetround(modes[i]);
        for (const auto& row : rows)
        {
            const T r {f(row.x)};
            const bool ok {r == row.r[i] && (row.r[i] != 0 || signbit(r) == signbit(row.r[i]))};
            if (!BOOST_TEST(ok))
            {
                std::cerr << "argument " << row.x << ", rounding " << names[i] << ": " << r << ", expected " << row.r[i] << '\n';
            }
        }
    }
    boost::decimal::fesetround(entry);
}

#endif // BOOST_DECIMAL_TEST_MODE_ROWS_HPP
