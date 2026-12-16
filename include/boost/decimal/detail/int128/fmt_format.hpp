// Copyright 2025 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_INT128_FMT_FORMAT_HPP
#define BOOST_DECIMAL_DETAIL_INT128_FMT_FORMAT_HPP

#if __has_include(<fmt/base.h>) && __has_include(<fmt/format.h>)

#include <boost/decimal/detail/int128/detail/config.hpp>
#include <boost/decimal/detail/int128/detail/mini_to_chars.hpp>
#include <boost/decimal/detail/int128/int128.hpp>
#include <climits>
#include <cstring>
#include <cstdlib>
#include <limits>
#include <locale>
#include <string>
#include <tuple>
#include <type_traits>

#ifdef __GNUC__
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Wconversion"
#  pragma GCC diagnostic ignored "-Wsign-conversion"
#  pragma GCC diagnostic ignored "-Wfloat-equal"
#endif

#include <fmt/base.h>
#include <fmt/format.h>

#ifdef __GNUC__
#  pragma GCC diagnostic pop
#endif

#define BOOST_DECIMAL_DETAIL_INT128_HAS_FMT_FORMAT

namespace boost {
namespace int128 {
namespace fmt_detail {

enum class sign_option
{
    plus,
    negative,
    space
};

enum class alignment
{
    none,
    left,   // <
    right,  // >
    center  // ^
};

// Everything the parser learns from one replacement field
struct format_spec
{
    int base {10};
    int padding_digits {0};     // A literal width
    int width_arg_id {-1};      // The argument that holds the width, or -1
    sign_option sign {sign_option::negative};
    bool is_upper {false};
    bool prefix {false};
    bool zero_pad {false};
    bool localized {false};     // The L option
    bool as_char {false};       // The c presentation type
    char fill_char {' '};
    alignment align {alignment::none};
};

// Reads the decimal digits at it into value and returns the position after them.
// A number that does not fit in an int is an error, so the accumulation never overflows.
template <typename Iterator>
constexpr Iterator parse_bounded_number(Iterator it, const Iterator end, int& value, const char* message)
{
    while (it != end && *it >= '0' && *it <= '9')
    {
        const auto digit {static_cast<int>(*it - '0')};
        if (value > (INT_MAX - digit) / 10)
        {
            BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(fmt::format_error(message));
        }
        else
        {
            value = value * 10 + digit;
        }
        ++it;
    }

    return it;
}

// Parses [[fill]align][sign][#][0][width][L][type] into spec and returns the end of the field.
// The width is a number, or an argument reference: {} or {n}.
template <typename ParseContext>
constexpr auto parse_impl(ParseContext& ctx, format_spec& spec)
{
    auto it {ctx.begin()};

    // Parse fill and alignment: [[fill]align]
    // Alignment characters are: < (left), > (right), ^ (center)
    if (it != ctx.end())
    {
        // Check if we have [fill]align (fill char followed by alignment)
        auto next = it;
        ++next;
        if (next != ctx.end() && (*next == '<' || *next == '>' || *next == '^'))
        {
            spec.fill_char = *it;
            it = next;
            switch (*it)
            {
                case '<':
                    spec.align = alignment::left;
                    break;
                case '>':
                    spec.align = alignment::right;
                    break;
                case '^':
                    spec.align = alignment::center;
                    break;
                default:                        // LCOV_EXCL_LINE
                    BOOST_DECIMAL_DETAIL_INT128_UNREACHABLE;   // LCOV_EXCL_LINE
            }
            ++it;
        }
        // Check if we just have align (no fill char)
        else if (*it == '<' || *it == '>' || *it == '^')
        {
            switch (*it)
            {
                case '<':
                    spec.align = alignment::left;
                    break;
                case '>':
                    spec.align = alignment::right;
                    break;
                case '^':
                    spec.align = alignment::center;
                    break;
                default:                        // LCOV_EXCL_LINE
                    BOOST_DECIMAL_DETAIL_INT128_UNREACHABLE;   // LCOV_EXCL_LINE
            }
            ++it;
        }
    }

    // Handle sign or space
    if (it != ctx.end())
    {
        switch (*it) {
            case ' ':
                spec.sign = sign_option::space;
                ++it;
                break;
            case '+':
                spec.sign = sign_option::plus;
                ++it;
                break;
            case '-':
                spec.sign = sign_option::negative;
                ++it;
                break;
            default:
                break;
        }
    }

    // Alternate form option
    if (it != ctx.end() && *it == '#')
    {
        spec.prefix = true;
        ++it;
    }

    // Zero-pad flag (std::format places '0' before the width)
    if (it != ctx.end() && *it == '0')
    {
        spec.zero_pad = true;
        ++it;
    }

    // Parse the width. Any width that fits in an int is accepted; a larger one is an error.
    if (it != ctx.end() && *it == '{')
    {
        // The width comes from an argument, which is resolved when the value is formatted
        ++it;
        int arg_id {0};
        if (it != ctx.end() && *it == '}')
        {
            arg_id = static_cast<int>(ctx.next_arg_id());
        }
        else if (it != ctx.end() && *it >= '0' && *it <= '9')
        {
            // An index is 0 or starts with a nonzero digit
            if (*it == '0')
            {
                ++it;
            }
            else
            {
                it = parse_bounded_number(it, ctx.end(), arg_id, "Argument index is too large");
            }

            ctx.check_arg_id(arg_id);
        }
        else
        {
            BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(fmt::format_error("Expected an argument index or '}' in the width"));
        }

        if (it != ctx.end() && *it == '}')
        {
            spec.width_arg_id = arg_id;
            ++it;

            // At compile time this checks that the argument can be an integer; at run time it does nothing
            ctx.check_dynamic_spec(arg_id);
        }
        else
        {
            BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(fmt::format_error("Expected '}' after the width argument"));
        }
    }
    else
    {
        it = parse_bounded_number(it, ctx.end(), spec.padding_digits, "Width is too large");
    }

    // Locale specific form
    if (it != ctx.end() && *it == 'L')
    {
        spec.localized = true;
        ++it;
    }

    // Integer presentation
    if (it != ctx.end() && *it != '}')
    {
        switch (*it++)
        {
            case 'b':
                spec.base = 2;
                break;
            case 'B':
                spec.base = 2;
                spec.is_upper = true;
                break;

            case 'o':
                spec.base = 8;
                break;

            case 'd':
                spec.base = 10;
                break;

            case 'x':
                spec.base = 16;
                break;
            case 'X':
                spec.base = 16;
                spec.is_upper = true;
                break;

            case 'c':
                spec.as_char = true;
                break;

            default:                                                                                // LCOV_EXCL_LINE
                BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(std::logic_error("Unsupported format specifier"));    // LCOV_EXCL_LINE
        }
    }

    // A character has no sign, prefix or zero fill: those options are accepted and ignored
    if (spec.as_char)
    {
        spec.zero_pad = false;
    }

    // Verify we're at the closing brace
    if (it != ctx.end() && *it != '}')
    {
        BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(std::logic_error("Expected '}' in format string")); // LCOV_EXCL_LINE
    }

    return it;
}

// Takes the width from a format argument. Only the standard integer types hold a width, and the value
// must be non-negative and no larger than INT_MAX. Anything else gives -1.
struct width_visitor
{
    int operator()(const int value) const
    {
        return check(value >= 0, static_cast<unsigned long long>(value));
    }

    int operator()(const long long value) const
    {
        return check(value >= 0, static_cast<unsigned long long>(value));
    }

    int operator()(const unsigned value) const
    {
        return check(true, static_cast<unsigned long long>(value));
    }

    int operator()(const unsigned long long value) const
    {
        return check(true, value);
    }

    // Every other argument type is not a width
    template <typename U>
    int operator()(const U&) const
    {
        return -1;
    }

private:

    static int check(const bool non_negative, const unsigned long long value)
    {
        return non_negative && value <= static_cast<unsigned long long>(INT_MAX) ? static_cast<int>(value) : -1;
    }
};

template <typename FormatContext>
std::size_t dynamic_width(FormatContext& ctx, const int arg_id)
{
    const auto width = ctx.arg(arg_id).visit(width_visitor{});

    if (width < 0)
    {
        BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(fmt::format_error("The width argument must be a non-negative standard integer no larger than INT_MAX"));
    }

    return width < 0 ? std::size_t{0} : static_cast<std::size_t>(width);
}

// Inserts the separator of the locale between the digit groups of s (the digits only, no sign or prefix).
// The last group size repeats; a size of zero or less, or CHAR_MAX, ends the grouping.
inline void group_digits(std::string& s, const std::locale& loc)
{
    const auto& facet = std::use_facet<std::numpunct<char>>(loc);
    const auto grouping {facet.grouping()};
    const auto separator {facet.thousands_sep()};

    std::string result;
    std::size_t group_index {0};
    auto remaining {s.size()};

    while (remaining != 0U)
    {
        std::size_t group_size {0};
        if (!grouping.empty())
        {
            const auto index {group_index < grouping.size() ? group_index : grouping.size() - 1U};
            const auto size_value {static_cast<int>(grouping[index])};
            if (size_value > 0 && size_value != CHAR_MAX)
            {
                group_size = static_cast<std::size_t>(size_value);
            }
        }

        // No more groups: the remaining digits stay together
        if (group_size == 0U || group_size >= remaining)
        {
            result.insert(0, s, 0, remaining);
            break;
        }

        result.insert(0, s, remaining - group_size, group_size);
        result.insert(result.begin(), separator);
        remaining -= group_size;
        ++group_index;
    }

    s = result;
}

// Converts a value to the character it names. A value outside the range of char is an error.
template <typename T>
char integer_to_char(const T v)
{
    bool in_range {v <= T{static_cast<int>((std::numeric_limits<char>::max)())}};

    BOOST_DECIMAL_DETAIL_INT128_IF_CONSTEXPR (std::is_same<T, boost::int128::int128>::value)
    {
        in_range = in_range && v >= T{static_cast<int>((std::numeric_limits<char>::min)())};
    }

    char result {};
    if (in_range)
    {
        result = static_cast<char>(static_cast<int>(v));
    }
    else
    {
        BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(fmt::format_error("The value is not representable as a character"));
    }

    return result;
}

template <typename T>
struct is_library_type_impl
{
    static constexpr bool value {std::is_same<T, boost::int128::uint128>::value || std::is_same<T, boost::int128::int128>::value};
};

template <typename T>
static constexpr bool is_library_type_v = is_library_type_impl<T>::value;

template <typename T>
struct formatter
{
    format_spec spec;

    constexpr formatter() : spec{}
    {}

    constexpr auto parse(fmt::format_parse_context& ctx) -> decltype(ctx.begin())
    {
        spec = format_spec{};

        return parse_impl(ctx, spec);
    }

    template <typename FormatContext>
    auto format(T v, FormatContext& ctx) const
    {
        const std::size_t width {spec.width_arg_id >= 0 ? boost::int128::fmt_detail::dynamic_width(ctx, spec.width_arg_id)
                                                        : static_cast<std::size_t>(spec.padding_digits)};

        std::string s;

        if (spec.as_char)
        {
            s.push_back(boost::int128::fmt_detail::integer_to_char(v));
        }
        else
        {
            char buffer[boost::int128::detail::mini_to_chars_buffer_size];
            bool isneg {false};
            boost::int128::uint128 abs_v {};

            BOOST_DECIMAL_DETAIL_INT128_IF_CONSTEXPR (std::is_same<T, boost::int128::int128>::value)
            {
                if (v < T{0})
                {
                    isneg = true;
                    // Can't negate int128::min(), handle specially
                    if (v == (std::numeric_limits<T>::min)())
                    {
                        abs_v = boost::int128::uint128{UINT64_C(0x8000000000000000), 0};
                    }
                    else
                    {
                        abs_v = static_cast<boost::int128::uint128>(-v);
                    }
                }
                else
                {
                    abs_v = static_cast<boost::int128::uint128>(v);
                }
            }
            else
            {
                abs_v = static_cast<boost::int128::uint128>(v);
            }

            // The buffer ends in a terminator, which is not part of the digits
            const auto end = boost::int128::detail::mini_to_chars(buffer, abs_v, spec.base, spec.is_upper);
            s.assign(end, buffer + sizeof(buffer) - 1);

#if !defined(FMT_USE_LOCALE) || FMT_USE_LOCALE
            if (spec.localized)
            {
                boost::int128::fmt_detail::group_digits(s, ctx.locale().template get<std::locale>());
            }
#endif

            // The alternate form never adds an octal prefix to a zero: std::format("{:#o}", 0) is "0"
            const bool add_prefix {spec.prefix && !(spec.base == 8 && abs_v == 0U)};

            // Calculate prefix length that will be added later
            std::size_t prefix_len {0};
            if (add_prefix)
            {
                switch (spec.base)
                {
                    case 2:
                    case 16:
                        prefix_len = 2;  // "0b", "0B", "0x", or "0X"
                        break;
                    case 8:
                        prefix_len = 1;  // "0"
                        break;
                    default:
                        break;
                }
            }

            // Calculate sign length that will be added later
            std::size_t sign_len {0};
            if (spec.sign == boost::int128::fmt_detail::sign_option::plus || spec.sign == boost::int128::fmt_detail::sign_option::space || isneg)
            {
                sign_len = 1;
            }

            // Zero-padding applies only with the '0' flag and no explicit alignment.
            // Account for prefix and sign in the padding calculation.
            if (spec.zero_pad && spec.align == boost::int128::fmt_detail::alignment::none && width > 0U)
            {
                auto target_digit_width {width};
                if (target_digit_width > prefix_len + sign_len)
                {
                    target_digit_width -= prefix_len + sign_len;
                }
                else
                {
                    target_digit_width = 0;
                }

                if (s.size() < target_digit_width)
                {
                    s.insert(s.begin(), target_digit_width - s.size(), '0');
                }
            }

            if (add_prefix)
            {
                switch (spec.base)
                {
                    case 2:
                        if (spec.is_upper)
                        {
                            s.insert(s.begin(), 'B');
                        }
                        else
                        {
                            s.insert(s.begin(), 'b');
                        }
                        s.insert(s.begin(), '0');
                        break;
                    case 8:
                        s.insert(s.begin(), '0');
                        break;
                    case 16:
                        if (spec.is_upper)
                        {
                            s.insert(s.begin(), 'X');
                        }
                        else
                        {
                            s.insert(s.begin(), 'x');
                        }
                        s.insert(s.begin(), '0');
                        break;
                    default:
                        // Nothing to do
                        break;
                }
            }

            // Insert our sign
            switch (spec.sign)
            {
                case boost::int128::fmt_detail::sign_option::plus:
                    if (isneg)
                    {
                        s.insert(s.begin(), '-');
                    }
                    else
                    {
                        s.insert(s.begin(), '+');
                    }
                    break;
                case boost::int128::fmt_detail::sign_option::space:
                    if (!isneg)
                    {
                        s.insert(s.begin(), ' ');
                    }
                    BOOST_DECIMAL_DETAIL_INT128_IF_CONSTEXPR (std::is_same<T, boost::int128::int128>::value)
                    {
                        if (isneg)
                        {
                            s.insert(s.begin(), '-');
                        }
                    }
                    break;
                case boost::int128::fmt_detail::sign_option::negative:
                    BOOST_DECIMAL_DETAIL_INT128_IF_CONSTEXPR (std::is_same<T, boost::int128::int128>::value)
                    {
                        if (isneg)
                        {
                            s.insert(s.begin(), '-');
                        }
                    }
                    break;
                default:                        // LCOV_EXCL_LINE
                    BOOST_DECIMAL_DETAIL_INT128_UNREACHABLE;   // LCOV_EXCL_LINE
            }
        }

        // Apply alignment. An explicit alignment uses fill_char; with no explicit alignment and
        // no zero-padding, integers default to right alignment with the fill character (matching
        // std::format) and a character to left alignment.
        if (s.size() < width &&
            (spec.align != boost::int128::fmt_detail::alignment::none || !spec.zero_pad))
        {
            auto fill_count = width - s.size();
            auto effective_align = spec.align;
            if (effective_align == boost::int128::fmt_detail::alignment::none)
            {
                effective_align = spec.as_char ? boost::int128::fmt_detail::alignment::left : boost::int128::fmt_detail::alignment::right;
            }

            switch (effective_align)
            {
                case boost::int128::fmt_detail::alignment::left:
                    s.append(fill_count, spec.fill_char);
                    break;
                case boost::int128::fmt_detail::alignment::right:
                    s.insert(s.begin(), fill_count, spec.fill_char);
                    break;
                case boost::int128::fmt_detail::alignment::center:
                {
                    auto left_fill = fill_count / 2;
                    auto right_fill = fill_count - left_fill;
                    s.insert(s.begin(), left_fill, spec.fill_char);
                    s.append(right_fill, spec.fill_char);
                    break;
                }
                default:                        // LCOV_EXCL_LINE
                    break;                      // LCOV_EXCL_LINE
            }
        }

        return fmt::format_to(ctx.out(), "{}", s);
    }
};

} // namespace fmt_detail
} // namespace int128
} // namespace boost

namespace fmt {

template <>
struct formatter<boost::int128::uint128> : public boost::int128::fmt_detail::formatter<boost::int128::uint128> {};

template <>
struct formatter<boost::int128::int128> : public boost::int128::fmt_detail::formatter<boost::int128::int128> {};

} // namespace fmt

#endif // Has format headers

#endif // BOOST_DECIMAL_DETAIL_INT128_FMT_FORMAT_HPP
