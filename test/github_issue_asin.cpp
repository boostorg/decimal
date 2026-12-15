// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// See: https://github.com/boostorg/decimal/issues/NNNN

#include <boost/decimal.hpp>
#include <boost/core/lightweight_test.hpp>
#include "quiet_nan.hpp"

using namespace boost::decimal;
using namespace boost::decimal::literals;

// The expected values are asin(x) and acos(x) rounded once, from Python's decimal module
void test_nearest()
{
    // Arguments made to put the result next to a rounding boundary, closer than the last stage told apart
    BOOST_TEST_EQ(acos("6676537945499425779730892496181931e-45"_DL), "1570796326788220081285822265860020e-33"_DL);
    BOOST_TEST_EQ(asin(0.05_DF), 0.05002086_DF);
    BOOST_TEST_EQ(asin(0.05_DD), 0.05002085680577001_DD);
    BOOST_TEST_EQ(asin(0.05_DL), "0.05002085680577001466274438682046411"_DL);
    BOOST_TEST_EQ(asin(0.01_DL), "0.01000016667416711312562227707199038"_DL);
    BOOST_TEST_EQ(asin(-0.7998671_DF), -0.9270738_DF);
    BOOST_TEST_EQ(asin(1E-60_DD), 1.000000000000000E-60_DD);
    BOOST_TEST_EQ(asin(-0.003_DF), -0.003000005_DF);
    // Where two words leave the result to three, and one word to two
    BOOST_TEST_EQ(asin(0.104_DL), "0.1041883957412958806130176441808407"_DL);
    BOOST_TEST_EQ(acos(0.122_DL), "1.448491640287984430522321981114637"_DL);
    BOOST_TEST_EQ(asin(0.81_DD), 0.9441521151541560_DD);
    BOOST_TEST_EQ(acos(0.713_DD), 0.7770287725707690_DD);
    BOOST_TEST_EQ(acos(0.237_DD), 1.331519622217062_DD);
    BOOST_TEST_EQ(asin(0.116_DD), 0.1162617373233272_DD);
    BOOST_TEST_EQ(asin(0.5_DD), 0.5235987755982989_DD);
    BOOST_TEST_EQ(asin(0.99_DD), 1.429256853470469_DD);
    BOOST_TEST_EQ(asin(0.999_DD), 1.526071239626163_DD);
    BOOST_TEST_EQ(asin(-0.9999_DL), "-1.556654073317383741635081465822095"_DL);
    BOOST_TEST_EQ(asin(0.995_DL), "1.470754613183356589905832917998823"_DL);
    BOOST_TEST_EQ(asin(0.3_DF), 0.3046927_DF);
    BOOST_TEST_EQ(acos(0.003_DD), 1.567796322294878_DD);
    BOOST_TEST_EQ(acos(-0.003_DF), 1.573796_DF);
    BOOST_TEST_EQ(acos(0.99999_DD), 0.004472139681787927_DD);
    BOOST_TEST_EQ(acos(0.99999_DF), 0.004472140_DF);
    BOOST_TEST_EQ(acos("0.9999999999999999999999999999999999"_DL), "1.414213562373095048801688724209698E-17"_DL);
    // sqrt(2w) and its w/12 term exact, which puts the 3w^2/160 term on a rounding boundary
    BOOST_TEST_EQ(acos("0.9999999999999999999999999998875"_DL), "1.500000000000000000000000000014063E-14"_DL);
    BOOST_TEST_EQ(acos("0.06537041789163665433003886727831877"_DL), "1.505379261336168285048172435760927"_DL);
    BOOST_TEST_EQ(acos(0.5_DD), 1.047197551196598_DD);
    BOOST_TEST_EQ(acos(-0.5_DF), 2.094395_DF);
    BOOST_TEST_EQ(acos(-0.9999_DD), 3.127450400112280_DD);
    BOOST_TEST_EQ(asin(-0.7998671_DFF), -0.9270738_DFF);
    BOOST_TEST_EQ(acos(0.99999_DDF), 0.004472139681787927_DDF);
    BOOST_TEST_EQ(acos(0.9_DLF), "0.4510268117962624325446446357943518"_DLF);
    BOOST_TEST_EQ(acos(1_DD), 0_DD);
    BOOST_TEST_EQ(acos(0_DF), 1.570796_DF);
    BOOST_TEST_EQ(acos(-0_DD), 1.570796326794897_DD);
    BOOST_TEST_EQ(acos(0_DL), "1.570796326794896619231321691639751"_DL);
    // A result next to a rounding boundary that is a constant plus a small term, where the values of the argument next to
    // each other give results that three words do not tell apart
    BOOST_TEST_EQ(acos("-7030281057901415300312447089512528e-60"_DL), "1570796326794896619231321698670033e-33"_DL);
    // Three words leave the digits next to a rounding boundary, and six words decide
    BOOST_TEST_EQ(asin("3000000000012345678901236573572213e-34"_DL), "3046926540166916867711236259128637e-34"_DL);
    BOOST_TEST_EQ(acos("3000000000012345678901239200242127e-34"_DL), "1266103672778204932460197790377064e-33"_DL);
    BOOST_TEST_EQ(acos("-6000000000012345678901895532410954e-34"_DL), "2214297435589724215896868754969698e-33"_DL);
    // An argument found to put the result next to a midpoint, closer than three words tell apart
    BOOST_TEST_EQ(asin("6200000000012504306697126423213928e-36"_DL), "6200039722032953226275235859380012e-36"_DL);
}

void test_directed()
{
    #ifndef BOOST_DECIMAL_NO_CONSTEVAL_DETECTION
    // fesetround has an effect only with the detection of constant evaluation
    fesetround(rounding_mode::fe_dec_downward);
    // Arguments made to put the result next to a rounding boundary, closer than the last stage told apart
    BOOST_TEST_EQ(acos("6104271215695744068908404188896410e-45"_DL), "1570796326788792348015625947570842e-33"_DL);
    // x^3/6 ends on a digit of the result, and x^5 is below three words
    BOOST_TEST_EQ(asin(3E-16_DL), "3.000000000000000000000000000000045E-16"_DL);
    BOOST_TEST_EQ(asin(-0.1107962_DF), -0.1110242_DF);
    BOOST_TEST_EQ(acos(0.1929245540962392_DD), 1.376654500811053_DD);
    BOOST_TEST_EQ(asin("-0.9993596794963899153161094199321795"_DL), "-1.535008372107914734058462530021444"_DL);
    BOOST_TEST_EQ(acos("0.6270410123727878600243485968237583"_DL), "0.8930474601568815172728723528362396"_DL);
    BOOST_TEST_EQ(acos(0.9_DL), "0.4510268117962624325446446357943518"_DL);
    BOOST_TEST_EQ(asin(1_DD), 1.570796326794896_DD);
    BOOST_TEST_EQ(acos(-1_DF), 3.141592_DF);
    // Three words leave the digits next to a rounding boundary, and six words decide
    BOOST_TEST_EQ(asin("9000000000012345678901237238575961e-34"_DL), "1119769515001466479671942989124146e-33"_DL);
    BOOST_TEST_EQ(acos("9000000000012345678901238762357548e-34"_DL), "4510268117934301395593783529361343e-34"_DL);
    BOOST_TEST_EQ(acos("-6000000000012345678901895532410950e-34"_DL), "2214297435589724215896868754969697e-33"_DL);
    // An argument found to put the result next to a representable value, closer than three words tell apart
    BOOST_TEST_EQ(asin("4500000000012360397315234690415161e-36"_DL), "4500015187650758284406349463316065e-36"_DL);

    fesetround(rounding_mode::fe_dec_upward);
    // Arguments made to put the result next to a rounding boundary, closer than the last stage told apart
    BOOST_TEST_EQ(acos("-7752509165930402770055480245308345e-45"_DL), "1570796326802649128397252094409808e-33"_DL);
    BOOST_TEST_EQ(acos("2129068087859296965085883361215602e-44"_DL), "1570796326773605938352728721988891e-33"_DL);
    BOOST_TEST_EQ(acos("2442098584699687552910487472296154e-66"_DL), "1570796326794896619231321691639749e-33"_DL);
    BOOST_TEST_EQ(asin(3E-16_DL), "3.000000000000000000000000000000046E-16"_DL);
    BOOST_TEST_EQ(acos(0.7244133_DF), 0.7606134_DF);
    BOOST_TEST_EQ(asin(0.75_DL), "0.8480620789814810080529443389984181"_DL);
    BOOST_TEST_EQ(asin(-1_DF), -1.570796_DF);
    BOOST_TEST_EQ(acos(-1_DF), 3.141593_DF);
    BOOST_TEST_EQ(acos(0_DF), 1.570797_DF);
    BOOST_TEST_EQ(asin("9000000000012345678901237238575961e-34"_DL), "1119769515001466479671942989124147e-33"_DL);
    BOOST_TEST_EQ(acos("9000000000012345678901238762357548e-34"_DL), "4510268117934301395593783529361344e-34"_DL);
    BOOST_TEST_EQ(acos("-6000000000012345678901895532410950e-34"_DL), "2214297435589724215896868754969698e-33"_DL);
    BOOST_TEST_EQ(asin("4500000000012360397315234690415161e-36"_DL), "4500015187650758284406349463316066e-36"_DL);

    fesetround(rounding_mode::fe_dec_to_nearest_from_zero);
    BOOST_TEST_EQ(asin(-0.5800143320018901_DD), -0.6187462843400824_DD);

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
        BOOST_TEST(is_quiet_of(asin(s), s));
        BOOST_TEST(is_quiet_of(acos(s), s));
    }
    #endif
}

// Raw bits can store a coefficient of p + 1 digits: asin and acos of such an x above 1 are NaN
void test_raw_coefficient()
{
    #ifndef BOOST_DECIMAL_FAST_MATH
    const auto x32 {from_bits(UINT32_C(0x6BD89681))};
    const auto x64 {from_bits(UINT64_C(0x6BF386F26FC10001))};
    const auto x128 {from_bits(boost::int128::uint128_t {UINT64_C(0x2FFDED09BEAD87C0), UINT64_C(0x378D8E6400000001)})};
    BOOST_TEST(isnan(asin(x32)) && isnan(asin(-x32)) && isnan(acos(x32)) && isnan(acos(-x32)));
    BOOST_TEST(isnan(asin(x64)) && isnan(asin(-x64)) && isnan(acos(x64)) && isnan(acos(-x64)));
    BOOST_TEST(isnan(asin(x128)) && isnan(asin(-x128)) && isnan(acos(x128)) && isnan(acos(-x128)));
    BOOST_TEST_EQ(acos(from_bits(UINT32_C(0x6BD89680))), 0_DF);
    #endif
}

int main()
{
    test_raw_coefficient();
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
