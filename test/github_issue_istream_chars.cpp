// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// operator>> takes only the characters of the number from the stream, so that it works on a stream
// that can not put back what it read before, as a pipe, and keeps the skipws flag

#include <boost/decimal.hpp>
#include <boost/core/lightweight_test.hpp>
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstring>
#include <iterator>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>

using namespace boost::decimal;
using namespace boost::decimal::literals;

// Gives the string four characters at a time, and can not put back a character of an earlier block
class block_buffer : public std::streambuf
{
public:
    explicit block_buffer(const std::string& str) : str_ {str} {}

private:
    auto underflow() -> int_type override
    {
        if (pos_ == str_.size())
        {
            return traits_type::eof();
        }
        const auto n {std::min<std::size_t>(sizeof(block_), str_.size() - pos_)};
        std::memcpy(block_, str_.data() + pos_, n);
        pos_ += n;
        setg(block_, block_, block_ + n);
        return traits_type::to_int_type(block_[0]);
    }

    std::string str_;
    std::size_t pos_ {};
    char block_[4] {};
};

// Without a buffer, as std::cin: sungetc works only once after a read, and sputbackc always or never
class unbuffered : public std::streambuf
{
public:
    explicit unbuffered(const std::string& str, const bool takes_back = true) : str_ {str}, takes_back_ {takes_back} {}

private:
    auto underflow() -> int_type override
    {
        return pos_ == str_.size() ? traits_type::eof() : traits_type::to_int_type(str_[pos_]);
    }

    auto uflow() -> int_type override
    {
        const auto c {underflow()};
        can_unget_ = c != traits_type::eof();
        pos_ += can_unget_;
        return c;
    }

    auto pbackfail(const int_type c) -> int_type override
    {
        if (!takes_back_ || pos_ == 0U || (c == traits_type::eof() && !can_unget_))
        {
            return traits_type::eof();
        }
        can_unget_ = false;
        --pos_;
        if (c != traits_type::eof())
        {
            str_[pos_] = traits_type::to_char_type(c);
        }
        return traits_type::to_int_type(str_[pos_]);
    }

    std::string str_;
    std::size_t pos_ {};
    bool takes_back_;
    bool can_unget_ {};
};

template <typename T>
void check_unbuffered(const std::string& str, const T value, const bool fail, const std::string& rest)
{
    unbuffered buffer {str};
    std::istream is {&buffer};
    T read {7};
    is >> read;
    BOOST_TEST_EQ(read, value);
    BOOST_TEST_EQ(is.fail(), fail);
    is.clear();
    BOOST_TEST_EQ(std::string(std::istreambuf_iterator<char>(is), std::istreambuf_iterator<char>()), rest);
}

template <typename T>
void check(const std::string& str, const T value, const std::string& rest)
{
    block_buffer buffer {str};
    std::istream is {&buffer};
    T read {};
    is >> read;
    BOOST_TEST_EQ(read, value);
    BOOST_TEST(!is.fail());
    BOOST_TEST(!is.bad());
    is.clear();
    BOOST_TEST_EQ(std::string(std::istreambuf_iterator<char>(is), std::istreambuf_iterator<char>()), rest);
}

// A failed read gives value and never sets badbit, also when the block takes no character back
template <typename T>
void check_fail(const std::string& str, const T value, const std::string& rest)
{
    block_buffer buffer {str};
    std::istream is {&buffer};
    T read {7};
    is >> read;
    BOOST_TEST_EQ(read, value);
    BOOST_TEST(is.fail());
    BOOST_TEST(!is.bad());
    BOOST_TEST_EQ(is.eof(), rest.empty());
    is.clear();
    BOOST_TEST_EQ(std::string(std::istreambuf_iterator<char>(is), std::istreambuf_iterator<char>()), rest);
}

// The results of num_get, where a field that is not a number as a whole gives zero
template <typename T>
void test_fail()
{
    for (const std::string str : {"", "+", "-", ".", "1.5e+", "1.5e"})
    {
        check_fail(str + "x", T{0}, "x");
    }
    check_fail("1.5e+", T{0}, "");
    check_fail("nax", T{0}, "nax");
    check_fail("-sx", T{0}, "sx");

    // An overflow stores the result, and an underflow is not an error
    check_fail("1e999999", std::numeric_limits<T>::infinity(), "");
    errno = 0;
    check_fail("-1e999999", -std::numeric_limits<T>::infinity(), "");
    BOOST_TEST_EQ(errno, ERANGE);
    check_fail("1" + std::string(7000U, '0') + "e+x", T{0}, "x");
    BOOST_TEST_EQ(errno, EINVAL);
    errno = 0;
    check("1e-999999x", T{0}, "x");
    BOOST_TEST_EQ(errno, 0);
    check("-infinity ", -std::numeric_limits<T>::infinity(), " ");

    // The text after inf goes back, and the stream fails when it can not take it
    std::istringstream in {"infinix"};
    T value {};
    in >> value;
    BOOST_TEST_EQ(value, std::numeric_limits<T>::infinity());
    BOOST_TEST(in.good());
    BOOST_TEST_EQ(static_cast<char>(in.get()), 'i');
    check_fail("  infinix", std::numeric_limits<T>::infinity(), "x");

    check_unbuffered("INFINIx", std::numeric_limits<T>::infinity(), false, "INIx");
    check_unbuffered("Name x", T{0}, true, "Name x");
    check_unbuffered("+snake", T{0}, true, "snake");

    // The characters after a payload are not read, because a block does not take them all back
    for (const std::string str : {"nan(12)", "nan12"})
    {
        block_buffer buffer {str + "(ab)"};
        std::istream is {&buffer};
        is >> value;
        BOOST_TEST(is.good());
        BOOST_TEST_EQ(std::string(std::istreambuf_iterator<char>(is), std::istreambuf_iterator<char>()), "(ab)");
    }

    // A hex significand with too many digits for the parser is not an overflow
    std::istringstream hex {std::string(41U, 'f') + "p0"};
    hex >> std::hexfloat >> value;
    BOOST_TEST_EQ(value, T{0});
    BOOST_TEST(hex.fail());

    // The characters that go back do not change gcount
    std::istringstream counted {"abc infix"};
    char start[4] {};
    counted.read(start, 3);
    counted >> value;
    BOOST_TEST_EQ(counted.gcount(), 3);
}

template <typename T>
void test()
{
    test_fail<T>();

    check("1.5abcdef", T{1.5_DD}, "abcdef");
    check("-25e-1xyz", T{-2.5_DD}, "xyz");
    check("infx", std::numeric_limits<T>::infinity(), "x");
    check("12345,678", T{12345_DD}, ",678");

    // Texts of about the size of the local buffer
    for (std::size_t zeros {122U}; zeros < 134U; ++zeros)
    {
        check(std::string(zeros, '0') + "2.5x", T{2.5_DD}, "x");
    }

    // A list with commas
    block_buffer buffer {"1.25,2.5,-3,4e1"};
    std::istream is {&buffer};
    T value {};
    T sum {};
    char comma {};
    while (is >> value)
    {
        sum += value;
        is >> comma;
    }
    BOOST_TEST_EQ(sum, T{40.75_DD});
    BOOST_TEST(is.eof());
    BOOST_TEST(!is.bad());

    // A space before the number fails with noskipws, as for double
    std::istringstream spaces {" 7"};
    T read {1_DD};
    spaces >> std::noskipws >> read;
    BOOST_TEST(spaces.fail());
    BOOST_TEST_EQ(read, T{0});
    spaces.clear();
    BOOST_TEST_EQ(std::string(std::istreambuf_iterator<char>(spaces), std::istreambuf_iterator<char>()), " 7");

    // The fixed format has no exponent, so the exponent stays in the stream
    block_buffer fixed_buffer {"1e+12345678901234567890"};
    std::istream fixed {&fixed_buffer};
    fixed >> std::fixed >> read;
    BOOST_TEST_EQ(read, T{1_DD});
    BOOST_TEST(fixed.good());
    BOOST_TEST_EQ(std::string(std::istreambuf_iterator<char>(fixed), std::istreambuf_iterator<char>()), "e+12345678901234567890");

    // A wide stream
    std::wistringstream wide {L" 2.5e1x"};
    wide >> read;
    BOOST_TEST_EQ(read, T{25_DD});
    BOOST_TEST_EQ(static_cast<char>(wide.get()), 'x');
}

#ifndef BOOST_DECIMAL_DISABLE_EXCEPTIONS

// Gives one character, and then throws
class throwing_buffer : public std::streambuf
{
private:
    auto underflow() -> int_type override
    {
        if (done_)
        {
            throw std::runtime_error("No more characters");
        }
        done_ = true;
        setg(&ch_, &ch_, &ch_ + 1);
        return traits_type::to_int_type(ch_);
    }

    char ch_ {'1'};
    bool done_ {false};
};

// An exception of the stream buffer sets badbit, and leaves operator>> only with badbit in the mask
void test_buffer_exception()
{
    throwing_buffer quiet_buffer;
    std::istream quiet {&quiet_buffer};
    decimal64_t value {7};
    quiet >> value;
    BOOST_TEST(quiet.bad());
    BOOST_TEST_EQ(value, decimal64_t{7});

    throwing_buffer loud_buffer;
    std::istream loud {&loud_buffer};
    loud.exceptions(std::ios_base::badbit);
    BOOST_TEST_THROWS(loud >> value, std::runtime_error);
    BOOST_TEST(loud.bad());
}

// The locale of libstdc++ reads the grouping for its cache, so the test turns the exception on later
static bool fail_grouping {};

// A grouping that throws sets badbit as an exception of the stream buffer
class throwing_grouping : public std::numpunct<char>
{
private:
    auto do_grouping() const -> std::string override
    {
        if (fail_grouping)
        {
            throw std::runtime_error("No grouping");
        }
        return "\3";
    }
};

void test_facet_exception()
{
    std::istringstream in {"1,234"};
    in.imbue(std::locale(std::locale::classic(), new throwing_grouping));
    decimal64_t value {7};
    fail_grouping = true;
    in >> value;
    fail_grouping = false;
    BOOST_TEST(in.bad());
    BOOST_TEST_EQ(value, decimal64_t{7});
}

// The value is in place before an exception for eofbit
void test_eof_exception()
{
    std::istringstream in {"1.5"};
    in.exceptions(std::ios_base::eofbit);
    decimal64_t value {7};
    BOOST_TEST_THROWS(in >> value, std::ios_base::failure);
    BOOST_TEST_EQ(value, (decimal64_t{15, -1}));
}

#endif

// A locale with ',' as the point and '.' between groups of three digits
class point_comma : public std::numpunct<char>
{
private:
    auto do_decimal_point() const -> char override { return ','; }
    auto do_thousands_sep() const -> char override { return '.'; }
    auto do_grouping() const -> std::string override { return "\3"; }
};

// A '.' that is not between two digits is not the point of that locale, and stays in the stream
void test_separator_as_point()
{
    std::istringstream in {"1.e2 1.234,5"};
    in.imbue(std::locale(std::locale::classic(), new point_comma));
    decimal64_t value {7};
    in >> value;
    BOOST_TEST_EQ(value, decimal64_t{1});
    BOOST_TEST(in.good());
    std::string rest;
    in >> rest >> value;
    BOOST_TEST_EQ(rest, ".e2");
    BOOST_TEST_EQ(value, (decimal64_t{12345, -1}));
    BOOST_TEST(in.eof());
    BOOST_TEST(!in.fail());
}

// The end of the stream is not reached when the last separator goes back
void test_separator_at_end()
{
    std::istringstream in {"1."};
    in.imbue(std::locale(std::locale::classic(), new point_comma));
    decimal64_t value {7};
    in >> value;
    BOOST_TEST_EQ(value, decimal64_t{1});
    BOOST_TEST(in.good());
    BOOST_TEST_EQ(in.get(), '.');

    // A buffer that does not take the separator back stays at the end
    unbuffered buffer {"1.", false};
    std::istream forward {&buffer};
    forward.imbue(in.getloc());
    forward >> value;
    BOOST_TEST_EQ(value, decimal64_t{1});
    BOOST_TEST(forward.fail());
    BOOST_TEST(forward.eof());
}

// The end of the stream becomes a digit in to_char_type
struct digit_eof : public std::char_traits<char>
{
    static constexpr auto eof() noexcept -> int_type { return 256 + '7'; }
    static constexpr auto not_eof(const int_type c) noexcept -> int_type { return c == eof() ? 0 : c; }
};

void test_digit_eof()
{
    std::basic_istringstream<char, digit_eof> in {std::basic_string<char, digit_eof>("12")};
    decimal64_t value {7};
    in >> value;
    BOOST_TEST_EQ(value, decimal64_t{12});
    BOOST_TEST(in.eof());
    BOOST_TEST(!in.fail());
}

// Widens a letter to another one, which narrow does not reverse
class other_letter : public std::ctype<char>
{
private:
    auto do_widen(const char c) const -> char override { return c == 'i' ? 'j' : c; }
    auto do_widen(const char* first, const char* last, char* out) const -> const char* override
    {
        std::transform(first, last, out, [this](const char c) { return do_widen(c); });
        return last;
    }
};

// The characters that go back are the ones of the stream, also if the buffer is writable
template <typename Stream>
void test_same_characters()
{
    Stream in {"infiX"};
    in.imbue(std::locale(std::locale::classic(), new other_letter));
    decimal64_t value {7};
    in >> value;
    BOOST_TEST_EQ(value, std::numeric_limits<decimal64_t>::infinity());
    BOOST_TEST(in.good());
    BOOST_TEST_EQ(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()), "iX");
}

// The digits 1 and 2 change places in the stream
class swapped_digits : public std::ctype<wchar_t>
{
private:
    static auto swap(const wchar_t c) -> wchar_t { return c == L'1' ? L'2' : c == L'2' ? L'1' : c; }
    auto do_narrow(const wchar_t c, const char other) const -> char override { return std::ctype<wchar_t>::do_narrow(swap(c), other); }
    auto do_widen(const char c) const -> wchar_t override { return swap(std::ctype<wchar_t>::do_widen(c)); }
    auto do_widen(const char* first, const char* last, wchar_t* out) const -> const char* override
    {
        std::transform(first, last, out, [this](const char c) { return do_widen(c); });
        return last;
    }
};

void test_swapped_digits()
{
    std::wistringstream in {L"213"};
    in.imbue(std::locale(std::locale::classic(), new swapped_digits));
    decimal64_t value {7};
    in >> value;
    BOOST_TEST_EQ(value, decimal64_t{123});
}

// A separator after a hex letter is not where num_put puts it
void test_separator_after_hex_letter()
{
    std::istringstream in {"1a2.345"};
    in.imbue(std::locale(std::locale::classic(), new point_comma));
    decimal64_t value {7};
    in >> std::hexfloat >> value;
    BOOST_TEST(in.fail());
    BOOST_TEST(in.eof());
}

// A digit as the point
class digit_point : public std::numpunct<char>
{
private:
    auto do_decimal_point() const -> char override { return '9'; }
};

void test_digit_point()
{
    std::istringstream in {"1295"};
    in.imbue(std::locale(std::locale::classic(), new digit_point));
    decimal64_t value {7};
    in >> value;
    BOOST_TEST_EQ(value, (decimal64_t{125, -1}));
    BOOST_TEST(!in.fail());
}

// Narrows a fullwidth digit to the ASCII digit, as some code pages do
class best_fit : public std::ctype<wchar_t>
{
private:
    auto do_narrow(const wchar_t c, const char other) const -> char override
    {
        return c == static_cast<wchar_t>(0xFF11) ? '1' : std::ctype<wchar_t>::do_narrow(c, other);
    }
};

void test_fullwidth_digit()
{
    std::wistringstream in {std::wstring(1U, static_cast<wchar_t>(0xFF11))};
    in.imbue(std::locale(std::locale::classic(), new best_fit));
    decimal64_t value {7};
    in >> value;
    BOOST_TEST_EQ(value, decimal64_t{0});
    BOOST_TEST(in.fail());
}

// Widens the digits to themselves, but does not narrow the 7
class no_seven : public std::ctype<wchar_t>
{
private:
    auto do_narrow(const wchar_t c, const char other) const -> char override { return c == L'7' ? other : std::ctype<wchar_t>::do_narrow(c, other); }
};

void test_digit_without_narrow()
{
    std::wistringstream in {L"17!"};
    in.imbue(std::locale(std::locale::classic(), new no_seven));
    decimal64_t value {42};
    in >> value;
    BOOST_TEST_EQ(value, decimal64_t{1});
    BOOST_TEST(in.get() == L'7');
}

// A wide stream reads the punctuation of its own character type, as operator<< writes it
class wide_point_comma : public std::numpunct<wchar_t>
{
private:
    auto do_decimal_point() const -> wchar_t override { return L','; }
    auto do_thousands_sep() const -> wchar_t override { return L'.'; }
    auto do_grouping() const -> std::string override { return "\3"; }
};

void test_wide_punctuation()
{
    std::wstringstream wide;
    wide.imbue(std::locale(std::locale::classic(), new wide_point_comma));
    wide << decimal64_t{12345, -1};
    BOOST_TEST(wide.str() == L"1.234,5");
    decimal64_t value {7};
    wide >> value;
    BOOST_TEST_EQ(value, (decimal64_t{12345, -1}));
    BOOST_TEST(!wide.fail());
}

// A space as the separator, and ',' as the point
template <typename charT>
class space_separator : public std::numpunct<charT>
{
private:
    auto do_decimal_point() const -> charT override { return static_cast<charT>(','); }
    auto do_thousands_sep() const -> charT override { return sizeof(charT) == 1U ? static_cast<charT>(' ') : static_cast<charT>(0x202F); }
    auto do_grouping() const -> std::string override { return "\3"; }
};

template <typename charT>
void test_space_separator()
{
    std::basic_stringstream<charT> stream;
    stream.imbue(std::locale(std::locale::classic(), new space_separator<charT>));
    stream.precision(10);
    stream << decimal64_t{12345675, -1};
    BOOST_TEST_EQ(stream.str().size(), 11U);
    decimal64_t value {7};
    stream >> value;
    BOOST_TEST_EQ(value, (decimal64_t{12345675, -1}));
    BOOST_TEST(stream.eof());
    BOOST_TEST(!stream.fail());
}

// The grouping check finds a list, and a space before other text is not a separator
void test_space_list()
{
    std::istringstream in {"1 234 x 1 2"};
    in.imbue(std::locale(std::locale::classic(), new space_separator<char>));
    decimal64_t value {7};
    in >> value;
    BOOST_TEST_EQ(value, decimal64_t{1234});
    BOOST_TEST(in.good());
    BOOST_TEST_EQ(in.get(), ' ');
    BOOST_TEST_EQ(in.get(), 'x');
    in >> value;
    BOOST_TEST_EQ(value, decimal64_t{12});
    BOOST_TEST(in.fail());
}

// A grouping of CHAR_MAX, 0 or less has no separators, so a ',' ends the number as in num_get
class no_grouping : public std::numpunct<char>
{
public:
    explicit no_grouping(const char size) : size_ {size} {}

private:
    auto do_grouping() const -> std::string override { return std::string(1, size_); }

    char size_;
};

void test_no_grouping(const char size)
{
    std::istringstream in {"1,234"};
    in.imbue(std::locale(std::locale::classic(), new no_grouping(size)));
    decimal64_t value {7};
    in >> value;
    BOOST_TEST_EQ(value, decimal64_t{1});
    BOOST_TEST(in.good());
    std::string rest;
    in >> rest;
    BOOST_TEST_EQ(rest, ",234");
}

int main()
{
    #ifndef BOOST_DECIMAL_DISABLE_EXCEPTIONS
    test_buffer_exception();
    test_facet_exception();
    test_eof_exception();
    #endif
    test_separator_as_point();
    test_wide_punctuation();
    test_space_separator<char>();
    test_space_separator<wchar_t>();
    test_space_list();
    test_no_grouping(CHAR_MAX);
    test_no_grouping('\0');
    test_no_grouping(static_cast<char>(-1));
    test_separator_at_end();
    test_separator_after_hex_letter();
    test_digit_point();
    test_fullwidth_digit();
    test_digit_without_narrow();
    test_digit_eof();
    test_swapped_digits();
    test_same_characters<std::stringstream>();
    test_same_characters<std::istringstream>();

    test<decimal32_t>();
    test<decimal64_t>();
    test<decimal128_t>();
    test<decimal_fast32_t>();
    test<decimal_fast64_t>();
    test<decimal_fast128_t>();

    return boost::report_errors();
}
