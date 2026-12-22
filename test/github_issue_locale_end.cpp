// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// strtod removes the digit separators of the locale between the digits of the integer part, and gives
// the end in the input

#include <boost/decimal.hpp>
#include <boost/core/lightweight_test.hpp>
#include <locale>
#include <string>

using namespace boost::decimal;

// A locale with groups of three digits, which does not need an installed locale
class punctuation : public std::numpunct<char>
{
public:
    punctuation(const char point, const char separator) : point_ {point}, separator_ {separator} {}

private:
    auto do_decimal_point() const -> char override { return point_; }
    auto do_thousands_sep() const -> char override { return separator_; }
    auto do_grouping() const -> std::string override { return "\3"; }

    char point_;
    char separator_;
};

template <typename T>
void check(const char* str, const T value, const int used)
{
    char* end {};
    BOOST_TEST_EQ(strtod<T>(str, &end), value);
    BOOST_TEST_EQ(end - str, used);

    const std::string s {str};
    const std::wstring ws (s.begin(), s.end());
    wchar_t* wend {};
    BOOST_TEST_EQ(wcstod<T>(ws.c_str(), &wend), value);
    BOOST_TEST_EQ(wend - ws.c_str(), used);
}

template <typename T>
void check_none(const char* str)
{
    char* end {};
    const auto value {strtod<T>(str, &end)};
    #ifndef BOOST_DECIMAL_FAST_MATH
    BOOST_TEST(isnan(value));
    #else
    static_cast<void>(value);
    #endif
    BOOST_TEST_EQ(end, str);
}

template <typename T>
void test_en()
{
    check("1,234,567xyz", T{1234567}, 9);
    check("12,345.5,6", T{123455, -1}, 8);
    check("12,34.5,6", T{12345, -1}, 7);
    check("-1,000e3 rest", T{-1, 6}, 8);
    check("1,234", T{1234}, 5);
    check("1,234,", T{1234}, 5);
    check("  1,234x", T{1234}, 7);
    check("1e3,5", T{1000}, 3);
    check("1,,2", T{1}, 1);
    check("1,2,3", T{123}, 5);
    check("1234,567", T{1234567}, 8);
    check("1,234,56", T{123456}, 8);
    check_none<T>(",5");
}

template <typename T>
void test_de()
{
    check("1.234,5x", T{12345, -1}, 7);
    check("1.234.567,25.5", T{123456725, -2}, 12);
    check("1.23,5", T{1235, -1}, 6);
    check("1.,5", T{1}, 1);
}

template <typename T>
void test()
{
    std::locale::global(std::locale(std::locale::classic(), new punctuation('.', ',')));
    test_en<T>();

    std::locale::global(std::locale(std::locale::classic(), new punctuation(',', '.')));
    test_de<T>();

    std::locale::global(std::locale::classic());
}

int main()
{
    test<decimal32_t>();
    test<decimal64_t>();
    test<decimal128_t>();
    test<decimal_fast32_t>();
    test<decimal_fast64_t>();
    test<decimal_fast128_t>();

    return boost::report_errors();
}
