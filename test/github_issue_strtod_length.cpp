// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// strtod and wcstod read only the characters that can belong to the number, so that a loop with
// endptr over a long text does not copy the rest of the text for each number

#include <boost/decimal.hpp>
#include <boost/core/lightweight_test.hpp>
#include <cstdlib>
#include <cerrno>
#include <climits>
#include <locale>
#include <new>
#include <string>

using namespace boost::decimal;
using namespace boost::decimal::literals;

static std::size_t allocations {};
static bool fail_nothrow {};

// Both array new forms use malloc, so that delete[] can free either, and a failure ends the test
void* operator new[](std::size_t size)
{
    void* p {std::malloc(size)};
    if (p == nullptr)
    {
        std::abort();
    }
    return p;
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    ++allocations;
    return fail_nothrow ? nullptr : std::malloc(size);
}

void operator delete[](void* p) noexcept
{
    std::free(p);
}

void operator delete[](void* p, std::size_t) noexcept
{
    std::free(p);
}

template <typename T>
void test_text()
{
    std::string text;
    for (int i {}; i < 1000; ++i)
    {
        text += "1.5 -2.5e1 ";
    }
    const std::wstring wtext (text.begin(), text.end());

    allocations = 0U;
    T sum {};
    const char* p {text.c_str()};
    for (char* end {};; p = end)
    {
        const auto value {strtod<T>(p, &end)};
        if (end == p)
        {
            break;
        }
        sum += value;
    }
    BOOST_TEST_EQ(sum, T{-23500});
    BOOST_TEST_EQ(p - text.c_str(), static_cast<std::ptrdiff_t>(text.size() - 1U));

    sum = T{};
    const wchar_t* wp {wtext.c_str()};
    for (wchar_t* end {};; wp = end)
    {
        const auto value {wcstod<T>(wp, &end)};
        if (end == wp)
        {
            break;
        }
        sum += value;
    }
    BOOST_TEST_EQ(sum, T{-23500});
    BOOST_TEST_EQ(wp - wtext.c_str(), static_cast<std::ptrdiff_t>(wtext.size() - 1U));
    BOOST_TEST_EQ(allocations, 0U);
}

// The scan of a number ends at the next sign or point, so adjacent values need no heap buffer
template <typename T>
void test_adjacent()
{
    std::string text;
    for (int i {}; i < 1000; ++i)
    {
        text += "-1+2.5.5";
    }
    const std::wstring wtext (text.begin(), text.end());

    allocations = 0U;
    T sum {};
    const char* p {text.c_str()};
    for (char* end {};; p = end)
    {
        const auto value {strtod<T>(p, &end)};
        if (end == p)
        {
            break;
        }
        sum += value;
    }
    BOOST_TEST_EQ(sum, T{2000});
    BOOST_TEST_EQ(p - text.c_str(), static_cast<std::ptrdiff_t>(text.size()));

    sum = T{};
    const wchar_t* wp {wtext.c_str()};
    for (wchar_t* end {};; wp = end)
    {
        const auto value {wcstod<T>(wp, &end)};
        if (end == wp)
        {
            break;
        }
        sum += value;
    }
    BOOST_TEST_EQ(sum, T{2000});
    BOOST_TEST_EQ(wp - wtext.c_str(), static_cast<std::ptrdiff_t>(wtext.size()));
    BOOST_TEST_EQ(allocations, 0U);
}

// A number longer than the stack buffer still reads
template <typename T>
void test_long(const char* separator)
{
    std::string text {"1"};
    for (int i {}; i < 600; ++i)
    {
        text += separator;
    }
    text += "e-1800 2";
    const std::wstring wtext (text.begin(), text.end());

    char* end {};
    BOOST_TEST_EQ(strtod<T>(text.c_str(), &end), T{1});
    BOOST_TEST_EQ(end - text.c_str(), static_cast<std::ptrdiff_t>(text.size() - 2U));

    wchar_t* wend {};
    BOOST_TEST_EQ(wcstod<T>(wtext.c_str(), &wend), T{1});
    BOOST_TEST_EQ(wend - wtext.c_str(), static_cast<std::ptrdiff_t>(wtext.size() - 2U));
}

// Without memory for a long number, the functions read nothing, as C says for no conversion
template <typename T>
void test_no_memory()
{
    std::wstring text (1500U, L'1');
    wchar_t* end {&text[1]};
    fail_nothrow = true;
    errno = 0;
    const auto value {wcstod<T>(text.c_str(), &end)};
    fail_nothrow = false;
    BOOST_TEST(isnan(value));
    BOOST_TEST_EQ(errno, ENOMEM);
    BOOST_TEST(end == text.c_str());

    char first {'1'};
    char* narrow_end {&first};
    errno = 0;
    BOOST_TEST(isnan(strtod<T>(nullptr, &narrow_end)));
    BOOST_TEST_EQ(errno, EINVAL);
    BOOST_TEST(narrow_end == nullptr);
    end = &text[0];
    BOOST_TEST(isnan(wcstod<T>(nullptr, &end)));
    BOOST_TEST(end == nullptr);
}

// A locale with ',' as the point and '.' between groups of three digits
class point_comma : public std::numpunct<char>
{
private:
    auto do_decimal_point() const -> char override { return ','; }
    auto do_thousands_sep() const -> char override { return '.'; }
    auto do_grouping() const -> std::string override { return "\3"; }
};

template <typename T>
void test()
{
    test_text<T>();
    test_adjacent<T>();
    test_long<T>("000");
    #ifndef BOOST_DECIMAL_FAST_MATH
    test_no_memory<T>();
    #endif

    std::locale::global(std::locale(std::locale::classic(), new point_comma));
    test_long<T>(".000");
    BOOST_TEST_EQ(strtod<T>("1,5", nullptr), 1.5_DF);
    std::locale::global(std::locale::classic());

    BOOST_TEST_EQ(strtod<T>("2.5", nullptr), 2.5_DF);
}

// A '.' that is not between two digits is not the point of that locale, and ends the number
void test_separator_as_point()
{
    std::locale::global(std::locale(std::locale::classic(), new point_comma));

    char* end {};
    const char* str {"1.e2"};
    BOOST_TEST_EQ(strtod64(str, &end), decimal64_t{1});
    BOOST_TEST_EQ(end - str, 1);

    str = "1.234,5.6";
    BOOST_TEST_EQ(strtod64(str, &end), (decimal64_t{12345, -1}));
    BOOST_TEST_EQ(end - str, 7);

    str = "-.5";
    static_cast<void>(strtod64(str, &end));
    BOOST_TEST_EQ(end - str, 0);

    #ifndef BOOST_DECIMAL_FAST_MATH
    // Only a locale with another point or a separator needs the buffer for a long number
    const std::string text (1500U, '1');
    fail_nothrow = true;
    errno = 0;
    const auto value {strtod64(text.c_str(), &end)};
    fail_nothrow = false;
    BOOST_TEST(isnan(value));
    BOOST_TEST_EQ(errno, ENOMEM);
    BOOST_TEST(end == text.c_str());
    #endif

    // A wide character that is not a char is not a digit
    wchar_t* wide_end {};
    const wchar_t* wide {L"1.234.\u0135"};
    BOOST_TEST_EQ(wcstod64(wide, &wide_end), decimal64_t{1234});
    BOOST_TEST_EQ(wide_end - wide, 5);

    std::locale::global(std::locale::classic());
}

// A locale with a space between groups of three digits
class space_separator : public std::numpunct<char>
{
private:
    auto do_thousands_sep() const -> char override { return ' '; }
    auto do_grouping() const -> std::string override { return "\3"; }
};

// A space ends the number, so that a list does not read as one number
void test_space_separator()
{
    std::locale::global(std::locale(std::locale::classic(), new space_separator));

    char* end {};
    const char* str {"1 234"};
    BOOST_TEST_EQ(strtod64(str, &end), decimal64_t{1});
    BOOST_TEST_EQ(end - str, 1);

    wchar_t* wide_end {};
    const wchar_t* wide {L"1 234"};
    BOOST_TEST_EQ(wcstod64(wide, &wide_end), decimal64_t{1});
    BOOST_TEST_EQ(wide_end - wide, 1);

    std::locale::global(std::locale::classic());
}

// A locale with ',' as the point and 0xA0 between groups of three digits, as fr_FR.ISO-8859-1
class high_separator : public std::numpunct<char>
{
private:
    auto do_decimal_point() const -> char override { return ','; }
    auto do_thousands_sep() const -> char override { return '\xA0'; }
    auto do_grouping() const -> std::string override { return "\3"; }
};

// A separator above 0x7F does not end the number
void test_high_separator()
{
    std::locale::global(std::locale(std::locale::classic(), new high_separator));

    char* end {};
    const char* str {"1\xA0" "234\xA0" "567,5"};
    BOOST_TEST_EQ(strtod64(str, &end), (decimal64_t{12345675, -1}));
    BOOST_TEST_EQ(end - str, 11);

    wchar_t* wide_end {};
    const wchar_t* wide {L"1\u00A0" L"234,5"};
    BOOST_TEST_EQ(wcstod64(wide, &wide_end), (decimal64_t{12345, -1}));
    BOOST_TEST_EQ(wide_end - wide, 7);

    std::locale::global(std::locale::classic());
}

// A locale with ',' between groups of CHAR_MAX digits, which is no grouping
class no_grouping : public std::numpunct<char>
{
private:
    auto do_grouping() const -> std::string override { return std::string(1, CHAR_MAX); }
};

void test_grouping_char_max()
{
    std::locale::global(std::locale(std::locale::classic(), new no_grouping));

    char* end {};
    const char* str {"1,234"};
    BOOST_TEST_EQ(strtod64(str, &end), decimal64_t{1});
    BOOST_TEST_EQ(end - str, 1);

    std::locale::global(std::locale::classic());
}

class same_punctuation : public std::numpunct<char>
{
private:
    auto do_thousands_sep() const -> char override { return '.'; }
    auto do_grouping() const -> std::string override { return "\3"; }
};

// A character that is the point and the separator is read as the point
void test_same_punctuation()
{
    std::locale::global(std::locale(std::locale::classic(), new same_punctuation));

    char* end {};
    const char* str {"1.5.5"};
    BOOST_TEST_EQ(strtod64(str, &end), (decimal64_t{15, -1}));
    BOOST_TEST_EQ(end - str, 3);

    std::locale::global(std::locale::classic());
}

int main()
{
    test_same_punctuation();
    test_separator_as_point();
    test_grouping_char_max();
    test_space_separator();
    test_high_separator();

    test<decimal32_t>();
    test<decimal64_t>();
    test<decimal128_t>();
    test<decimal_fast32_t>();
    test<decimal_fast64_t>();
    test<decimal_fast128_t>();

    return boost::report_errors();
}
