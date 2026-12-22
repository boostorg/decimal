// Copyright 2024 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_LOCALE_CONVERSION_HPP
#define BOOST_DECIMAL_DETAIL_LOCALE_CONVERSION_HPP

#include <boost/decimal/detail/config.hpp>

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <locale>
#include <climits>
#include <cstring>
#include <string>
#include <type_traits>
#endif

namespace boost {
namespace decimal {
namespace detail {

// A char numpunct can give the first byte of the UTF-8 U+202F, which is not a character alone,
// so it becomes a space
inline auto thousands_separator(const std::numpunct<char>& np) noexcept -> char
{
    const auto separator {np.thousands_sep()};
    return static_cast<unsigned char>(separator) == 0xE2U ? ' ' : separator;
}

inline void convert_string_to_c_locale(char* buffer, const std::locale& loc) noexcept
{
    const std::numpunct<char>& np = std::use_facet<std::numpunct<char>>(loc);

    const auto locale_decimal_point {np.decimal_point()};
    const auto locale_thousands_sep {thousands_separator(np)};
    const bool has_grouping {!np.grouping().empty() && np.grouping()[0] > 0};

    // Remove thousands separator if it exists and grouping is enabled
    if (has_grouping && locale_thousands_sep != '\0')
    {
        // Find the decimal point first to know where the integer part ends
        const auto decimal_pos {std::strchr(buffer, static_cast<int>(locale_decimal_point))};
        const auto int_end {decimal_pos ? decimal_pos : (buffer + std::strlen(buffer))};

        // Find the start of the number to include skipping sign
        auto start {buffer};
        if (*start == '-' || *start == '+')
        {
            ++start;
        }

        // Only remove thousands separators from the integer part
        auto read {start};
        auto write {start};

        while (read < int_end)
        {
            const auto ch = *read;
            if (ch != locale_thousands_sep)
            {
                *write++ = *read;
            }
            ++read;
        }

        // Copy the rest of the string (decimal point and fractional part)
        while (*read != '\0')
        {
            *write++ = *read++;
        }
        *write = '\0';
    }

    if (locale_decimal_point != '.')
    {
        const auto p {std::strchr(buffer, static_cast<int>(locale_decimal_point))};
        if (p != nullptr)
        {
            *p = '.';
        }
    }
}

inline void convert_string_to_c_locale(char* buffer) noexcept
{
    convert_string_to_c_locale(buffer, std::locale());
}

inline auto is_space(const char c) noexcept -> bool
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

// The grouping of num_put: group i counts from the right, the last size repeats, and a size of
// 0 or CHAR_MAX stops the grouping, so that the other digits form one group
inline auto group_size(const std::string& grouping, const std::size_t i, const std::size_t digits) noexcept -> std::size_t
{
    const auto g {grouping[i < grouping.size() ? i : grouping.size() - 1U]};
    return g > 0 && g != CHAR_MAX ? static_cast<std::size_t>(g) : digits;
}

// The number of separators between the integer digits, and the size of the leftmost group
inline auto count_separators(const std::string& grouping, const std::size_t digits, std::size_t& first_group) noexcept -> std::size_t
{
    std::size_t separators {};
    first_group = digits;
    while (!grouping.empty() && first_group > group_size(grouping, separators, digits))
    {
        first_group -= group_size(grouping, separators, digits);
        ++separators;
    }

    return separators;
}

inline auto is_decimal_digit(const char c) noexcept -> bool
{
    return c >= '0' && c <= '9';
}

// Takes the characters that can belong to a number, one at a time. The text can end with characters
// that the value does not use, such as "e+", the "," of "1," or a NaN payload without ")"
class number_chars
{
public:
    number_chars(const char point, const char separator, const bool hex, const bool exponent) noexcept
        : point_ {point}, separator_ {separator}, hex_ {hex}, exponent_allowed_ {exponent} {}

    BOOST_DECIMAL_FORCE_INLINE auto take(const char c) noexcept -> bool
    {
        if (word_ == nullptr && is_decimal_digit(c))
        {
            digit_ = digit_ || !exponent_;
            last_ = c;
            return true;
        }

        const auto lower {static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c)};
        if (word_ != nullptr ? take_word(c, lower) : take_numeric(c, lower))
        {
            last_ = lower;
            return true;
        }

        return false;
    }

private:
    // inf, infinity, nan and snan, and a payload of digits or in parentheses after nan
    auto take_word(const char c, const char lower) noexcept -> bool
    {
        if (paren_)
        {
            return last_ != ')' && (is_decimal_digit(c) || (lower >= 'a' && lower <= 'z') || c == '_' || c == ')');
        }
        if (word_[word_size_] != '\0')
        {
            const auto ok {lower == word_[word_size_]};
            word_size_ += ok;
            return ok;
        }
        if (word_[0] == 'i')
        {
            return false;
        }
        paren_ = c == '(' && !digit_;
        digit_ = digit_ || is_decimal_digit(c);
        return paren_ || is_decimal_digit(c);
    }

    auto take_numeric(const char c, const char lower) noexcept -> bool
    {
        if (separator_ != '\0' && last_ == separator_)
        {
            return false;
        }
        if (c == '+' || c == '-')
        {
            return last_ == '\0' || last_ == (hex_ ? 'p' : 'e');
        }
        if ((last_ == '\0' || last_ == '+' || last_ == '-') && !exponent_ && (lower == 'i' || lower == 'n' || lower == 's'))
        {
            word_ = lower == 'i' ? "infinity" : lower == 'n' ? "nan" : "snan";
            word_size_ = 1U;
            return true;
        }
        if (hex_ && !exponent_ && lower >= 'a' && lower <= 'f')
        {
            digit_ = true;
            return true;
        }
        if (c == point_ || (separator_ != '\0' && c == separator_))
        {
            const auto ok {!point_seen_ && !exponent_ && (c == point_ || is_decimal_digit(last_))};
            point_seen_ = point_seen_ || (ok && c == point_);
            return ok;
        }
        if (lower == (hex_ ? 'p' : 'e') && !exponent_ && digit_ && exponent_allowed_)
        {
            exponent_ = true;
            return true;
        }

        return false;
    }

    const char* word_ {};
    std::size_t word_size_ {};
    char point_;
    char separator_;
    bool hex_;
    bool exponent_allowed_;
    char last_ {};
    bool point_seen_ {};
    bool exponent_ {};
    bool digit_ {};
    bool paren_ {};
};

// The length of the characters of str that can belong to a number. Gives the separator if str has one
// between digits of the integer part, else '\0', and the end of the integer part
template <typename charT>
auto number_length(const charT* str, const std::numpunct<char>& np, char& separator, std::size_t& integer_end) noexcept -> std::size_t
{
    using unsigned_type = std::make_unsigned_t<charT>;

    const auto locale_sep {thousands_separator(np)};
    const auto sep {static_cast<unsigned char>(locale_sep)};
    const auto point {static_cast<unsigned char>(np.decimal_point())};
    separator = '\0';

    std::size_t i {};
    while (str[i] == ' ' || (str[i] >= '\t' && str[i] <= '\r'))
    {
        ++i;
    }
    const auto number_start {i};
    i += str[i] == '-' || str[i] == '+';

    const auto start {i};
    const auto skip_digits {[str, &i]() noexcept
    {
        while (str[i] >= '0' && str[i] <= '9')
        {
            ++i;
        }
    }};
    skip_digits();

    // A space ends the number, or a list such as "1 1" would read as 11 with no error
    if (i != start && sep != 0U && sep != point && static_cast<unsigned_type>(str[i]) == sep && !is_space(locale_sep) &&
        str[i + 1U] >= '0' && str[i + 1U] <= '9')
    {
        // The grouping is a string, so it is read only when the text can have a separator
        const auto grouping {np.grouping()};
        const auto grouped {!grouping.empty() && grouping[0] > 0 && grouping[0] != CHAR_MAX};
        while (grouped && static_cast<unsigned_type>(str[i]) == sep && str[i + 1U] >= '0' && str[i + 1U] <= '9')
        {
            separator = locale_sep;
            ++i;
            skip_digits();
        }
    }
    integer_end = i;

    const auto has_point {point != 0U && static_cast<unsigned_type>(str[i]) == point};
    if (i == start && !has_point)
    {
        // Only inf and nan are left. The scan ends with the word, so a loop over a long text stays linear
        number_chars number {static_cast<char>(point), '\0', false, true};
        i = number_start;
        while (str[i] != '\0' && number.take(static_cast<unsigned_type>(str[i]) < 128U ? static_cast<char>(str[i]) : '\0'))
        {
            ++i;
        }
        return i;
    }

    // The parser finds the end of a number that needs no conversion, so the end of a short text is enough
    BOOST_DECIMAL_IF_CONSTEXPR (std::is_same<charT, char>::value)
    {
        const auto text_end {separator == '\0' && point == '.' ? static_cast<const charT*>(std::memchr(str + i, '\0', 128U)) : nullptr};
        if (text_end != nullptr)
        {
            return static_cast<std::size_t>(text_end - str);
        }
    }

    if (has_point)
    {
        ++i;
        skip_digits();
    }
    if (str[i] == 'e' || str[i] == 'E')
    {
        ++i;
        i += str[i] == '-' || str[i] == '+';
        skip_digits();
    }

    return i;
}

inline int convert_pointer_pair_to_local_locale(char* first, const char* last, const std::locale& loc) noexcept
{
    const std::numpunct<char>& np = std::use_facet<std::numpunct<char>>(loc);

    const auto locale_decimal_point {np.decimal_point()};
    const auto locale_thousands_sep {thousands_separator(np)};
    const auto grouping {np.grouping()};

    // Find the start of the number (skip sign if present)
    char* start = first;
    if (start < last && (*start == '-' || *start == '+'))
    {
        ++start;
    }

    // Find the actual end of the string
    auto string_end {start};
    while (string_end < last && *string_end != '\0')
    {
        ++string_end;
    }

    // A hex significand can have a letter before the point, so the point is found on its own
    bool hex {false};
    for (auto p {start}; p < string_end; ++p)
    {
        hex = hex || *p == 'p' || *p == 'P';
        if (*p == '.')
        {
            *p = locale_decimal_point;
        }
    }

    // The integer part is the digits after the sign, so an exponent, inf or nan has none after it.
    // A hex value has no grouping, as printf does
    auto int_end {start};
    while (!hex && int_end < string_end && *int_end >= '0' && *int_end <= '9')
    {
        ++int_end;
    }

    const auto digits {static_cast<std::size_t>(int_end - start)};
    std::size_t first_group {};
    const auto num_separators {locale_thousands_sep != '\0' ? count_separators(grouping, digits, first_group) : 0U};

    // If we need to add separators, shift content and insert them
    if (num_separators > 0U)
    {
        const auto new_length {static_cast<std::size_t>(string_end - first) + num_separators};

        // Check if we have enough space in the buffer
        if (new_length >= static_cast<std::size_t>(last - first))
        {
            // Not enough space, return error indicator
            return -1;
        }

        // Move the text after the integer part with its null terminator, and then the integer digits
        // from the right with a separator after each group. The offsets from first stay in the buffer
        auto old_pos {static_cast<std::size_t>(string_end - first) + 1U};
        auto new_pos {new_length + 1U};
        const auto int_end_pos {static_cast<std::size_t>(int_end - first)};
        while (old_pos > int_end_pos)
        {
            first[--new_pos] = first[--old_pos];
        }

        const auto int_begin_pos {static_cast<std::size_t>(start - first)};
        std::size_t separator {};
        std::size_t digits_in_group {};
        while (old_pos > int_begin_pos)
        {
            first[--new_pos] = first[--old_pos];

            // Insert a separator after each group from the right, but not after the leftmost digit
            if (++digits_in_group == group_size(grouping, separator, digits) && separator < num_separators)
            {
                first[--new_pos] = locale_thousands_sep;
                ++separator;
                digits_in_group = 0U;
            }
        }
    }

    return static_cast<int>(num_separators);
}

inline int convert_pointer_pair_to_local_locale(char* first, const char* last)
{
    const auto loc {std::locale()};
    return convert_pointer_pair_to_local_locale(first, last, loc);
}

} //namespace detail
} //namespace decimal
} //namespace boost

#endif //BOOST_DECIMAL_DETAIL_LOCALE_CONVERSION_HPP
