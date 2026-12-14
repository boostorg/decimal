// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// See: https://github.com/boostorg/decimal/issues/1590

#include <boost/decimal.hpp>
#include <boost/core/lightweight_test.hpp>
#include <cerrno>
#include <cfenv>
#include <cstdint>
#include <initializer_list>
#include <limits>

using namespace boost::decimal;

// The step out from the largest finite value is exact, so it is infinity in each rounding mode
template <typename T>
void test()
{
    const T max_value {(std::numeric_limits<T>::max)()};
    const T inf {std::numeric_limits<T>::infinity()};

    BOOST_TEST_EQ(nextafter(max_value, inf), inf);
    BOOST_TEST_EQ(nextafter(-max_value, -inf), -inf);
    BOOST_TEST_LT(nextafter(max_value, T{0}), max_value);
    BOOST_TEST_GT(nextafter(-max_value, T{0}), -max_value);

    #ifndef BOOST_DECIMAL_UNSUPPORTED_LONG_DOUBLE
    BOOST_TEST_EQ(nexttoward(max_value, std::numeric_limits<long double>::infinity()), inf);
    BOOST_TEST_EQ(nexttoward(-max_value, -std::numeric_limits<long double>::infinity()), -inf);
    #endif
}

// A finite direction past the largest finite value also steps to infinity, also with fast math
void test_finite_direction()
{
    const decimal32_t max_value {(std::numeric_limits<decimal32_t>::max)()};
    const auto inf_bits {to_bits(std::numeric_limits<decimal32_t>::infinity())};

    BOOST_TEST_EQ(to_bits(nexttoward(max_value, (std::numeric_limits<decimal128_t>::max)())), inf_bits);
    BOOST_TEST_EQ(to_bits(-nexttoward(-max_value, -(std::numeric_limits<decimal_fast128_t>::max)())), inf_bits);

    #ifndef BOOST_DECIMAL_UNSUPPORTED_LONG_DOUBLE
    BOOST_TEST_EQ(to_bits(nexttoward(max_value, 1e100L)), inf_bits);
    BOOST_TEST_EQ(to_bits(-nexttoward(-max_value, -1e100L)), inf_bits);
    #endif
}

// An equal direction with more digits converts without rounding
void test_equal_direction()
{
    using namespace boost::decimal::literals;

    // The bits show that the result is the converted direction, not the first value
    BOOST_TEST_EQ(to_bits(nexttoward("1"_DF, "1.00000000000"_DL)), to_bits(decimal32_t{1000000, -6}));
    BOOST_TEST_EQ(to_bits(nexttoward("1"_DD, "1.0"_DLF)), to_bits(static_cast<decimal64_t>("1.0"_DLF)));
    BOOST_TEST_EQ(nexttoward("1"_DDF, "1.00000000000000000000"_DLF), "1"_DDF);
    BOOST_TEST_EQ(nexttoward("1e-101"_DF, "1.000e-101"_DL), "1e-101"_DF);
    BOOST_TEST(signbit(nexttoward(0_DF, -0_DL)));
    BOOST_TEST(!signbit(nexttoward(-0_DF, 0_DL)));
}

// A direction between the first value and its neighbor steps to the neighbor, also with fast math
void test_near_direction()
{
    using namespace boost::decimal::literals;

    const decimal32_t up {1000001, -6};
    const decimal32_t down {9999999, -7};
    BOOST_TEST_EQ(nexttoward(1_DF, "1.00000000000000000001"_DL), up);
    BOOST_TEST_EQ(nexttoward(1_DF, "0.99999999999999999999"_DL), down);
    BOOST_TEST_EQ(nexttoward(-1_DF, "-1.00000000000000000001"_DLF), -up);
    BOOST_TEST_EQ(nexttoward(-1_DF, "-0.99999999999999999999"_DLF), -down);

    const decimal_fast64_t up_fast {INT64_C(1000000000000001), -15};
    const decimal_fast64_t down_fast {INT64_C(9999999999999999), -16};
    BOOST_TEST_EQ(nexttoward(1_DDF, "1.00000000000000000001"_DLF), up_fast);
    BOOST_TEST_EQ(nexttoward(1_DDF, "0.99999999999999999999"_DLF), down_fast);
    BOOST_TEST_EQ(nexttoward(-1_DDF, "-1.00000000000000000001"_DL), -up_fast);
    BOOST_TEST_EQ(nexttoward(-1_DDF, "-0.99999999999999999999"_DL), -down_fast);
}

// An overflow and a step to a subnormal value do not set errno or the floating-point exception flags
void test_no_error_report()
{
    using namespace boost::decimal::literals;

    const decimal32_t max_value {(std::numeric_limits<decimal32_t>::max)()};
    const auto direction {(std::numeric_limits<decimal128_t>::max)()};

    std::feclearexcept(FE_ALL_EXCEPT);
    errno = 0;
    const auto overflow {nexttoward(max_value, direction)};
    const int overflow_error {errno};
    const int overflow_flags {std::fetestexcept(FE_ALL_EXCEPT)};
    BOOST_TEST_EQ(overflow_error, 0);
    BOOST_TEST_EQ(overflow_flags, 0);
    BOOST_TEST_EQ(to_bits(overflow), to_bits(std::numeric_limits<decimal32_t>::infinity()));

    std::feclearexcept(FE_ALL_EXCEPT);
    errno = 0;
    const auto subnormal {nexttoward(0_DF, direction)};
    const int subnormal_error {errno};
    const int subnormal_flags {std::fetestexcept(FE_ALL_EXCEPT)};
    BOOST_TEST_EQ(subnormal_error, 0);
    BOOST_TEST_EQ(subnormal_flags, 0);
    BOOST_TEST_EQ(subnormal, std::numeric_limits<decimal32_t>::denorm_min());
}

// Runs the check in each rounding mode
template <typename Check>
void in_all_modes(const Check check)
{
    check();

    #ifndef BOOST_DECIMAL_NO_CONSTEVAL_DETECTION
    // fesetround has an effect only with the detection of constant evaluation
    for (const auto mode : {rounding_mode::fe_dec_downward, rounding_mode::fe_dec_upward,
                            rounding_mode::fe_dec_toward_zero, rounding_mode::fe_dec_to_nearest_from_zero})
    {
        fesetround(mode);
        check();
    }
    fesetround(rounding_mode::fe_dec_to_nearest);
    #endif
}

int main()
{
    #ifndef BOOST_DECIMAL_FAST_MATH
    in_all_modes(test<decimal32_t>);
    in_all_modes(test<decimal64_t>);
    in_all_modes(test<decimal128_t>);
    in_all_modes(test<decimal_fast32_t>);
    in_all_modes(test<decimal_fast64_t>);
    in_all_modes(test<decimal_fast128_t>);
    #endif

    in_all_modes(test_finite_direction);
    in_all_modes(test_equal_direction);
    in_all_modes(test_near_direction);
    test_no_error_report();

    return boost::report_errors();
}
