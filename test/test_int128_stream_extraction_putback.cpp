// Copyright 2026 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// operator>> reads one character at a time from the stream buffer, as std::num_get does, so the
// first character that is not part of the number is peeked and never consumed. Before the fix it
// read a whole whitespace delimited token and put back the unused characters, so a stream buffer
// that cannot back up (a pipe, or a regular file with libc++) set badbit in the middle of valid
// input.

#include <boost/decimal/detail/int128.hpp>
#include <boost/core/lightweight_test.hpp>
#include <cstddef>
#include <ios>
#include <istream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <utility>

namespace {

// Delivers text one character at a time and has no putback area, like a pipe
class one_char_buf : public std::streambuf
{
public:

    explicit one_char_buf(std::string text) : text_ {std::move(text)} {}

    std::size_t putbacks() const noexcept { return putbacks_; }

protected:

    auto underflow() -> int_type override
    {
        if (pos_ >= text_.size())
        {
            return traits_type::eof();
        }

        ch_ = text_[pos_];
        ++pos_;
        setg(&ch_, &ch_, &ch_ + 1);
        return traits_type::to_int_type(ch_);
    }

    auto pbackfail(int_type) -> int_type override
    {
        ++putbacks_;
        return traits_type::eof();
    }

private:

    std::string text_;
    std::size_t pos_ {};
    char ch_ {};
    std::size_t putbacks_ {};
};

template <typename T>
struct outcome
{
    T value;
    bool fail;
    bool eof;
    bool bad;
    std::string rest;
    std::size_t putbacks;
};

// Extracts one value and then drains what is left in the stream
template <typename T>
auto read_one(const std::string& text, const std::ios_base::fmtflags base = std::ios_base::dec, const bool skipws = true) -> outcome<T>
{
    one_char_buf buf {text};
    std::istream in {&buf};
    in.setf(base, std::ios_base::basefield);
    if (!skipws)
    {
        in.unsetf(std::ios_base::skipws);
    }

    T v {static_cast<T>(7)};
    in >> v;

    outcome<T> result {v, in.fail(), in.eof(), in.bad(), std::string {}, buf.putbacks()};

    in.clear();
    in.unsetf(std::ios_base::skipws);
    char c {};
    while (in.get(c))
    {
        result.rest.push_back(c);
    }

    return result;
}

template <typename T>
void test_comma_separated()
{
    one_char_buf buf {"1,2,3"};
    std::istream is {&buf};
    T a {};
    T b {};
    T c {};
    char comma1 {};
    char comma2 {};

    is >> a >> comma1 >> b >> comma2 >> c;

    BOOST_TEST(!is.bad());
    BOOST_TEST(!is.fail());
    BOOST_TEST(a == static_cast<T>(1));
    BOOST_TEST(b == static_cast<T>(2));
    BOOST_TEST(c == static_cast<T>(3));
    BOOST_TEST(comma1 == ',');
    BOOST_TEST(comma2 == ',');
    BOOST_TEST_EQ(buf.putbacks(), 0U);
}

template <typename T>
void test_end_of_number()
{
    // A number that ends at the end of input sets eofbit, one followed by a character does not
    {
        const auto r {read_one<T>("42")};
        BOOST_TEST(!r.fail && !r.bad);
        BOOST_TEST(r.eof);
        BOOST_TEST(r.value == static_cast<T>(42));
        BOOST_TEST_EQ(r.putbacks, 0U);
    }
    {
        const auto r {read_one<T>("42 ")};
        BOOST_TEST(!r.fail && !r.bad);
        BOOST_TEST(!r.eof);
        BOOST_TEST(r.value == static_cast<T>(42));
        BOOST_TEST_EQ(r.rest, std::string {" "});
        BOOST_TEST_EQ(r.putbacks, 0U);
    }
    {
        const auto r {read_one<T>("12abc")};
        BOOST_TEST(!r.fail && !r.bad);
        BOOST_TEST(r.value == static_cast<T>(12));
        BOOST_TEST_EQ(r.rest, std::string {"abc"});
        BOOST_TEST_EQ(r.putbacks, 0U);
    }

    // Not a number: nothing is consumed
    {
        const auto r {read_one<T>("abc def")};
        BOOST_TEST(r.fail && !r.bad);
        BOOST_TEST(r.value == static_cast<T>(0));
        BOOST_TEST_EQ(r.rest, std::string {"abc def"});
        BOOST_TEST_EQ(r.putbacks, 0U);
    }
}

// Leading whitespace is skipped only when skipws is set, as for the builtin types
template <typename T>
void test_skipws()
{
    {
        const auto r {read_one<T>("  42")};
        BOOST_TEST(!r.fail);
        BOOST_TEST(r.value == static_cast<T>(42));
    }
    {
        const auto r {read_one<T>(" 42", std::ios_base::dec, false)};
        BOOST_TEST(r.fail && !r.bad);
        BOOST_TEST(r.value == static_cast<T>(0));
        BOOST_TEST_EQ(r.rest, std::string {" 42"});
    }
    {
        const auto r {read_one<T>("   ")};
        BOOST_TEST(r.fail && r.eof);
    }
}

// More digits than any fixed buffer holds: leading zeros are digits too
template <typename T>
void test_long_digit_runs()
{
    {
        const auto r {read_one<T>(std::string(200, '0') + "7,")};
        BOOST_TEST(!r.fail && !r.bad);
        BOOST_TEST(r.value == static_cast<T>(7));
        BOOST_TEST_EQ(r.rest, std::string {","});
    }
    {
        const auto r {read_one<T>(std::string(200, '0'))};
        BOOST_TEST(!r.fail && !r.bad);
        BOOST_TEST(r.eof);
        BOOST_TEST(r.value == static_cast<T>(0));
        BOOST_TEST_EQ(r.rest, std::string {});
    }

    // An overflowing run is consumed whole, then the failure is reported
    {
        const auto r {read_one<T>(std::string(300, '9') + ",x")};
        BOOST_TEST(r.fail && !r.bad);
        BOOST_TEST(r.value == static_cast<T>(0));
        BOOST_TEST_EQ(r.rest, std::string {",x"});
    }
    {
        const auto r {read_one<T>("340282366920938463463374607431768211456,")};
        BOOST_TEST(r.fail && !r.bad);
        BOOST_TEST(r.value == static_cast<T>(0));
        BOOST_TEST_EQ(r.rest, std::string {","});
    }
}

// Whatever was consumed (a sign, a 0x prefix) is not restored, as for the builtin types
template <typename T>
void test_consumed_prefixes()
{
    {
        const auto r {read_one<T>("0x1f,", std::ios_base::hex)};
        BOOST_TEST(!r.fail);
        BOOST_TEST(r.value == static_cast<T>(31));
        BOOST_TEST_EQ(r.rest, std::string {","});
        BOOST_TEST_EQ(r.putbacks, 0U);
    }
    {
        const auto r {read_one<T>("0xz", std::ios_base::hex)};
        BOOST_TEST(r.fail && !r.bad);
        BOOST_TEST(r.value == static_cast<T>(0));
        BOOST_TEST_EQ(r.rest, std::string {"z"});
    }
    {
        const auto r {read_one<T>("0x", std::ios_base::hex)};
        BOOST_TEST(r.fail && r.eof);
        BOOST_TEST_EQ(r.rest, std::string {});
    }

    // The prefix is only recognised directly after a single leading zero
    {
        const auto r {read_one<T>("00x1", std::ios_base::hex)};
        BOOST_TEST(!r.fail);
        BOOST_TEST(r.value == static_cast<T>(0));
        BOOST_TEST_EQ(r.rest, std::string {"x1"});
    }
    {
        const auto r {read_one<T>("08", std::ios_base::oct)};
        BOOST_TEST(!r.fail);
        BOOST_TEST(r.value == static_cast<T>(0));
        BOOST_TEST_EQ(r.rest, std::string {"8"});
    }
}

void test_signed_prefixes()
{
    using boost::int128::int128;

    {
        const auto r {read_one<int128>("-5,")};
        BOOST_TEST(!r.fail);
        BOOST_TEST(r.value == int128 {-5});
        BOOST_TEST_EQ(r.rest, std::string {","});
        BOOST_TEST_EQ(r.putbacks, 0U);
    }
    {
        const auto r {read_one<int128>("-x")};
        BOOST_TEST(r.fail && !r.bad);
        BOOST_TEST(r.value == int128 {0});
        BOOST_TEST_EQ(r.rest, std::string {"x"});
    }
    {
        const auto r {read_one<int128>("-")};
        BOOST_TEST(r.fail && r.eof);
        BOOST_TEST_EQ(r.rest, std::string {});
    }
    {
        const auto r {read_one<int128>("-0x1f;", std::ios_base::hex)};
        BOOST_TEST(!r.fail);
        BOOST_TEST(r.value == int128 {-31});
        BOOST_TEST_EQ(r.rest, std::string {";"});
    }
    {
        const auto r {read_one<int128>("0x-1", std::ios_base::hex)};
        BOOST_TEST(r.fail);
        BOOST_TEST_EQ(r.rest, std::string {"-1"});
    }

    // The unsigned type rejects a sign without consuming it
    {
        const auto r {read_one<boost::int128::uint128>("-5")};
        BOOST_TEST(r.fail && !r.bad);
        BOOST_TEST(r.value == boost::int128::uint128 {0U});
        BOOST_TEST_EQ(r.rest, std::string {"-5"});
    }
}

#ifndef BOOST_DECIMAL_DETAIL_INT128_DISABLE_EXCEPTIONS

// Delivers "12" and then throws, like a stream buffer whose source fails
class throwing_buf : public std::streambuf
{
protected:

    auto underflow() -> int_type override
    {
        if (count_ >= 2)
        {
            throw std::runtime_error {"underflow failed"};
        }

        ch_ = count_ == 0 ? '1' : '2';
        ++count_;
        setg(&ch_, &ch_, &ch_ + 1);
        return traits_type::to_int_type(ch_);
    }

private:

    int count_ {};
    char ch_ {};
};

// Like the builtin integer types: the exception sets badbit and is swallowed unless badbit is
// in the exception mask, in which case the original exception is rethrown
template <typename T>
void test_throwing_stream_buffer()
{
    {
        throwing_buf buf;
        std::istream in {&buf};
        T v {static_cast<T>(7)};
        bool threw {false};

        try
        {
            in >> v;
        }
        catch (...)
        {
            threw = true;
        }

        BOOST_TEST(!threw);
        BOOST_TEST(in.bad());
        BOOST_TEST(in.fail());
        BOOST_TEST(v == static_cast<T>(7));
    }
    {
        throwing_buf buf;
        std::istream in {&buf};
        in.exceptions(std::ios_base::badbit);
        T v {static_cast<T>(7)};
        bool rethrown {false};

        try
        {
            in >> v;
        }
        catch (const std::runtime_error&)
        {
            rethrown = true;
        }
        catch (...)
        {
        }

        BOOST_TEST(rethrown);
        BOOST_TEST(in.bad());
        BOOST_TEST(v == static_cast<T>(7));
    }
}

#endif

} // namespace

int main()
{
    test_comma_separated<boost::int128::uint128>();
    test_comma_separated<boost::int128::int128>();

    test_end_of_number<boost::int128::uint128>();
    test_end_of_number<boost::int128::int128>();

    test_skipws<boost::int128::uint128>();
    test_skipws<boost::int128::int128>();

    test_long_digit_runs<boost::int128::uint128>();
    test_long_digit_runs<boost::int128::int128>();

    test_consumed_prefixes<boost::int128::uint128>();
    test_consumed_prefixes<boost::int128::int128>();

    test_signed_prefixes();

    #ifndef BOOST_DECIMAL_DETAIL_INT128_DISABLE_EXCEPTIONS

    test_throwing_stream_buffer<boost::int128::uint128>();
    test_throwing_stream_buffer<boost::int128::int128>();

    #endif

    return boost::report_errors();
}
