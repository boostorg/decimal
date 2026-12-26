// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// from_chars gives result_out_of_range for a finite number outside the range of the type, and does not
// change the value, as std::from_chars

#include <boost/decimal.hpp>
#include <boost/core/lightweight_test.hpp>
#include <cerrno>
#include <cstring>
#include <limits>
#include <string>
#include <system_error>

using namespace boost::decimal;
using namespace boost::decimal::literals;

template <typename T>
void check(const std::string& str, const T expected, const std::errc ec, const chars_format fmt = chars_format::general)
{
    T value {42};
    const auto r {from_chars(str.data(), str.data() + str.size(), value, fmt)};
    BOOST_TEST(r.ec == ec);
    BOOST_TEST_EQ(r.ptr - str.data(), static_cast<std::ptrdiff_t>(str.size()));
    BOOST_TEST_EQ(value, expected);

    BOOST_TEST_EQ(signbit(value), signbit(expected));

    // The text after the number does not change the result
    value = T{42};
    const auto longer {str + "x"};
    const auto r2 {from_chars(longer, value, fmt)};
    BOOST_TEST(r2.ec == ec);
    BOOST_TEST_EQ(r2.ptr - longer.data(), static_cast<std::ptrdiff_t>(str.size()));
    BOOST_TEST_EQ(value, expected);
}

template <typename T>
void check_range(const std::string& str, const chars_format fmt = chars_format::general)
{
    check(str, T{42}, std::errc::result_out_of_range, fmt);
    check("-" + str, T{42}, std::errc::result_out_of_range, fmt);
}

template <typename T>
void test()
{
    constexpr auto inf {std::numeric_limits<T>::infinity()};
    constexpr auto max {(std::numeric_limits<T>::max)()};
    constexpr auto min {(std::numeric_limits<T>::min)()};
    const auto too_large {"1e" + std::to_string(std::numeric_limits<T>::max_exponent10 + 1)};

    check_range<T>(too_large);
    check_range<T>("9." + std::string(40U, '9') + "e" + std::to_string(std::numeric_limits<T>::max_exponent10));
    check_range<T>("1e999999999999");
    check_range<T>(too_large, chars_format::scientific);
    check_range<T>(std::string(7000U, '9'), chars_format::fixed);
    check_range<T>("1e-999999");
    check_range<T>("0.001e-999999999999");
    check_range<T>("0." + std::string(7000U, '0') + "1", chars_format::fixed);
    check_range<T>("fp+99999", chars_format::hex);
    check_range<T>("fp-99999", chars_format::hex);

    // A hex significand has a limit of digits, and leading zeros do not count
    const std::size_t hex_digits {std::numeric_limits<T>::digits10 > 16 ? 32U : 16U};
    T longest {42};
    BOOST_TEST(from_chars("000" + std::string(hex_digits, 'f'), longest, chars_format::hex).ec == std::errc {});
    BOOST_TEST_NE(longest, T{42});
    check_range<T>(std::string(hex_digits + 1U, 'f'), chars_format::hex);

    // A text without a number does not change the value and errno
    T value {42};
    errno = 0;
    BOOST_TEST(from_chars("!", value).ec == std::errc::invalid_argument);
    BOOST_TEST_EQ(value, T{42});
    BOOST_TEST_EQ(errno, 0);

    // The text of an infinity, a zero, and the limits of the type are in the range
    check("inf", inf, std::errc {});
    check("-infinity", -inf, std::errc {});
    check("0e999999", T{0}, std::errc {});
    check("-0.0e-999999", -T{0}, std::errc {});
    for (const auto limit : {max, min})
    {
        char buffer[64];
        const auto r {to_chars(buffer, buffer + sizeof(buffer), limit)};
        check(std::string(buffer, r.ptr), limit, std::errc {});
    }

    // The string constructors give the rounded result
    BOOST_TEST_EQ(T{too_large.c_str()}, inf);
    BOOST_TEST_EQ(T{"1e-999999"}, T{0});
}

#ifndef BOOST_DECIMAL_NO_CONSTEVAL_DETECTION

// The rounded result is in the range or not
void test_rounding()
{
    constexpr auto max {(std::numeric_limits<decimal32_t>::max)()};
    const auto mode {boost::decimal::fegetround()};

    fesetround(rounding_mode::fe_dec_toward_zero);
    check("9.9999999e96", max, std::errc {});
    check("-9.9999999e96", -max, std::errc {});
    check_range<decimal32_t>("1e97");
    check_range<decimal32_t>("9e-102");

    fesetround(rounding_mode::fe_dec_upward);
    check("9.9999999e96", decimal32_t{42}, std::errc::result_out_of_range);
    check("-9.9999999e96", -max, std::errc {});
    check("1e-102", decimal32_t{1, -101}, std::errc {});
    check("-1e-102", decimal32_t{42}, std::errc::result_out_of_range);

    fesetround(mode);
}

#endif

#ifdef BOOST_DECIMAL_HAS_STD_CHARCONV

void test_std_format()
{
    for (const char* str : {"-1e385", "1e-500"})
    {
        decimal64_t value {42};
        const auto r {from_chars(str, str + std::strlen(str), value, std::chars_format::general)};
        BOOST_TEST(r.ec == std::errc::result_out_of_range);
        BOOST_TEST_EQ(value, decimal64_t{42});
    }
}

#endif

int main()
{
    test<decimal32_t>();
    test<decimal64_t>();
    test<decimal128_t>();
    test<decimal_fast32_t>();
    test<decimal_fast64_t>();
    test<decimal_fast128_t>();

    // The fast types have no subnormal values
    check("1e-101", decimal32_t{1, -101}, std::errc {});
    check_range<decimal_fast32_t>("1e-101");

    // The literals give the rounded result too
    BOOST_TEST_EQ("1e999999"_DF, std::numeric_limits<decimal32_t>::infinity());
    BOOST_TEST_EQ("-1e999999"_DD, -std::numeric_limits<decimal64_t>::infinity());
    BOOST_TEST_EQ("1e-999999"_DL, decimal128_t{0});
    // A literal reads only the given length
    BOOST_TEST_EQ(operator""_DD("71", 1U), decimal64_t{7});
    BOOST_TEST_EQ(operator""_dd("71", 1U), decimal64_t{7});
    BOOST_TEST_EQ(operator""_DL("71", 1U), decimal128_t{7});
    BOOST_TEST_EQ(operator""_dl("71", 1U), decimal128_t{7});
    BOOST_TEST_EQ(1e999999_DDF, std::numeric_limits<decimal_fast64_t>::infinity());

    #ifndef BOOST_DECIMAL_FAST_MATH
    check("1e-398", std::numeric_limits<decimal64_t>::denorm_min(), std::errc {});
    #endif

    #ifndef BOOST_DECIMAL_NO_CONSTEVAL_DETECTION
    test_rounding();
    #endif

    #ifdef BOOST_DECIMAL_HAS_STD_CHARCONV
    test_std_format();
    #endif

    return boost::report_errors();
}
