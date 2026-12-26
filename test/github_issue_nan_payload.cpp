// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// from_chars, strtod and nan read nan(n-char-sequence) as C does

#include <boost/decimal.hpp>
#include <boost/core/lightweight_test.hpp>
#include <cstring>
#include <vector>

using namespace boost::decimal;

template <typename T>
void check_value(const T value, const unsigned payload, const bool signaling, const bool negative)
{
    #ifndef BOOST_DECIMAL_FAST_MATH
    BOOST_TEST(isnan(value));
    BOOST_TEST_EQ(issignaling(value), signaling);
    BOOST_TEST_EQ(signbit(value), negative);
    BOOST_TEST(read_payload(value) == payload);
    #else
    static_cast<void>(value);
    static_cast<void>(payload);
    static_cast<void>(signaling);
    static_cast<void>(negative);
    #endif
}

template <typename T>
void check(const char* str, const int used, const unsigned payload, const bool signaling, const bool negative = false)
{
    // Without a null character after the text
    const std::vector<char> exact(str, str + std::strlen(str));
    T value {};
    const auto r {from_chars(exact.data(), exact.data() + exact.size(), value)};
    BOOST_TEST(r.ec == std::errc());
    BOOST_TEST_EQ(r.ptr - exact.data(), used);
    check_value(value, payload, signaling, negative);

    char* end {};
    check_value(strtod<T>(str, &end), payload, signaling, negative);
    BOOST_TEST_EQ(end - str, used);
}

template <typename T>
void test()
{
    check<T>("nan(5)", 6, 5U, false);
    check<T>("nan(snan7)", 10, 7U, true);
    check<T>("nan(ind7)", 9, 7U, false, true);
    check<T>("-snan", 5, 0U, true, true);
    check<T>("nan5x", 4, 5U, false);
    check<T>("snan5x", 5, 5U, true);

    // Letters, digits and underscores, up to the closing parenthesis
    check<T>("nan()", 5, 0U, false);
    check<T>("nan(_)", 6, 0U, false);
    check<T>("nan(a_b)", 8, 0U, false);
    check<T>("nan(12abc)", 10, 0U, false);
    check<T>("nan(0x10)", 9, 0U, false);
    check<T>("nan(snanx)", 10, 0U, false);
    check<T>("nan(index)", 10, 0U, false);
    check<T>("nan(1234567890123456789012345678901234567890)", 45, 0U, false);

    // Leading zeros do not count as digits of the payload
    check<T>("nan(00000000000000000000000000000000000000001)", 46, 1U, false);
    check<T>("nan00000000000000000000000000000000000000001", 44, 1U, false);

    // Without the closing parenthesis only "nan" is read
    check<T>("nan(5", 3, 0U, false);
    check<T>("nan(5 )", 3, 0U, false);
    check<T>("nan(snan", 3, 0U, false);
    check<T>("nan(ind", 3, 0U, false);

    #ifndef BOOST_DECIMAL_FAST_MATH
    BOOST_TEST(read_payload(nan<T>("12")) == 12U);
    BOOST_TEST(read_payload(nan<T>("12abc")) == 0U);
    BOOST_TEST(read_payload(nan<T>("00000000000000000000000000000000000000001")) == 1U);
    BOOST_TEST(read_payload(snan<T>("5 ")) == 0U);
    BOOST_TEST(issignaling(snan<T>("5 ")));
    #endif
}

// The largest payload has all bits of the field
template <typename T>
void test_largest()
{
    check<T>("nan(8388606)", 12, 8388606U, false);
    check<T>("nan(8388607)", 12, 8388607U, false);
    check<T>("nan(8388608)", 12, 0U, false);

    #ifndef BOOST_DECIMAL_FAST_MATH
    BOOST_TEST(read_payload(nan<T>("8388607")) == 8388607U);
    BOOST_TEST(read_payload(nan<T>("8388608")) == 0U);
    #endif
}

int main()
{
    test_largest<decimal32_t>();
    test_largest<decimal_fast32_t>();

    test<decimal32_t>();
    test<decimal64_t>();
    test<decimal128_t>();
    test<decimal_fast32_t>();
    test<decimal_fast64_t>();
    test<decimal_fast128_t>();

    return boost::report_errors();
}
