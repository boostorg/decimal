// Copyright 2026 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// The vendored boost::int128 rotl and rotr are defined for every int count, as std::rotl and std::rotr are.
// The count INT_MIN is a multiple of 128, so the rotation is the identity.
// Negating INT_MIN in int overflows, so the negation must happen in unsigned.

#include <boost/decimal/uint128_t.hpp>
#include <boost/core/lightweight_test.hpp>
#include <climits>
#include <cstddef>
#include <cstdint>

using boost::int128::uint128;

// Left rotation by a count already reduced to [0, 128)
static uint128 reference_rotl(const uint128 x, const unsigned k)
{
    return k == 0U ? x : (x << k) | (x >> (128U - k));
}

// The counts are read through a volatile so they are not compile time constants
static void test_modular_counts()
{
    const int counts[]
    {
        INT_MIN, INT_MIN + 1, INT_MIN + 5, INT_MIN + 63, INT_MIN + 64, INT_MIN + 127, INT_MIN + 128,
        -257, -129, -128, -127, -65, -64, -5, -1, 0, 1, 5, 63, 64, 127, 128, 129, 257,
        INT_MAX - 128, INT_MAX - 1, INT_MAX
    };

    const uint128 x {UINT64_C(0x0123456789abcdef), UINT64_C(0xfedcba9876543210)};

    for (std::size_t i {}; i < sizeof(counts) / sizeof(counts[0]); ++i)
    {
        volatile int vs {counts[i]};
        const int s {vs};

        // Reduce the count modulo 128 in a wide signed type
        const auto k {static_cast<unsigned>((static_cast<long long>(s) % 128 + 128) % 128)};

        BOOST_TEST(boost::int128::rotl(x, s) == reference_rotl(x, k));
        BOOST_TEST(boost::int128::rotr(x, s) == reference_rotl(x, (128U - k) % 128U));
    }
}

static void test_int_min()
{
    volatile int vmin {INT_MIN};
    const int imin {vmin};

    const uint128 x {UINT64_C(0x0123456789abcdef), UINT64_C(0xfedcba9876543210)};

    BOOST_TEST(boost::int128::rotl(x, imin) == x);
    BOOST_TEST(boost::int128::rotr(x, imin) == x);

    // INT_MIN + 1 is a rotation by 1
    const uint128 left_1 {UINT64_C(0x02468acf13579bdf), UINT64_C(0xfdb97530eca86420)};
    const uint128 right_1 {UINT64_C(0x0091a2b3c4d5e6f7), UINT64_C(0xff6e5d4c3b2a1908)};

    BOOST_TEST(boost::int128::rotl(x, imin + 1) == left_1);
    BOOST_TEST(boost::int128::rotr(x, imin + 1) == right_1);
}

int main()
{
    test_int_min();
    test_modular_counts();

    return boost::report_errors();
}
