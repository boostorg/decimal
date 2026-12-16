// Copyright 2025 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_INT128_FORMAT_HPP
#define BOOST_DECIMAL_DETAIL_INT128_FORMAT_HPP

// The feature-test macros below are only visible once <version> has been seen.
// The module build gets them from the global module fragment instead.
#ifndef BOOST_DECIMAL_DETAIL_INT128_BUILD_MODULE
#  if __has_include(<version>)
#    include <version>
#  endif
#endif

#if __has_include(<format>) && defined(__cpp_lib_format) && __cpp_lib_format >= 201907L

#include <boost/decimal/detail/int128/detail/mini_to_chars.hpp>
#include <boost/decimal/detail/int128/detail/config.hpp>
#include <boost/decimal/detail/int128/int128.hpp>

#ifndef BOOST_DECIMAL_DETAIL_INT128_BUILD_MODULE
#include <climits>
#include <limits>
#include <locale>
#include <string>
#include <format>
#include <tuple>
#include <type_traits>
#endif

#define BOOST_DECIMAL_DETAIL_INT128_HAS_FORMAT

#if defined(__cpp_lib_constexpr_format) && __cpp_lib_constexpr_format >= 202511L
#  define BOOST_DECIMAL_DETAIL_INT128_HAS_CONSTEXPR_FORMAT
#  define BOOST_DECIMAL_DETAIL_INT128_CONSTEXPR_FORMAT constexpr
#else
#  define BOOST_DECIMAL_DETAIL_INT128_CONSTEXPR_FORMAT
#endif

namespace boost::int128::detail {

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
constexpr auto parse_bounded_number(Iterator it, const Iterator end, int& value, const char* message) -> Iterator
{
    while (it != end && *it >= '0' && *it <= '9')
    {
        const auto digit {static_cast<int>(*it - '0')};
        if (value > (INT_MAX - digit) / 10)
        {
            BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(std::format_error(message));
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

            ctx.check_arg_id(static_cast<std::size_t>(arg_id));
        }
        else
        {
            BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(std::format_error("Expected an argument index or '}' in the width"));
        }

        if (it != ctx.end() && *it == '}')
        {
            spec.width_arg_id = arg_id;
            ++it;

            // Where the context knows the argument types (C++26), check that the width can be an integer
            if constexpr (requires { ctx.check_dynamic_spec_integral(static_cast<std::size_t>(arg_id)); })
            {
                ctx.check_dynamic_spec_integral(static_cast<std::size_t>(arg_id));
            }
        }
        else
        {
            BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(std::format_error("Expected '}' after the width argument"));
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
                BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(std::format_error("Unsupported format specifier"));    // LCOV_EXCL_LINE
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
        BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(std::format_error("Expected '}' in format string")); // LCOV_EXCL_LINE
    }

    return it;
}

// Takes the width from a format argument. Only the standard integer types hold a width, and the value
// must be non-negative and no larger than INT_MAX. Anything else gives -1.
struct width_visitor
{
    template <typename U>
    constexpr auto operator()([[maybe_unused]] const U value) const -> int
    {
        int result {-1};

        if constexpr (std::is_same_v<U, int> || std::is_same_v<U, unsigned> ||
                      std::is_same_v<U, long long> || std::is_same_v<U, unsigned long long>)
        {
            bool non_negative {true};
            if constexpr (std::is_signed_v<U>)
            {
                non_negative = value >= 0;
            }

            if (non_negative && static_cast<unsigned long long>(value) <= static_cast<unsigned long long>(INT_MAX))
            {
                result = static_cast<int>(value);
            }
        }

        return result;
    }
};

template <typename FormatContext>
BOOST_DECIMAL_DETAIL_INT128_CONSTEXPR_FORMAT auto dynamic_width(FormatContext& ctx, const int arg_id) -> std::size_t
{
    const auto arg {ctx.arg(static_cast<std::size_t>(arg_id))};

    // C++26 replaces std::visit_format_arg with a member function, and deprecates the former
    int width {-1};
    if constexpr (requires { arg.visit(width_visitor{}); })
    {
        width = arg.visit(width_visitor{});
    }
    else
    {
        width = std::visit_format_arg(width_visitor{}, arg);
    }

    if (width < 0)
    {
        BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(std::format_error("The width argument must be a non-negative standard integer no larger than INT_MAX"));
    }

    return width < 0 ? std::size_t{0} : static_cast<std::size_t>(width);
}

// Inserts the separator of the locale between the digit groups of s (the digits only, no sign or prefix).
// The last group size repeats; a size of zero or less, or CHAR_MAX, ends the grouping.
inline void group_digits(std::string& s, const std::locale& loc)
{
    const auto& facet {std::use_facet<std::numpunct<char>>(loc)};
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
constexpr auto integer_to_char(const T v) -> char
{
    bool in_range {v <= T{static_cast<int>((std::numeric_limits<char>::max)())}};

    if constexpr (std::is_same_v<T, boost::int128::int128>)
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
        BOOST_DECIMAL_DETAIL_INT128_THROW_EXCEPTION(std::format_error("The value is not representable as a character"));
    }

    return result;
}

template <typename T>
struct is_library_type_impl
{
    static constexpr bool value {std::is_same_v<T, boost::int128::uint128> || std::is_same_v<T, boost::int128::int128>};
};

template <typename T>
BOOST_DECIMAL_DETAIL_INT128_INLINE_CONSTEXPR bool is_library_type_v = is_library_type_impl<T>::value;

template <typename T>
concept is_library_type = is_library_type_v<T>;

} // namespace boost::int128::detail

namespace std {

template <boost::int128::detail::is_library_type T>
struct formatter<T>
{
    boost::int128::detail::format_spec spec {};

    constexpr formatter() = default;

    constexpr auto parse(format_parse_context& ctx)
    {
        spec = boost::int128::detail::format_spec{};

        return boost::int128::detail::parse_impl(ctx, spec);
    }

    template <typename FormatContext>
    BOOST_DECIMAL_DETAIL_INT128_CONSTEXPR_FORMAT auto format(T v, FormatContext& ctx) const
    {
        const std::size_t width {spec.width_arg_id >= 0 ? boost::int128::detail::dynamic_width(ctx, spec.width_arg_id)
                                                        : static_cast<std::size_t>(spec.padding_digits)};

        std::string s;

        if (spec.as_char)
        {
            s.push_back(boost::int128::detail::integer_to_char(v));
        }
        else
        {
            char buffer[boost::int128::detail::mini_to_chars_buffer_size];
            bool isneg {false};
            boost::int128::uint128 abs_v {};

            if constexpr (std::is_same_v<T, boost::int128::int128>)
            {
                if (v < 0)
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

            if (spec.localized)
            {
                boost::int128::detail::group_digits(s, ctx.locale());
            }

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
            if (spec.sign == boost::int128::detail::sign_option::plus || spec.sign == boost::int128::detail::sign_option::space || isneg)
            {
                sign_len = 1;
            }

            // Zero-padding applies only with the '0' flag and no explicit alignment.
            // Account for prefix and sign in the padding calculation.
            if (spec.zero_pad && spec.align == boost::int128::detail::alignment::none && width > 0U)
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
                case boost::int128::detail::sign_option::plus:
                    if (isneg)
                    {
                        s.insert(s.begin(), '-');
                    }
                    else
                    {
                        s.insert(s.begin(), '+');
                    }
                    break;
                case boost::int128::detail::sign_option::space:
                    if (!isneg)
                    {
                        s.insert(s.begin(), ' ');
                    }
                    if constexpr (std::is_same_v<T, boost::int128::int128>)
                    {
                        if (isneg)
                        {
                            s.insert(s.begin(), '-');
                        }
                    }
                    break;
                case boost::int128::detail::sign_option::negative:
                    if constexpr (std::is_same_v<T, boost::int128::int128>)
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
            (spec.align != boost::int128::detail::alignment::none || !spec.zero_pad))
        {
            auto fill_count = width - s.size();
            auto effective_align = spec.align;
            if (effective_align == boost::int128::detail::alignment::none)
            {
                effective_align = spec.as_char ? boost::int128::detail::alignment::left : boost::int128::detail::alignment::right;
            }

            switch (effective_align)
            {
                case boost::int128::detail::alignment::left:
                    s.append(fill_count, spec.fill_char);
                    break;
                case boost::int128::detail::alignment::right:
                    s.insert(s.begin(), fill_count, spec.fill_char);
                    break;
                case boost::int128::detail::alignment::center:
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

        return std::format_to(ctx.out(), "{}", s);
    }
};

} // namespace std

#endif

#endif // BOOST_DECIMAL_DETAIL_INT128_FORMAT_HPP
