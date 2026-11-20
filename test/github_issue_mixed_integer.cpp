// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// See: https://github.com/boostorg/decimal/issues/1572
//      https://github.com/boostorg/decimal/issues/1573
//      https://github.com/boostorg/decimal/issues/1574
//      https://github.com/boostorg/decimal/issues/1576

#include <boost/decimal.hpp>
#include <boost/core/lightweight_test.hpp>
#include <cstdint>
#include <limits>

using namespace boost::decimal;

// An integer operand gives the same result as the operand converted to T first
template <typename T, typename Integer>
void test_operand(const T x, const Integer n)
{
    const T dn {n};

    BOOST_TEST_EQ(x + n, x + dn);
    BOOST_TEST_EQ(n + x, dn + x);
    BOOST_TEST_EQ(x - n, x - dn);
    BOOST_TEST_EQ(n - x, dn - x);
    BOOST_TEST_EQ(x * n, x * dn);
    BOOST_TEST_EQ(n * x, dn * x);
    BOOST_TEST_EQ(x / n, x / dn);
    BOOST_TEST_EQ(n / x, dn / x);
}

// big is 10^(p + 1), so each operand has more digits than T and the conversion rounds it
template <typename T, typename Integer>
void test_wide(const Integer big)
{
    const T x {3, -1};

    test_operand(x, big + 5);
    test_operand(x, -(big + 5));
    test_operand(x, big * 9 + 15);
    test_operand(x, -(big / 10 + 5));

    // The limit of a short operand: p digits, and 10^p
    test_operand(x, big / 10 - 1);
    test_operand(x, -(big / 10 - 1));
    test_operand(x, big / 10);
}

// A short operand converts exactly, and a zero operand takes the other path
template <typename T, typename Integer>
void test_short()
{
    const T x {3, -1};

    test_operand(x, Integer{7});
    test_operand(x, Integer{-7});
    test_operand(x, Integer{0});
}

// The minimum of a signed type has no negation in the type, and a narrow type promotes to int
template <typename T>
void test_limits()
{
    const T x {3, -1};

    test_operand(x, (std::numeric_limits<signed char>::min)());
    test_operand(x, (std::numeric_limits<signed char>::max)());
    test_operand(x, (std::numeric_limits<short>::min)());
    test_operand(x, (std::numeric_limits<short>::max)());
    test_operand(x, (std::numeric_limits<int>::min)());
    test_operand(x, (std::numeric_limits<int>::max)());
    test_operand(x, (std::numeric_limits<long long>::min)());
    test_operand(x, (std::numeric_limits<long long>::max)());
    test_operand(x, (std::numeric_limits<unsigned long long>::max)());
    test_operand(x, (std::numeric_limits<boost::int128::int128_t>::min)());
    test_operand(x, (std::numeric_limits<boost::int128::int128_t>::max)());
    test_operand(x, (std::numeric_limits<boost::int128::uint128_t>::max)());

    #ifdef BOOST_DECIMAL_HAS_INT128
    // The library gives wrong results for a built-in 128-bit integer if std::numeric_limits does
    // not specialize it, as in libstdc++ before GCC 10 in strict ISO mode
    if (std::numeric_limits<boost::decimal::detail::builtin_int128_t>::is_specialized)
    {
        test_operand(x, -BOOST_DECIMAL_INT128_MAX - 1);
        test_operand(x, BOOST_DECIMAL_INT128_MAX);
        test_operand(x, BOOST_DECIMAL_UINT128_MAX);
    }
    #endif
}

// A zero result has the sign that the converted operand gives
template <typename T>
void test_zero_signs()
{
    for (const T x : {T{0}, -T{0}, T{5}, T{-5}})
    {
        for (const int n : {0, 5, -5})
        {
            const T dn {n};

            BOOST_TEST_EQ(signbit(x + n), signbit(x + dn));
            BOOST_TEST_EQ(signbit(n + x), signbit(dn + x));
            BOOST_TEST_EQ(signbit(x - n), signbit(x - dn));
            BOOST_TEST_EQ(signbit(n - x), signbit(dn - x));
            BOOST_TEST_EQ(signbit(x * n), signbit(x * dn));
            BOOST_TEST_EQ(signbit(n * x), signbit(dn * x));
        }
    }
}

template <typename T, typename Integer>
void test_all_modes(const Integer big)
{
    test_wide<T>(big);
    test_short<T, Integer>();
    test_short<T, int>();
    test_limits<T>();
    test_zero_signs<T>();

    #ifndef BOOST_DECIMAL_NO_CONSTEVAL_DETECTION
    // fesetround has an effect only with the detection of constant evaluation
    for (const auto mode : {rounding_mode::fe_dec_downward, rounding_mode::fe_dec_upward,
                            rounding_mode::fe_dec_toward_zero, rounding_mode::fe_dec_to_nearest_from_zero})
    {
        fesetround(mode);
        test_wide<T>(big);
        test_short<T, Integer>();
        test_short<T, int>();
        test_limits<T>();
        test_zero_signs<T>();
    }
    fesetround(rounding_mode::fe_dec_to_nearest);
    #endif
}

// Zero times infinity is invalid (IEEE 754 7.2), as when the zero is a decimal
template <typename T>
void test_infinity_times_zero()
{
    #ifndef BOOST_DECIMAL_FAST_MATH
    const T inf {std::numeric_limits<T>::infinity()};

    BOOST_TEST(isnan(inf * 0));
    BOOST_TEST(isnan(0 * inf));
    BOOST_TEST(isnan(-inf * 0));
    BOOST_TEST(isnan(0U * -inf));
    BOOST_TEST(!issignaling(inf * 0));
    BOOST_TEST(!issignaling(0 * -inf));
    #endif
}

// An integer zero factor gives the exponent that a decimal zero factor gives
template <typename T, typename IEEE>
void test_zero_product_fast()
{
    BOOST_TEST_EQ(quantexp(static_cast<IEEE>(T{3, -5} * 0)), quantexp(static_cast<IEEE>(T{3, -5} * T{0})));
    BOOST_TEST_EQ(quantexp(static_cast<IEEE>(0U * T{-3})), quantexp(static_cast<IEEE>(T{0} * T{-3})));
}

// An integer zero dividend gives the exponent that a decimal zero dividend gives
template <typename T, typename Integer>
void test_zero_dividend()
{
    BOOST_TEST_EQ(quantexp(Integer{0} / T{2}), 0);
    BOOST_TEST_EQ(quantexp(Integer{0} / T{25, -1}), quantexp(T{0} / T{25, -1}));
}

// A fast type shows the exponent of a zero after a conversion to the IEEE type
template <typename T, typename IEEE>
void test_zero_dividend_fast()
{
    BOOST_TEST_EQ(quantexp(static_cast<IEEE>(0 / T{3, -5})), quantexp(static_cast<IEEE>(T{0} / T{3, -5})));
    BOOST_TEST_EQ(quantexp(static_cast<IEEE>(0U / T{-3})), quantexp(static_cast<IEEE>(T{0} / T{-3})));
}

// The product has the preferred exponent, the sum of the two exponents, and a sum
// or a difference the smaller of the two exponents (IEEE 754 5.4.1)
template <typename T>
void test_preferred_exponent()
{
    BOOST_TEST_EQ(quantexp(T{3} * 5), 0);
    BOOST_TEST_EQ(quantexp(5 * T{3}), 0);
    BOOST_TEST_EQ(quantexp(T{15, -1} * 4), -1);
    BOOST_TEST_EQ(quantexp(T{15, -1} * -4LL), -1);

    BOOST_TEST_EQ(quantexp(T{15, -1} + 1), -1);
    BOOST_TEST_EQ(quantexp(1 + T{15, -1}), -1);
    BOOST_TEST_EQ(quantexp(T{15, -1} - 1), -1);
    BOOST_TEST_EQ(quantexp(1 - T{15, -1}), -1);
    BOOST_TEST_EQ(quantexp(T{3} + 5U), 0);
    BOOST_TEST_EQ(quantexp(T{3} - -5LL), 0);

    // An inexact sum has all digits, also when the other operand is far below
    constexpr int digits {std::numeric_limits<T>::digits10};
    BOOST_TEST_EQ(quantexp(T{1, -90} + 2000), 4 - digits);
    BOOST_TEST_EQ(quantexp(2000 + T{1, -90}), 4 - digits);
    BOOST_TEST_EQ(quantexp(2000 - T{1, -90}), 4 - digits);
    BOOST_TEST_EQ(quantexp(T{1, -90} - 2000), 4 - digits);
    BOOST_TEST_EQ(quantexp(T{1, 90} + 5), 91 - digits);
    BOOST_TEST_EQ(quantexp(5 + T{1, 90}), 91 - digits);
    BOOST_TEST_EQ(quantexp(5 - T{1, 90}), 91 - digits);
    BOOST_TEST_EQ(quantexp(T{1, 90} - 5), 91 - digits);
    BOOST_TEST_EQ(quantexp(T{1, -90} + T{2000}), 4 - digits);
    BOOST_TEST_EQ(quantexp(T{5} - T{1, 90}), 91 - digits);
}

int main()
{
    test_infinity_times_zero<decimal32_t>();
    test_infinity_times_zero<decimal64_t>();
    test_infinity_times_zero<decimal128_t>();
    test_infinity_times_zero<decimal_fast32_t>();
    test_infinity_times_zero<decimal_fast64_t>();
    test_infinity_times_zero<decimal_fast128_t>();
    test_zero_product_fast<decimal_fast32_t, decimal32_t>();
    test_zero_product_fast<decimal_fast64_t, decimal64_t>();
    test_zero_product_fast<decimal_fast128_t, decimal128_t>();

    test_zero_dividend<decimal128_t, int>();
    test_zero_dividend<decimal128_t, boost::int128::int128_t>();
    test_zero_dividend_fast<decimal_fast32_t, decimal32_t>();
    test_zero_dividend_fast<decimal_fast64_t, decimal64_t>();
    test_zero_dividend_fast<decimal_fast128_t, decimal128_t>();

    test_preferred_exponent<decimal32_t>();
    test_preferred_exponent<decimal64_t>();
    test_preferred_exponent<decimal128_t>();

    test_all_modes<decimal32_t>(INT32_C(100000000));
    test_all_modes<decimal_fast32_t>(INT32_C(100000000));
    test_all_modes<decimal64_t>(INT64_C(100000000000000000));
    test_all_modes<decimal_fast64_t>(INT64_C(100000000000000000));

    const auto big128 {boost::int128::int128_t{INT64_C(10000000000000000)} * INT64_C(1000000000000000000) * 10};
    test_all_modes<decimal128_t>(big128);
    test_all_modes<decimal_fast128_t>(big128);

    return boost::report_errors();
}
