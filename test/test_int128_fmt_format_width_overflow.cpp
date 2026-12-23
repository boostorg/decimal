// Copyright 2026 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// The width of a replacement field is accumulated into an int. A width that does not fit must be
// rejected with fmt::format_error at parse time instead of overflowing. Widths up to INT_MAX parse.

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

// True when fmt::vformat throws fmt::format_error and nothing else
template <typename T>
bool rejected_by_vformat(const char* spec, const T& value)
{
    try
    {
        static_cast<void>(fmt::vformat(spec, fmt::make_format_args(value)));
    }
    catch (const fmt::format_error&)
    {
        return true;
    }
    catch (...)
    {
        return false;
    }

    return false;
}

// Runs the formatter's parse on the text after the colon (including the closing brace).
// Returns 1 if it parses, 0 if it throws fmt::format_error, -1 for any other exception.
template <typename T>
int parse_result(const char* spec)
{
    fmt::format_parse_context ctx {spec};
    fmt::formatter<T> f;

    try
    {
        static_cast<void>(f.parse(ctx));
    }
    catch (const fmt::format_error&)
    {
        return 0;
    }
    catch (...)
    {
        return -1;
    }

    return 1;
}

template <typename T>
void test_vformat_rejects()
{
    const T value {1};

    // The cases from the review: 2^31 and 2^32 + 1
    BOOST_TEST(rejected_by_vformat("{:2147483648}", value));
    BOOST_TEST(rejected_by_vformat("{:4294967297}", value));
    BOOST_TEST(rejected_by_vformat("{:4294967301}", value));

    // Other fields that carry the same width
    BOOST_TEST(rejected_by_vformat("{:<2147483648d}", value));
    BOOST_TEST(rejected_by_vformat("{:*^4294967297x}", value));
    BOOST_TEST(rejected_by_vformat("{:+#02147483648b}", value));
    BOOST_TEST(rejected_by_vformat("{:02147483648}", value));

    // Many digits
    BOOST_TEST(rejected_by_vformat("{:99999999999999999999999999999999999999999999}", value));
    BOOST_TEST(rejected_by_vformat("{:18446744073709551616}", value));
    BOOST_TEST(rejected_by_vformat("{:18446744073709551615x}", value));
}

template <typename T>
void test_parse()
{
    // The largest width int can hold is accepted
    BOOST_TEST_EQ(parse_result<T>("2147483647}"), 1);
    BOOST_TEST_EQ(parse_result<T>("0}"), 1);
    BOOST_TEST_EQ(parse_result<T>("12}"), 1);
    BOOST_TEST_EQ(parse_result<T>("<2147483647x}"), 1);

    // One past it, and the first value whose next multiplication overflows
    BOOST_TEST_EQ(parse_result<T>("2147483648}"), 0);
    BOOST_TEST_EQ(parse_result<T>("2147483650}"), 0);
    BOOST_TEST_EQ(parse_result<T>("3000000000}"), 0);
    BOOST_TEST_EQ(parse_result<T>("21474836470}"), 0);
    BOOST_TEST_EQ(parse_result<T>("4294967297}"), 0);
    BOOST_TEST_EQ(parse_result<T>("4294967296}"), 0);
    BOOST_TEST_EQ(parse_result<T>("2147483648x}"), 0);
    BOOST_TEST_EQ(parse_result<T>("99999999999999999999999999999999999999999999}"), 0);
}

template <typename T>
void test_ordinary_widths()
{
    const T value {7};

    BOOST_TEST_CSTR_EQ(fmt::format("{:5}", value).c_str(), "    7");
    BOOST_TEST_CSTR_EQ(fmt::format("{:<5}", value).c_str(), "7    ");
    BOOST_TEST_CSTR_EQ(fmt::format("{:05}", value).c_str(), "00007");
    BOOST_TEST_CSTR_EQ(fmt::format("{:12}", value).c_str(), "           7");
}

int main()
{
    test_vformat_rejects<boost::int128::uint128>();
    test_vformat_rejects<boost::int128::int128>();

    test_parse<boost::int128::uint128>();
    test_parse<boost::int128::int128>();

    test_ordinary_widths<boost::int128::uint128>();
    test_ordinary_widths<boost::int128::int128>();

    return boost::report_errors();
}

#else

int main()
{
    return 0;
}

#endif
