// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// See: https://github.com/boostorg/decimal/issues/1557

#include <boost/decimal.hpp>
#include <boost/core/lightweight_test.hpp>
#include "quiet_nan.hpp"
#include <limits>

using namespace boost::decimal;
using namespace boost::decimal::literals;

// The expected values are exp(x) rounded once, from Python's decimal module
void test_nearest()
{
    BOOST_TEST_EQ(exp(-886.6121476392893_DD), 8.896858673609e-386_DD);
    BOOST_TEST_EQ(exp(69.11742129600862_DD), 1.040673923013077e30_DD);
    BOOST_TEST_EQ(exp(-69.11742129600862_DD), 9.609157853256158e-31_DD);
    BOOST_TEST_EQ(exp(2.384187630914485_DD), 10.85024468032785_DD);
    BOOST_TEST_EQ(exp(-914.2_DD), 9e-398_DD);
    BOOST_TEST_EQ(exp(1_DD), 2.718281828459045_DD);
    BOOST_TEST_EQ(exp(1e-30_DD), 1_DD);
    BOOST_TEST_EQ(exp(-1e-390_DD), 1_DD);
    BOOST_TEST_EQ(exp(-225.8488_DF), 8.22e-99_DF);
    BOOST_TEST_EQ(exp(5.884449_DF), 359.4047_DF);
    BOOST_TEST_EQ(exp(-1_DF), 0.3678794_DF);
    BOOST_TEST_EQ(exp("912.4682777163705"_DL), "1.905188379808810662536163793455628e396"_DL);
    BOOST_TEST_EQ(exp("0.6931471805599453094172321214581766"_DL), 2_DL);
    BOOST_TEST_EQ(exp(-14000_DL), "7.537951771629720907593006284141136e-6081"_DL);
    BOOST_TEST_EQ(exp(14100.5_DL), "5.879522772387939140565400738265113e6123"_DL);
    // Below 2E-3 units above a representable value, where two words leave the result to three, and where one word
    // leaves it to two
    BOOST_TEST_EQ(exp(0.0094_DL), "1.009444318756591279459315657025093"_DL);
    BOOST_TEST_EQ(exp(0.495_DD), 1.640498239057044_DD);
    BOOST_TEST_EQ(exp(-886.6121476392893_DDF), 8.896858673609e-386_DDF);
    BOOST_TEST_EQ(exp(69.11742129600862_DDF), 1.040673923013077e30_DDF);
    BOOST_TEST_EQ(exp(5.884449_DFF), 359.4047_DFF);
    BOOST_TEST_EQ(exp(14100.5_DLF), "5.879522772387939140565400738265113e6123"_DLF);
    // Arguments found to put the result next to a rounding boundary, closer than three words tell apart: the
    // logarithm of the boundary in five words gives the side
    BOOST_TEST_EQ(exp("1.213007565989904369219792565092558"_DL), "3.363585661048494290218744796467478"_DL);
    BOOST_TEST_EQ(exp("1.213007565989904406220372674222436"_DL), "3.363585661048494414673365502012870"_DL);
    BOOST_TEST_EQ(exp("1.213007565989904298525913803061621"_DL), "3.363585661048494052433827868599547"_DL);
    // The fraction below the 38 digits is next to 0, and the digits are next to a rounding boundary but not on it
    BOOST_TEST_EQ(exp("1.213007565989904300000018344882773"_DL), "3.363585661048494057392104768355634"_DL);
    // The decimal32_t and decimal64_t arguments whose normal result is the closest to a midpoint, of all arguments,
    // and of the decimal64_t arguments below 0 and above 1
    BOOST_TEST_EQ(exp(0.002408597_DF), 1.002412_DF);
    BOOST_TEST_EQ(exp(0.09407822313572878_DD), 1.098645682066339_DD);
    BOOST_TEST_EQ(exp(-4.863435000118265e-11_DD), 0.9999999999513656_DD);
    BOOST_TEST_EQ(exp(3.359104074009002_DD), 28.76340944572688_DD);
    BOOST_TEST_EQ(exp(0.002408597_DFF), 1.002412_DFF);
    BOOST_TEST_EQ(exp(0.09407822313572878_DDF), 1.098645682066339_DDF);

    #ifndef BOOST_DECIMAL_FAST_MATH
    BOOST_TEST_EQ(exp(1000_DD), std::numeric_limits<decimal64_t>::infinity());
    BOOST_TEST_EQ(exp(-1000_DD), 0_DD);
    #endif
    BOOST_TEST_EQ(exp(-1e-17_DL), "0.9999999999999999900000000000000000"_DL);
}

void test_directed()
{
    #ifndef BOOST_DECIMAL_NO_CONSTEVAL_DETECTION
    // fesetround has an effect only with the detection of constant evaluation
    fesetround(rounding_mode::fe_dec_downward);
    // Arguments made to put the result next to a rounding boundary, closer than the last stage told apart
    BOOST_TEST_EQ(exp(7999999999999968e-30_DD), 1000000000000007e-15_DD);
    BOOST_TEST_EQ(exp(-6000000000000180e-29_DD), 9999999999999400e-16_DD);
    BOOST_TEST_EQ(exp("-8000000000000000000000000000000032e-66"_DL), "9999999999999999999999999999999920e-34"_DL);
    BOOST_TEST_EQ(exp(-1e-20_DF), 0.9999999_DF);
    BOOST_TEST_EQ(exp(-1e-390_DD), 0.9999999999999999_DD);
    BOOST_TEST_EQ(exp(1000_DD), (std::numeric_limits<decimal64_t>::max)());
    BOOST_TEST_EQ(exp(-230_DF), 1.2e-100_DF);
    // Arguments found to put the result next to a representable value, closer than three words tell apart
    BOOST_TEST_EQ(exp("1.213007565989904307752549998150721"_DL), "3.363585661048494083468409074112278"_DL);
    BOOST_TEST_EQ(exp("-1.213007565969904194096351605765927"_DL), "0.2973017787536533134192749917915094"_DL);
    // The decimal32_t and decimal64_t arguments whose normal result is the closest to a representable value other
    // than 1, of all arguments, and of the decimal64_t arguments above 1e-9 and below -1e-9
    BOOST_TEST_EQ(exp(9.999995e-7_DF), 1_DF);
    BOOST_TEST_EQ(exp(9.999999999999995e-16_DD), 1_DD);
    BOOST_TEST_EQ(exp(0.1267914924960933_DD), 1.135180299492843_DD);
    BOOST_TEST_EQ(exp(-46.84177248885496_DD), 4.538127418220535e-21_DD);

    fesetround(rounding_mode::fe_dec_upward);
    // Arguments made to put the result next to a rounding boundary, closer than the last stage told apart
    BOOST_TEST_EQ(exp(7999999999999968e-30_DD), 1000000000000008e-15_DD);
    BOOST_TEST_EQ(exp(-6000000000000180e-29_DD), 9999999999999401e-16_DD);
    BOOST_TEST_EQ(exp("-8000000000000000000000000000000032e-66"_DL), "9999999999999999999999999999999921e-34"_DL);
    BOOST_TEST_EQ(exp(0.0094_DL), "1.009444318756591279459315657025094"_DL);
    BOOST_TEST_EQ(exp(-1e-20_DF), 1_DF);
    BOOST_TEST_EQ(exp(1e-20_DF), 1.000001_DF);
    BOOST_TEST_EQ(exp(1e-390_DD), 1.000000000000001_DD);
    BOOST_TEST_EQ(exp(-1000_DD), std::numeric_limits<decimal64_t>::denorm_min());
    BOOST_TEST_EQ(exp(-230_DF), 1.3e-100_DF);
    BOOST_TEST_EQ(exp("1.213007565989904307752549998150721"_DL), "3.363585661048494083468409074112279"_DL);
    BOOST_TEST_EQ(exp("-1.213007565969904194096351605765927"_DL), "0.2973017787536533134192749917915095"_DL);
    BOOST_TEST_EQ(exp(9.999995e-7_DF), 1.000001_DF);
    BOOST_TEST_EQ(exp(9.999999999999995e-16_DD), 1.000000000000001_DD);
    BOOST_TEST_EQ(exp(0.1267914924960933_DD), 1.135180299492844_DD);
    BOOST_TEST_EQ(exp(-46.84177248885496_DD), 4.538127418220536e-21_DD);

    fesetround(rounding_mode::fe_dec_toward_zero);
    BOOST_TEST_EQ(exp(1000_DD), (std::numeric_limits<decimal64_t>::max)());
    BOOST_TEST_EQ(exp(-46.84177248885496_DD), 4.538127418220535e-21_DD);

    fesetround(rounding_mode::fe_dec_to_nearest_from_zero);
    BOOST_TEST_EQ(exp(-912.4682777163705_DD), 5.2e-397_DD);
    BOOST_TEST_EQ(exp(0.09407822313572878_DD), 1.098645682066339_DD);

    fesetround(rounding_mode::fe_dec_to_nearest);
    #endif
}

// A signaling NaN operand gives a quiet NaN (IEEE 754 6.2)
template <typename T>
void test_snan()
{
    #ifndef BOOST_DECIMAL_FAST_MATH
    for (const auto s : {snan<T>("7"), -snan<T>("7")})
    {
        BOOST_TEST(is_quiet_of(exp(s), s));
    }
    #endif
}

int main()
{
    test_nearest();
    test_directed();
    test_snan<decimal32_t>();
    test_snan<decimal64_t>();
    test_snan<decimal128_t>();
    test_snan<decimal_fast32_t>();
    test_snan<decimal_fast64_t>();
    test_snan<decimal_fast128_t>();

    return boost::report_errors();
}
