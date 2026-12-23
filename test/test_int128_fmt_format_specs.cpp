// Copyright 2026 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// The {fmt} parser follows the integer specification of the standard: the locale modifier L, a width
// taken from an argument ({} and {n}) and the c presentation type. Where {fmt} agrees with
// std::format the oracle is the same specification applied to unsigned long long and long long;
// the known differences, such as c and the zeros of 0 with L, use literals and are documented.

#ifdef __GNUC__
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Wfloat-equal"
#endif

#define FMT_HEADER_ONLY
#include <boost/decimal/detail/int128.hpp>
#include <boost/decimal/detail/int128/fmt_format.hpp>
#include <boost/core/lightweight_test.hpp>

// The rejected specifications are reported by exceptions
#if defined(BOOST_DECIMAL_DETAIL_INT128_HAS_FMT_FORMAT) && !defined(BOOST_DECIMAL_DETAIL_INT128_DISABLE_EXCEPTIONS)

#include <climits>
#include <cstddef>
#include <limits>
#include <locale>
#include <string>
#include <utility>

namespace {

using boost::int128::int128;
using boost::int128::uint128;

// A numpunct with a chosen separator and grouping, so that L has a visible effect
struct custom_numpunct : std::numpunct<char>
{
    char separator;
    std::string group_sizes;

    custom_numpunct(const char sep, std::string groups) : separator {sep}, group_sizes {std::move(groups)} {}

    char do_thousands_sep() const override { return separator; }
    std::string do_grouping() const override { return group_sizes; }
};

std::locale make_locale(const char sep, std::string groups)
{
    return std::locale {std::locale::classic(), new custom_numpunct {sep, std::move(groups)}};
}

// fmt::vformat of spec with the given arguments, "format_error" for fmt::format_error, "other" for any other exception
template <typename... Args>
std::string vf(const std::locale& loc, const char* spec, const Args&... args)
{
    try
    {
        return fmt::vformat(loc, spec, fmt::make_format_args(args...));
    }
    catch (const fmt::format_error&)
    {
        return "format_error";
    }
    catch (...)
    {
        return "other";
    }
}

template <typename... Args>
std::string vf(const char* spec, const Args&... args)
{
    return vf(std::locale::classic(), spec, args...);
}

// True for either kind of failure: the older parser errors are not fmt::format_error
bool failed(const std::string& result)
{
    return result == "format_error" || result == "other";
}

// The text of spec applied to a 128-bit type and to the builtin of the same value must agree
template <typename Wide, typename Narrow>
void same_as_builtin(const std::locale& loc, const char* spec, const Narrow narrow_value)
{
    const Wide wide_value {narrow_value};
    const auto wide_text {vf(loc, spec, wide_value)};
    const auto narrow_text {vf(loc, spec, narrow_value)};

    BOOST_TEST_EQ(std::string {spec} + " => " + wide_text, std::string {spec} + " => " + narrow_text);
}

constexpr const char* locale_specs[] = {
    "{:L}", "{:Lx}", "{:LX}", "{:#Lx}", "{:#LX}", "{:Lb}", "{:#Lb}", "{:Lo}", "{:#Lo}", "{:Ld}",
    "{:3L}", "{:12L}", "{:<12L}", "{:^12L}", "{:*>12L}", "{:*^13L}",
    "{:0>12L}", "{:<012L}"
};

// {fmt} rejects a sign for an unsigned argument, so these are compared for signed values only
constexpr const char* signed_specs[] = {"{:+L}", "{: L}", "{:-L}", "{:+Lx}"};

// {fmt} places the zeros of the 0 flag before the sign and the prefix when L is given, so
// these are only compared for values without either
constexpr const char* zero_pad_specs[] = {"{:012L}", "{:012Lx}"};

constexpr unsigned long long unsigned_values[] = {
    0ULL, 7ULL, 99ULL, 100ULL, 999ULL, 1000ULL, 1234ULL, 1234567ULL, 123456789012ULL,
    123456789012345ULL, 18446744073709551615ULL
};

constexpr long long signed_values[] = {
    0LL, 7LL, -7LL, -999LL, -1000LL, 1234567LL, -1234567LL, 123456789012LL, -123456789012LL,
    9223372036854775807LL, (std::numeric_limits<long long>::min)()
};

void test_locale_matches_builtin()
{
    const auto classic {std::locale::classic()};
    const auto groups3 {make_locale(',', "\3")};
    const auto groups12 {make_locale('.', "\1\2")};
    const auto no_groups {make_locale(',', "")};
    const auto capped {make_locale(',', std::string {"\2"} + static_cast<char>(CHAR_MAX))};
    const auto space_sep {make_locale(' ', "\3")};

    const std::locale locales[] = {classic, groups3, groups12, no_groups, capped, space_sep};

    for (const auto& loc : locales)
    {
        for (const auto* spec : locale_specs)
        {
            for (const auto value : unsigned_values)
            {
                same_as_builtin<uint128>(loc, spec, value);
                same_as_builtin<int128>(loc, spec, static_cast<long long>(value & 0x7FFFFFFFFFFFFFFFULL));
            }

            for (const auto value : signed_values)
            {
                same_as_builtin<int128>(loc, spec, value);
            }
        }

        for (const auto* spec : signed_specs)
        {
            for (const auto value : signed_values)
            {
                same_as_builtin<int128>(loc, spec, value);
            }
        }

        for (const auto* spec : zero_pad_specs)
        {
            for (const auto value : unsigned_values)
            {
                same_as_builtin<uint128>(loc, spec, value);
            }
        }
    }
}

void test_locale_values()
{
    const auto groups3 {make_locale(',', "\3")};
    const auto classic {std::locale::classic()};

    // The classic locale does not group
    const uint128 small {1234567U};
    const int128 negative {-1234567};
    BOOST_TEST_EQ(vf(classic, "{:L}", small), std::string {"1234567"});
    BOOST_TEST_EQ(vf(classic, "{:L}", negative), std::string {"-1234567"});
    BOOST_TEST_EQ(vf(classic, "{:12L}", small), std::string {"     1234567"});
    BOOST_TEST_EQ(vf(classic, "{:Ld}", small), std::string {"1234567"});

    // Without L the locale is not used
    BOOST_TEST_EQ(vf(groups3, "{}", small), std::string {"1234567"});
    BOOST_TEST_EQ(vf(groups3, "{:d}", small), std::string {"1234567"});

    // Values that do not fit in 64 bits
    const uint128 two_pow_64 {1U, 0U};
    const uint128 max_u128 {(std::numeric_limits<uint128>::max)()};
    const int128 min_i128 {(std::numeric_limits<int128>::min)()};
    BOOST_TEST_EQ(vf(groups3, "{:L}", two_pow_64), std::string {"18,446,744,073,709,551,616"});
    BOOST_TEST_EQ(vf(groups3, "{:L}", max_u128), std::string {"340,282,366,920,938,463,463,374,607,431,768,211,455"});
    BOOST_TEST_EQ(vf(groups3, "{:L}", min_i128), std::string {"-170,141,183,460,469,231,731,687,303,715,884,105,728"});
    BOOST_TEST_EQ(vf(groups3, "{:#Lx}", max_u128), std::string {"0xff,fff,fff,fff,fff,fff,fff,fff,fff,fff,fff"});
    BOOST_TEST_EQ(vf(groups3, "{:#Lx}", two_pow_64), std::string {"0x10,000,000,000,000,000"});
    BOOST_TEST_EQ(vf(groups3, "{:+L}", two_pow_64), std::string {"+18,446,744,073,709,551,616"});
    BOOST_TEST_EQ(vf(groups3, "{:030L}", min_i128), std::string {"-170,141,183,460,469,231,731,687,303,715,884,105,728"});
    BOOST_TEST_EQ(vf(groups3, "{:060L}", two_pow_64), std::string {"000000000000000000000000000000000018,446,744,073,709,551,616"});

    // Zero padding goes between the prefix and the grouped digits, as it does for std::format
    const uint128 value {1234567U};
    BOOST_TEST_EQ(vf(groups3, "{:#012Lx}", value), std::string {"0x00012d,687"});
    BOOST_TEST_EQ(vf(groups3, "{:+012L}", value), std::string {"+001,234,567"});
    BOOST_TEST_EQ(vf(groups3, "{:012L}", int128 {-1234567}), std::string {"-001,234,567"});

    // A group size of zero, a negative one or CHAR_MAX ends the grouping (the last size repeats otherwise)
    const int128 big {123456789012LL};
    BOOST_TEST_EQ(vf(make_locale('_', std::string {"\3\0", 2}), "{:L}", big), std::string {"123456789_012"});
    BOOST_TEST_EQ(vf(make_locale('_', std::string {"\3\0\2", 3}), "{:L}", big), std::string {"123456789_012"});
    BOOST_TEST_EQ(vf(make_locale('_', std::string {"\3\2\0\1", 4}), "{:L}", big), std::string {"1234567_89_012"});
    BOOST_TEST_EQ(vf(make_locale('_', std::string {"\3\xfe", 2}), "{:L}", big), std::string {"123456789_012"});
    BOOST_TEST_EQ(vf(make_locale('_', std::string {"\3\x7f", 2}), "{:L}", big), std::string {"123456789_012"});
    BOOST_TEST_EQ(vf(make_locale('_', "\2\3"), "{:L}", big), std::string {"1_234_567_890_12"});
    BOOST_TEST_EQ(vf(make_locale('_', "\1"), "{:L}", int128 {12345}), std::string {"1_2_3_4_5"});
}

// fmt::vformat without a locale argument, which formats with the global locale
template <typename... Args>
std::string vg(const char* spec, const Args&... args)
{
    try
    {
        return fmt::vformat(spec, fmt::make_format_args(args...));
    }
    catch (const fmt::format_error&)
    {
        return "format_error";
    }
    catch (...)
    {
        return "other";
    }
}

// Without a locale argument L uses the global locale
void test_global_locale()
{
    const auto previous {std::locale::global(make_locale(',', "\3"))};

    const uint128 value {1234567U};
    const int128 negative {-1234567};
    BOOST_TEST_EQ(vg("{:L}", value), std::string {"1,234,567"});
    BOOST_TEST_EQ(vg("{:L}", value), vg("{:L}", 1234567ULL));
    BOOST_TEST_EQ(vg("{:L}", negative), vg("{:L}", -1234567LL));
    BOOST_TEST_EQ(vg("{}", value), std::string {"1234567"});

    std::locale::global(previous);

    BOOST_TEST_EQ(vg("{:L}", value), std::string {"1234567"});
}

void test_dynamic_width()
{
    const uint128 value {42U};
    const int128 negative {-42};
    const unsigned long long builtin {42ULL};
    const long long builtin_negative {-42LL};

    const int width {8};
    BOOST_TEST_EQ(vf("{:{}}", value, width), std::string {"      42"});
    BOOST_TEST_EQ(vf("{:{}d}", value, width), std::string {"      42"});
    BOOST_TEST_EQ(vf("{:<{}}", value, width), std::string {"42      "});
    BOOST_TEST_EQ(vf("{:*^{}}", value, width), std::string {"***42***"});
    BOOST_TEST_EQ(vf("{:0{}}", value, width), std::string {"00000042"});
    BOOST_TEST_EQ(vf("{:+0{}x}", value, width), std::string {"+000002a"});
    BOOST_TEST_EQ(vf("{:#0{}x}", value, width), std::string {"0x00002a"});
    BOOST_TEST_EQ(vf("{:{}}", negative, width), std::string {"     -42"});
    BOOST_TEST_EQ(vf("{0:{1}}", value, width), std::string {"      42"});
    BOOST_TEST_EQ(vf("{1:{0}}", width, value), std::string {"      42"});
    BOOST_TEST_EQ(vf("{0:{1}} {0:{2}}", value, 4, 6), std::string {"  42     42"});
    BOOST_TEST_EQ(vf("{:{}} {:{}}", value, 4, negative, 6), std::string {"  42    -42"});
    BOOST_TEST_EQ(vf("{:{}}", value, 0), std::string {"42"});
    BOOST_TEST_EQ(vf("{:{}}", value, 1), std::string {"42"});

    // The same arguments give the same text for the builtin
    BOOST_TEST_EQ(vf("{:{}}", value, width), vf("{:{}}", builtin, width));
    BOOST_TEST_EQ(vf("{:{}}", negative, width), vf("{:{}}", builtin_negative, width));
    BOOST_TEST_EQ(vf("{0:{1}}", value, width), vf("{0:{1}}", builtin, width));
    BOOST_TEST_EQ(vf("{1:{0}x}", width, value), vf("{1:{0}x}", width, builtin));
    BOOST_TEST_EQ(vf("{:#0{}b}", value, 12), vf("{:#0{}b}", builtin, 12));

    // Any standard integer type can hold the width
    const unsigned unsigned_width {8U};
    const long long long_width {8LL};
    const unsigned long long ulong_width {8ULL};
    const short short_width {8};
    const unsigned char char_width {8};
    BOOST_TEST_EQ(vf("{:{}}", value, unsigned_width), std::string {"      42"});
    BOOST_TEST_EQ(vf("{:{}}", value, long_width), std::string {"      42"});
    BOOST_TEST_EQ(vf("{:{}}", value, ulong_width), std::string {"      42"});
    BOOST_TEST_EQ(vf("{:{}}", value, short_width), std::string {"      42"});
    BOOST_TEST_EQ(vf("{:{}}", value, char_width), std::string {"      42"});

    // Arguments that are not a width are rejected
    const int negative_width {-8};
    const long long negative_long {-1LL};
    const bool flag {true};
    const char character {'a'};
    const double floating {8.0};
    const char* text {"8"};
    const uint128 wide_width {8U};
    const int128 wide_signed {8};
    BOOST_TEST_EQ(vf("{:{}}", value, negative_width), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{}}", value, negative_long), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{}}", value, flag), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{}}", value, character), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{}}", value, floating), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{}}", value, text), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{}}", value, wide_width), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{}}", value, wide_signed), std::string {"format_error"});

    // A width past INT_MAX is rejected and never reaches the allocation (K-50 bound)
    const long long just_over {static_cast<long long>(INT_MAX) + 1LL};
    const unsigned long long wrapped {4294967301ULL};
    const unsigned long long huge {(std::numeric_limits<unsigned long long>::max)()};
    BOOST_TEST_EQ(vf("{:{}}", value, just_over), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{}}", value, wrapped), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{}}", value, huge), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{}}", negative, wrapped), std::string {"format_error"});

    // Argument ids: a missing argument, mixing automatic and manual indexing, and a bad index
    BOOST_TEST_EQ(vf("{:{}}", value), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{1}}", value), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{5}}", value, width), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{1}}", value, width), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{0:{}}", value, width), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{}", value, width), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{a}}", value, width), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{ }}", value, width), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{-1}}", value, width), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:{99999999999}}", value, width), std::string {"format_error"});
    BOOST_TEST(failed(vf("{:{}.{}}", value, width, 2)));

    // The dynamic width combines with L
    const auto groups3 {make_locale(',', "\3")};
    BOOST_TEST_EQ(vf(groups3, "{:{}L}", uint128 {1234567U}, 12), std::string {"   1,234,567"});
    BOOST_TEST_EQ(vf(groups3, "{:0{}L}", uint128 {1234567U}, 12), std::string {"0001,234,567"});
}

// 128-bit values and the character range, as numbers: char may be signed or unsigned
void test_char()
{
    constexpr int char_max {static_cast<int>((std::numeric_limits<char>::max)())};
    constexpr int char_min {static_cast<int>((std::numeric_limits<char>::min)())};

    BOOST_TEST_EQ(vf("{:c}", uint128 {65U}), std::string {"A"});
    BOOST_TEST_EQ(vf("{:c}", int128 {65}), std::string {"A"});
    BOOST_TEST_EQ(vf("{:c}", uint128 {65U}), vf("{:c}", 65ULL));
    BOOST_TEST_EQ(vf("{:c}", int128 {65}), vf("{:c}", 65LL));

    // The character is padded as a character is: left aligned by default
    BOOST_TEST_EQ(vf("{:5c}", uint128 {65U}), std::string {"A    "});
    BOOST_TEST_EQ(vf("{:<5c}", uint128 {65U}), std::string {"A    "});
    BOOST_TEST_EQ(vf("{:>5c}", uint128 {65U}), std::string {"    A"});
    BOOST_TEST_EQ(vf("{:^5c}", uint128 {65U}), std::string {"  A  "});
    BOOST_TEST_EQ(vf("{:*^5c}", int128 {65}), std::string {"**A**"});
    BOOST_TEST_EQ(vf("{:5c}", uint128 {65U}), vf("{:5c}", 65ULL));
    BOOST_TEST_EQ(vf("{:^5c}", int128 {65}), vf("{:^5c}", 65LL));
    BOOST_TEST_EQ(vf("{:Lc}", uint128 {65U}), vf("{:Lc}", 65ULL));
    BOOST_TEST_EQ(vf("{:{}c}", uint128 {65U}, 4), std::string {"A   "});

    // NUL is a character like any other
    BOOST_TEST_EQ(vf("{:c}", uint128 {0U}).size(), std::size_t {1});
    BOOST_TEST_EQ(vf("{:c}", int128 {0}).size(), std::size_t {1});
    BOOST_TEST_EQ(vf("{:3c}", uint128 {0U}).size(), std::size_t {3});

    // The largest and smallest char
    BOOST_TEST_EQ(vf("{:c}", uint128 {static_cast<unsigned>(char_max)}), std::string(1, static_cast<char>(char_max)));
    BOOST_TEST_EQ(vf("{:c}", int128 {char_max}), std::string(1, static_cast<char>(char_max)));
    BOOST_TEST_EQ(vf("{:c}", int128 {char_min}), std::string(1, static_cast<char>(char_min)));

    // Values outside the range of char are a format error, whatever their low bits are
    BOOST_TEST_EQ(vf("{:c}", uint128 {static_cast<unsigned>(char_max) + 1U}), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:c}", int128 {char_min - 1}), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:c}", int128 {char_max + 1}), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:c}", uint128 {1U, 65U}), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:c}", uint128 {1U, 0U}), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:c}", uint128 {65U, 0U}), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:c}", int128 {1, 65U}), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:c}", int128 {-1, 65U}), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:c}", (std::numeric_limits<uint128>::max)()), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:c}", (std::numeric_limits<int128>::max)()), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:c}", (std::numeric_limits<int128>::min)()), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:c}", uint128 {1234567U}), std::string {"format_error"});
    BOOST_TEST_EQ(vf("{:c}", int128 {-1234567}), std::string {"format_error"});

    // The sign, the alternate form and zero padding are accepted and ignored with c: they apply to
    // numbers, and the width still pads with the fill character
    for (const auto* spec : {"{:+c}", "{:-c}", "{: c}", "{:#c}", "{:0c}", "{:+#c}", "{:<+c}"})
    {
        BOOST_TEST_EQ(vf(spec, uint128 {65U}), std::string {"A"});
        BOOST_TEST_EQ(vf(spec, int128 {65}), std::string {"A"});
    }

    BOOST_TEST_EQ(vf("{:05c}", uint128 {65U}), std::string {"A    "});
    BOOST_TEST_EQ(vf("{:#05c}", int128 {65}), std::string {"A    "});
    BOOST_TEST_EQ(vf("{:+5c}", uint128 {65U}), std::string {"A    "});
    BOOST_TEST_EQ(vf("{:>+5c}", uint128 {65U}), std::string {"    A"});
    BOOST_TEST_EQ(vf("{:+c}", uint128 {128U, 0U}), std::string {"format_error"});

    // c is a presentation type: nothing may follow it, and it cannot be combined with another
    BOOST_TEST(failed(vf("{:cL}", uint128 {65U})));
    BOOST_TEST(failed(vf("{:cd}", uint128 {65U})));
    BOOST_TEST(failed(vf("{:LL}", uint128 {65U})));
}

void test_unsupported_stay_errors()
{
    for (const auto* spec : {"{:.2}", "{:s}", "{:p}", "{:e}", "{:10.3}", "{:#d.}", "{:{}.}"})
    {
        BOOST_TEST(failed(vf(spec, uint128 {65U}, 8)));
    }
}

} // namespace

int main()
{
    test_locale_matches_builtin();
    test_locale_values();
    test_global_locale();
    test_dynamic_width();
    test_char();
    test_unsupported_stay_errors();

    return boost::report_errors();
}

#else

int main()
{
    return 0;
}

#endif
