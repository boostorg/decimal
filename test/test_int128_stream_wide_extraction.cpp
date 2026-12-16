// Copyright 2026 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// A wide character that does not narrow to char losslessly is never part of a number. Before the
// fix operator>> cast each wchar_t to char, so a letter whose low byte is an ASCII digit, sign or
// hex digit was read as that character. This copy of operator>> does not set failbit for text that
// is not a number, so the checks here are on the value and on what stays in the stream.

#include <boost/decimal/detail/int128.hpp>
#include <boost/core/lightweight_test.hpp>
#include <ios>
#include <sstream>
#include <string>

namespace {

// Low bytes of the three letters are 0x31 0x32 0x33 ('1' '2' '3')
std::wstring cyrillic_letters()
{
    return std::wstring {static_cast<wchar_t>(0x0431), static_cast<wchar_t>(0x0432), static_cast<wchar_t>(0x0433)};
}

template <typename T>
void test_wide_extraction()
{
    // Three letters, no digit: nothing is read
    {
        const auto letters {cyrillic_letters()};
        std::wistringstream in {letters};
        T v {static_cast<T>(7)};
        in >> v;
        BOOST_TEST(!(v == static_cast<T>(123)));

        in.clear();
        std::wstring rest;
        in >> rest;
        BOOST_TEST(rest == letters);
    }

    // The number ends at the first character that is not a digit: "12" then U+0433
    {
        const std::wstring mixed {L'1', L'2', static_cast<wchar_t>(0x0433)};
        std::wistringstream in {mixed};
        T v {static_cast<T>(7)};
        in >> v;
        BOOST_TEST(!in.fail());
        BOOST_TEST(v == static_cast<T>(12));

        std::wstring rest;
        in >> rest;
        BOOST_TEST(rest == std::wstring {static_cast<wchar_t>(0x0433)});
    }

    // Low bytes 0x41 0x42 are hex digits 'A' 'B'
    {
        const std::wstring letters {static_cast<wchar_t>(0x0141), static_cast<wchar_t>(0x0142)};
        std::wistringstream in {letters};
        in.flags(std::ios_base::hex);
        T v {static_cast<T>(7)};
        in >> v;
        BOOST_TEST(!(v == static_cast<T>(0xAB)));

        in.clear();
        std::wstring rest;
        in >> rest;
        BOOST_TEST(rest == letters);
    }

    // Plain wide text still works, in every base
    {
        std::wistringstream in {L"123 456"};
        T a {};
        T b {};
        in >> a >> b;
        BOOST_TEST(!in.fail());
        BOOST_TEST(a == static_cast<T>(123));
        BOOST_TEST(b == static_cast<T>(456));
    }
    {
        std::wistringstream in {L"0xFf"};
        in.flags(std::ios_base::hex);
        T v {};
        in >> v;
        BOOST_TEST(!in.fail());
        BOOST_TEST(v == static_cast<T>(255));
    }
    {
        std::wistringstream in {L"777"};
        in.flags(std::ios_base::oct);
        T v {};
        in >> v;
        BOOST_TEST(!in.fail());
        BOOST_TEST(v == static_cast<T>(511));
    }
}

// Low bytes of U+4E2D U+4E35 are '-' and '5'
void test_wide_sign()
{
    using boost::int128::int128;

    {
        const std::wstring cjk {static_cast<wchar_t>(0x4E2D), static_cast<wchar_t>(0x4E35)};
        std::wistringstream in {cjk};
        int128 v {7};
        in >> v;
        BOOST_TEST(!(v == int128 {-5}));

        in.clear();
        std::wstring rest;
        in >> rest;
        BOOST_TEST(rest == cjk);
    }
    {
        std::wistringstream in {L"-77"};
        int128 v {};
        in >> v;
        BOOST_TEST(!in.fail());
        BOOST_TEST(v == int128 {-77});
    }
}

} // namespace

int main()
{
    test_wide_extraction<boost::int128::uint128>();
    test_wide_extraction<boost::int128::int128>();
    test_wide_sign();

    return boost::report_errors();
}
