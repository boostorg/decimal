// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// strtod and wcstod set errno to ERANGE when a nonzero number is zero in the type

#include <boost/decimal.hpp>
#include <boost/core/lightweight_test.hpp>
#include <cerrno>
#include <limits>
#include <string>

using namespace boost::decimal;

template <typename T>
void check(const std::string& str, const T value, const int error)
{
    char* end {};
    errno = 0;
    BOOST_TEST_EQ(strtod<T>(str.c_str(), &end), value);
    BOOST_TEST_EQ(errno, error);
    BOOST_TEST_EQ(end - str.c_str(), static_cast<std::ptrdiff_t>(str.size()));

    const std::wstring wide (str.begin(), str.end());
    errno = 0;
    BOOST_TEST_EQ(wcstod<T>(wide.c_str(), nullptr), value);
    BOOST_TEST_EQ(errno, error);
}

template <typename T>
void test()
{
    for (const char* str : {"1e-999999", "-1e-999999", " +0.001e-99999", "-.05e-99999"})
    {
        check(str, T{0}, ERANGE);
    }

    // A zero has no underflow, and neither has a small result that is not zero
    for (const char* str : {"0", "-0.0", "0e-999999", "+.0e5"})
    {
        check(str, T{0}, 0);
    }
    for (const char* str : {"0-5", "0..5", "-0-3", "0.0x1"})
    {
        errno = 0;
        BOOST_TEST_EQ(strtod<T>(str, nullptr), T{0});
        BOOST_TEST_EQ(errno, 0);
    }
    check("1e" + std::to_string(std::numeric_limits<T>::min_exponent10), T(1, std::numeric_limits<T>::min_exponent10), 0);
}

int main()
{
    test<decimal32_t>();
    test<decimal64_t>();
    test<decimal128_t>();
    test<decimal_fast32_t>();
    test<decimal_fast64_t>();
    test<decimal_fast128_t>();

    #ifndef BOOST_DECIMAL_FAST_MATH
    check("1e-398", std::numeric_limits<decimal64_t>::denorm_min(), 0);
    #endif

    return boost::report_errors();
}
