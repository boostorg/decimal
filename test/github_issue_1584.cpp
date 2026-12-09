// Copyright 2026 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// See: https://github.com/boostorg/decimal/issues/1584
//
// <windows.h> defines far and near as empty macros, small as char, and min and max as
// function-like macros unless NOMINMAX is defined. None may expand in the library.

// Boost.Config comes before <windows.h>: after it, MinGW's WINAPI_FAMILY trips -Wundef in config
#include <boost/core/lightweight_test.hpp>

#if defined(_WIN32)
#  include <windows.h>
#endif

#include <boost/decimal.hpp>
#include <cstring>
#include <limits>
#include <sstream>

using namespace boost::decimal;
using namespace boost::decimal::literals;

// Each value is in the range of the first try in one word fewer of its function
void test_first_try()
{
    BOOST_TEST_EQ(asinh(8.297351029947686E+25_DD), 60.37371081625513_DD);
    BOOST_TEST_EQ(asinh("35012619006179450789.73395133063323"_DL), "45.69538739399585858131132029859318"_DL);
    BOOST_TEST_EQ(acosh(6_DD), 2.477888730288475_DD);
    BOOST_TEST_EQ(acosh(2.1_DL), "1.372859144242579840478282154314263"_DL);
    BOOST_TEST_EQ(atanh(0.2808509509025428_DD), 0.2886056523155067_DD);
    BOOST_TEST_EQ(atanh(0.115_DL), "0.1155110194431448083124047995404583"_DL);
    BOOST_TEST_EQ(log(58251680935.29598_DD), 24.78803878623416_DD);
    BOOST_TEST_EQ(log("265531748376700400110518886806.6776"_DL), "67.75153192394541924871458915977605"_DL);
    BOOST_TEST_EQ(log1p(0.127_DD), 0.1195592350576392_DD);
    BOOST_TEST_EQ(log1p("9.968297783211191441894248952783969"_DL), "2.395009092074822732042210713334771"_DL);
}

// Values where exp(-|x|) still changes the digits of sinh and cosh
void test_sinh_cosh()
{
    BOOST_TEST_EQ(sinh(-0.0123_DF), -0.01230031_DF);
    BOOST_TEST_EQ(cosh(0.0123_DF), 1.000076_DF);
    BOOST_TEST_EQ(sinh(0.9_DD), 1.026516725708175_DD);
    BOOST_TEST_EQ(cosh(0.05_DD), 1.001250260438369_DD);
    BOOST_TEST_EQ(sinh(10_DL), "11013.23287470339337723652455484636"_DL);
    BOOST_TEST_EQ(cosh("0.0625"_DL), "1.001953760865667607841550709632597"_DL);
}

// Each call reaches a min or max of numeric_limits in the library
void test_min_max()
{
    BOOST_TEST_EQ(std::numeric_limits<decimal_fast32_t>::denorm_min(), (std::numeric_limits<decimal_fast32_t>::min)());
    BOOST_TEST_EQ(std::numeric_limits<decimal_fast64_t>::denorm_min(), (std::numeric_limits<decimal_fast64_t>::min)());
    BOOST_TEST_EQ(std::numeric_limits<decimal_fast128_t>::denorm_min(), (std::numeric_limits<decimal_fast128_t>::min)());

    BOOST_TEST_EQ(static_cast<int>(1e20_DD), (std::numeric_limits<int>::max)());
    BOOST_TEST_EQ(static_cast<int>(decimal_fast128_t {1, 20}), (std::numeric_limits<int>::max)());
    BOOST_TEST_EQ(lround(std::numeric_limits<decimal64_t>::infinity()), (std::numeric_limits<long>::min)());

    const char* nan_str {"nan(123)"};
    decimal64_t val {};
    const auto r {from_chars(nan_str, nan_str + std::strlen(nan_str), val)};
    BOOST_TEST(r);
    BOOST_TEST(isnan(val));

    std::ostringstream os;
    os << 1.5_DD;
    BOOST_TEST_EQ(os.str(), "1.5");
}

int main()
{
    test_first_try();
    test_sinh_cosh();
    test_min_max();

    return boost::report_errors();
}
