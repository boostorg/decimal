// Copyright 2026 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// Constant evaluation twin of test_int128_rotate_int_min.cpp.
// Negating INT_MIN in int is signed overflow, which is not a constant expression.

#include <boost/decimal/uint128_t.hpp>
#include <climits>
#include <cstdint>

#ifdef _MSC_VER
#  pragma warning(push)
#  pragma warning(disable:4307)
#endif

namespace {

constexpr boost::int128::uint128 x {UINT64_C(0x0123456789abcdef), UINT64_C(0xfedcba9876543210)};

// The count INT_MIN is a multiple of 128, so the rotation is the identity
static_assert(boost::int128::rotl(x, INT_MIN) == x, "rotl by INT_MIN");
static_assert(boost::int128::rotr(x, INT_MIN) == x, "rotr by INT_MIN");

// INT_MIN + 64 is a rotation by 64, which swaps the halves
constexpr boost::int128::uint128 swapped {UINT64_C(0xfedcba9876543210), UINT64_C(0x0123456789abcdef)};

static_assert(boost::int128::rotl(x, INT_MIN + 64) == swapped, "rotl by INT_MIN + 64");
static_assert(boost::int128::rotr(x, INT_MIN + 64) == swapped, "rotr by INT_MIN + 64");

// INT_MIN + 1 is a rotation by 1
constexpr boost::int128::uint128 left_1 {UINT64_C(0x02468acf13579bdf), UINT64_C(0xfdb97530eca86420)};
constexpr boost::int128::uint128 right_1 {UINT64_C(0x0091a2b3c4d5e6f7), UINT64_C(0xff6e5d4c3b2a1908)};

static_assert(boost::int128::rotl(x, INT_MIN + 1) == left_1, "rotl by INT_MIN + 1");
static_assert(boost::int128::rotr(x, INT_MIN + 1) == right_1, "rotr by INT_MIN + 1");

// INT_MAX is a rotation by 127, which is the opposite rotation by 1
static_assert(boost::int128::rotl(x, INT_MAX) == right_1, "rotl by INT_MAX");
static_assert(boost::int128::rotr(x, INT_MAX) == left_1, "rotr by INT_MAX");

// Negative counts that do not overflow when negated
static_assert(boost::int128::rotl(x, -1) == right_1, "rotl by -1");
static_assert(boost::int128::rotr(x, -1) == left_1, "rotr by -1");
static_assert(boost::int128::rotl(x, -128) == x, "rotl by -128");

} // namespace

#ifdef _MSC_VER
#  pragma warning(pop)
#endif

int main()
{
    return 0;
}
