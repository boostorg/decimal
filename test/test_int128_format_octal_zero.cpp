// Copyright 2026 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// The alternate form adds no octal prefix to a zero, as std::format and fmt::format do for the
// builtin integers: {:#o} of 0 is "0", not "00". The other prefixes are still written for zero.

#ifdef __GNUC__
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Wfloat-equal"
#endif

#define FMT_HEADER_ONLY
#include <boost/decimal/detail/int128.hpp>
#include <boost/decimal/detail/int128/format.hpp>
#include <boost/decimal/detail/int128/fmt_format.hpp>
#include <boost/core/lightweight_test.hpp>

#ifdef BOOST_DECIMAL_DETAIL_INT128_HAS_FORMAT

template <typename T>
void test_std_zero_alternate()
{
    BOOST_TEST_CSTR_EQ(std::format("{:#o}", T{0}).c_str(), "0");
    BOOST_TEST_CSTR_EQ(std::format("{:#x}", T{0}).c_str(), "0x0");
    BOOST_TEST_CSTR_EQ(std::format("{:#X}", T{0}).c_str(), "0X0");
    BOOST_TEST_CSTR_EQ(std::format("{:#b}", T{0}).c_str(), "0b0");
    BOOST_TEST_CSTR_EQ(std::format("{:#o}", T{8}).c_str(), "010");
    BOOST_TEST_CSTR_EQ(std::format("{:#5o}", T{0}).c_str(), "    0");
    BOOST_TEST_CSTR_EQ(std::format("{:#05o}", T{0}).c_str(), "00000");
}

void test_std_negative()
{
    BOOST_TEST_CSTR_EQ(std::format("{:#o}", boost::int128::int128{-8}).c_str(), "-010");
    BOOST_TEST_CSTR_EQ(std::format("{:#o}", boost::int128::int128{0}).c_str(), "0");
}

#endif

#ifdef BOOST_DECIMAL_DETAIL_INT128_HAS_FMT_FORMAT

template <typename T>
void test_fmt_zero_alternate()
{
    BOOST_TEST_CSTR_EQ(fmt::format("{:#o}", T{0}).c_str(), "0");
    BOOST_TEST_CSTR_EQ(fmt::format("{:#x}", T{0}).c_str(), "0x0");
    BOOST_TEST_CSTR_EQ(fmt::format("{:#X}", T{0}).c_str(), "0X0");
    BOOST_TEST_CSTR_EQ(fmt::format("{:#b}", T{0}).c_str(), "0b0");
    BOOST_TEST_CSTR_EQ(fmt::format("{:#o}", T{8}).c_str(), "010");
    BOOST_TEST_CSTR_EQ(fmt::format("{:#5o}", T{0}).c_str(), "    0");
    BOOST_TEST_CSTR_EQ(fmt::format("{:#05o}", T{0}).c_str(), "00000");
}

void test_fmt_negative()
{
    BOOST_TEST_CSTR_EQ(fmt::format("{:#o}", boost::int128::int128{-8}).c_str(), "-010");
    BOOST_TEST_CSTR_EQ(fmt::format("{:#o}", boost::int128::int128{0}).c_str(), "0");
}

#endif

int main()
{
    #ifdef BOOST_DECIMAL_DETAIL_INT128_HAS_FORMAT
    test_std_zero_alternate<boost::int128::uint128>();
    test_std_zero_alternate<boost::int128::int128>();
    test_std_negative();
    #endif

    #ifdef BOOST_DECIMAL_DETAIL_INT128_HAS_FMT_FORMAT
    test_fmt_zero_alternate<boost::int128::uint128>();
    test_fmt_zero_alternate<boost::int128::int128>();
    test_fmt_negative();
    #endif

    return boost::report_errors();
}
