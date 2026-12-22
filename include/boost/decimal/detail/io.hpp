// Copyright 2023 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_IO_HPP
#define BOOST_DECIMAL_DETAIL_IO_HPP

#include <boost/decimal/fwd.hpp>
#include <boost/decimal/detail/config.hpp>
#include <boost/decimal/detail/type_traits.hpp>
#include <boost/decimal/detail/parser.hpp>
#include <boost/decimal/detail/attributes.hpp>
#include <boost/decimal/detail/fenv_rounding.hpp>
#include <boost/decimal/detail/concepts.hpp>
#include <boost/decimal/detail/locale_conversion.hpp>
#include <boost/decimal/charconv.hpp>

#if !defined(BOOST_DECIMAL_DISABLE_CLIB)

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <cerrno>
#include <climits>
#include <cstring>
#include <limits>
#include <ios>
#include <iostream>
#include <locale>
#include <system_error>
#include <type_traits>
#include <string>
#include <memory>
#ifdef __GLIBCXX__
#include <cxxabi.h>
#endif
#endif

namespace boost {
namespace decimal {

namespace detail {

// The float field picks the format as for a double, so hexfloat is fixed | scientific
inline auto float_field_format(const std::ios_base::fmtflags flags) noexcept -> chars_format
{
    const auto float_field {flags & std::ios_base::floatfield};
    return float_field == (std::ios_base::fixed | std::ios_base::scientific) ? chars_format::hex :
           float_field == std::ios_base::scientific ? chars_format::scientific :
           float_field == std::ios_base::fixed ? chars_format::fixed : chars_format::general;
}

template <typename charT>
constexpr auto is_stream_digit(const charT c) noexcept -> bool
{
    return c >= charT{'0'} && c <= charT{'9'};
}

// Copies the digits from ch on, and leaves the next character in ch. The loop is on its own to have few variables
template <typename charT, typename traits>
auto read_digits(std::basic_streambuf<charT, traits>& sb, typename traits::int_type& ch, char* first, const char* const last) -> char*
{
    auto c {ch};
    do
    {
        *first++ = static_cast<char>(traits::to_char_type(c));
        c = sb.snextc();
    }
    while (first != last && !traits::eq_int_type(c, traits::eof()) && is_stream_digit(traits::to_char_type(c)));
    ch = c;
    return first;
}

// Tells if the locale converts the ASCII digits to themselves both ways, so that they need no conversion
template <typename charT>
auto has_ascii_digits(const std::locale& loc) -> bool
{
    const char digits[] {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9'};
    charT wide[sizeof(digits)] {};
    const auto& facet {std::use_facet<std::ctype<charT>>(loc)};
    facet.widen(digits, digits + sizeof(digits), wide);
    return std::equal(digits, digits + sizeof(digits), wide, [&facet](const char a, const charT b) { return static_cast<charT>(a) == b && facet.narrow(b, '\0') == a; });
}

#ifndef BOOST_DECIMAL_DISABLE_EXCEPTIONS
// Sets badbit without the exception that setstate throws for a badbit in the exception mask
template <typename Stream>
void set_badbit(Stream& stream)
{
    try
    {
        stream.setstate(std::ios_base::badbit);
    }
    catch (const std::ios_base::failure&)
    {
    }
}
#endif

// Converts the text to the DecimalType at value. The error is none, result_out_of_range, or invalid_argument with
// the value 0 for a text that is not a number as a whole. The pointer is always in the text
template <BOOST_DECIMAL_DECIMAL_FLOATING_TYPE DecimalType>
auto convert_text(const char* first, const char* last, void* value, const chars_format fmt, const bool is_word) -> from_chars_result
{
    auto& d {*static_cast<DecimalType*>(value)};
    const auto r {from_chars_general_impl<DecimalType, range_check::overflow>(first, last, d, fmt)};
    if ((r || r.ec == std::errc::result_out_of_range) && (r.ptr == last || is_word))
    {
        return r;
    }
    d = DecimalType{0};
    return {first, std::errc::invalid_argument};
}

// Reads a number as num_get does, and gives the state of the stream. In addition, a separator that no digit follows
// and the text that is not inf or nan stay in the stream. convert is convert_text, so all the types share this code
template <typename charT, typename traits>
auto read_decimal(std::basic_istream<charT, traits>& is, void* value,
                  from_chars_result (*convert)(const char*, const char*, void*, chars_format, bool)) -> std::ios_base::iostate
{
    const auto fmt {float_field_format(is.flags())};
    const auto loc {is.getloc()};
    const auto& np {std::use_facet<std::numpunct<charT>>(loc)};
    const auto grouping {np.grouping()};
    const auto has_separator {!grouping.empty() && grouping[0] > 0 && grouping[0] != CHAR_MAX};
    const auto separator {np.thousands_sep()};
    const auto point {np.decimal_point()};

    // The text gets ',' as the separator and '.' as the point, which can be any characters of the stream
    number_chars number {'.', ',', fmt == chars_format::hex, fmt != chars_format::fixed};
    auto* sb {is.rdbuf()};
    // The text of most numbers fits the chunk. A longer text goes into the string, a chunk at a time
    std::string long_text;
    char chunk[128];
    std::size_t size {};
    auto grouped {false};
    auto eof {false};
    auto ch {sb->sgetc()};
    // After the first digit of a run, the other digits do not change the state of number. In a locale with
    // a digit as the point or the separator, each digit is on its own
    const auto digit_runs {!is_stream_digit(point) && !is_stream_digit(separator) &&
                           (std::is_same<charT, char>::value || has_ascii_digits<charT>(loc))};
    // The end of the stream gives '\0', which is not part of a number
    const auto to_text = [&]() -> char
    {
        if (traits::eq_int_type(ch, traits::eof()))
        {
            eof = true;
            return '\0';
        }
        const auto c {traits::to_char_type(ch)};
        if (c == point)
        {
            return '.';
        }
        if (has_separator && c == separator)
        {
            return ',';
        }
        const auto is_ascii {std::is_same<charT, char>::value || (digit_runs && is_stream_digit(c))};
        if (is_ascii)
        {
            return c == charT{'.'} || c == charT{','} ? '\0' : static_cast<char>(c);
        }
        // narrow can give a digit for another character, such as a fullwidth digit
        const auto narrow {is.narrow(c, '\0')};
        return narrow == '.' || narrow == ',' || is.widen(narrow) != c ? '\0' : narrow;
    };
    for (auto c {to_text()}; number.take(c); c = to_text())
    {
        grouped = grouped || c == ',';
        if (size == sizeof(chunk))
        {
            long_text.append(chunk, size);
            size = 0U;
        }
        if (digit_runs && is_stream_digit(traits::to_char_type(ch)) && !number.is_word())
        {
            size = static_cast<std::size_t>(read_digits(*sb, ch, chunk + size, chunk + sizeof(chunk)) - chunk);
        }
        else
        {
            chunk[size++] = c;
            ch = sb->snextc();
        }
    }
    char* text {chunk};
    if (!long_text.empty())
    {
        long_text.append(chunk, size);
        text = &long_text[0];
        size = long_text.size();
    }

    // A stream that can not take a character back fails, but the value is good
    auto put_back_ok {true};
    // Without the character itself, std::cin takes back only one
    const auto put_back = [&](const charT c)
    {
        put_back_ok = put_back_ok && !traits::eq_int_type(sb->sputbackc(c), traits::eof());
        eof = eof && !put_back_ok;
    };

    auto grouping_ok {true};
    if (grouped)
    {
        if (text[size - 1U] == ',')
        {
            --size;
            put_back(separator);
        }
        grouping_ok = remove_separators(text, size, grouping, ',');
    }

    // Having a leading + sign is legal in iostream, but not allowed with charconv
    const auto first {text + (size != 0U && text[0] == '+')};
    const auto last {text + size};
    const auto r {convert(first, last, value, fmt, number.is_word())};
    const auto converted {r.ec != std::errc::invalid_argument};
    if (!r)
    {
        errno = converted ? ERANGE : EINVAL;
    }
    // The letters of a text such as nullptr go back too, because they can not belong to a number
    const auto kept {converted ? r.ptr : number.is_word() ? first + (*first == '-') : last};
    for (auto p {last}; p != kept; --p)
    {
        put_back(std::is_same<charT, char>::value ? static_cast<charT>(p[-1]) : is.widen(p[-1]));
    }

    return (eof ? std::ios_base::eofbit : std::ios_base::goodbit) |
           (r && grouping_ok && put_back_ok ? std::ios_base::goodbit : std::ios_base::failbit);
}

} // namespace detail

// 3.2.10 Formatted input:
BOOST_DECIMAL_EXPORT template <typename charT, typename traits, BOOST_DECIMAL_DECIMAL_FLOATING_TYPE DecimalType>
auto operator>>(std::basic_istream<charT, traits>& is, DecimalType& d)
    -> std::enable_if_t<detail::is_decimal_floating_point_v<DecimalType>, std::basic_istream<charT, traits>&>
{
    const typename std::basic_istream<charT, traits>::sentry guard {is};
    if (!guard)
    {
        errno = EINVAL;
        return is;
    }

    std::ios_base::iostate state {std::ios_base::goodbit};
    #ifndef BOOST_DECIMAL_DISABLE_EXCEPTIONS
    try
    {
        state = detail::read_decimal(is, &d, &detail::convert_text<DecimalType>);
    }
    #ifdef __GLIBCXX__
    catch (const abi::__forced_unwind&)
    {
        // The cancellation of a thread goes on, as in num_get, or glibc ends the program
        detail::set_badbit(is);
        throw;
    }
    #endif
    catch (...)
    {
        // An exception of the stream buffer sets badbit, as in operator<<
        detail::set_badbit(is);
        if (is.exceptions() & std::ios_base::badbit)
        {
            throw;
        }
        return is;
    }
    #else
    state = detail::read_decimal(is, &d, &detail::convert_text<DecimalType>);
    #endif

    // The value is in place, because setstate can throw
    is.setstate(state);

    return is;
}

namespace detail {

// showpoint: the general format keeps P significant digits with the trailing zeros, as printf %#g,
// and every format keeps the decimal point. hexfloat ignores the precision
template <BOOST_DECIMAL_DECIMAL_FLOATING_TYPE DecimalType>
auto to_chars_showpoint(char* first, char* last, const DecimalType& d, const chars_format fmt, const int local_precision) -> to_chars_result
{
    to_chars_result r {};
    if (fmt == chars_format::general && isfinite(d))
    {
        // The exponent after the rounding to P digits decides between the fixed and the scientific format
        const auto digits {local_precision == 0 ? 1 : local_precision};
        r = to_chars(first, last, d, chars_format::scientific, digits - 1);
        if (!r)
        {
            return r;
        }

        // The exponent is e+XX or e-XX at the end
        const auto exp_mark {static_cast<const char*>(std::memchr(first, 'e', static_cast<std::size_t>(r.ptr - first)))};
        int exp {};
        for (auto c {exp_mark + 2}; c != r.ptr; ++c)
        {
            exp = exp * 10 + (*c - '0');
        }
        exp = exp_mark[1] == '-' ? -exp : exp;
        if (exp >= -4 && exp < digits)
        {
            r = to_chars(first, last, d, chars_format::fixed, digits - 1 - exp);
        }
    }
    else if (fmt == chars_format::hex)
    {
        r = to_chars(first, last, d, fmt);
    }
    else
    {
        r = to_chars(first, last, d, fmt, local_precision);
    }

    if (r && isfinite(d) && std::memchr(first, '.', static_cast<std::size_t>(r.ptr - first)) == nullptr)
    {
        if (r.ptr == last)
        {
            return {last, std::errc::value_too_large};
        }
        auto point {static_cast<char*>(std::memchr(first, fmt == chars_format::hex ? 'p' : 'e', static_cast<std::size_t>(r.ptr - first)))};
        point = point == nullptr ? r.ptr : point;
        std::memmove(point + 1, point, static_cast<std::size_t>(r.ptr - point));
        *point = '.';
        ++r.ptr;
    }

    return r;
}

// Writes the C locale characters [first, last) as num_put does, for all the decimal types
template <typename charT, typename traits>
void put_chars(std::basic_ostream<charT, traits>& os, char* first, char* const last)
{
    const auto flags {os.flags()};
    if (flags & std::ios_base::uppercase)
    {
        detail::make_uppercase(first, last);
    }

    const char* str {first};
    const bool minus {str != last && *str == '-'};
    const bool plus {(flags & std::ios_base::showpos) && !minus};
    str += static_cast<int>(minus);

    // The numpunct of the stream groups the digits before the point as num_put does:
    // the last group size repeats, and a size of 0 or CHAR_MAX stops the grouping
    const auto loc {os.getloc()};
    const auto& np {std::use_facet<std::numpunct<charT>>(loc)};
    const auto& ct {std::use_facet<std::ctype<charT>>(loc)};
    const auto grouping {np.grouping()};
    std::size_t digits {};
    while (str + digits != last && str[digits] >= '0' && str[digits] <= '9')
    {
        ++digits;
    }
    std::size_t first_group {};
    auto separators {detail::count_separators(grouping, digits, first_group)};

    // Pad to the width as num_put does: internal puts the fill after the sign
    const auto total {static_cast<std::size_t>(last - str) + static_cast<std::size_t>(minus || plus) + separators};
    // As num_put does, the width resets before the output, so it also resets when the stream buffer throws
    const auto width {static_cast<std::size_t>(os.width() > 0 ? os.width() : 0)};
    os.width(0);
    auto padding {width > total ? width - total : 0U};
    const auto adjust {flags & std::ios_base::adjustfield};

    auto& sb {*os.rdbuf()};
    bool failed {false};
    const auto put = [&](const charT c) { failed = failed || traits::eq_int_type(sb.sputc(c), traits::eof()); };
    const auto put_padding = [&]
    {
        for (; padding > 0U && !failed; --padding)
        {
            put(os.fill());
        }
    };

    // A run is widened and written in blocks, and the output stops at the first failed write
    const auto put_run = [&](std::size_t n)
    {
        constexpr std::size_t block_size {64U};
        charT block[block_size];
        while (n > 0U && !failed)
        {
            const auto k {n < block_size ? n : block_size};
            ct.widen(str, str + k, block);
            failed = failed || sb.sputn(block, static_cast<std::streamsize>(k)) != static_cast<std::streamsize>(k);
            str += k;
            n -= k;
        }
    };

    if (adjust != std::ios_base::left && adjust != std::ios_base::internal)
    {
        put_padding();
    }
    if ((minus || plus) && !failed)
    {
        put(ct.widen(minus ? '-' : '+'));
    }
    if (adjust == std::ios_base::internal)
    {
        put_padding();
    }
    put_run(first_group);
    while (separators > 0U && !failed)
    {
        put(np.thousands_sep());
        put_run(detail::group_size(grouping, --separators, digits));
    }
    const auto point {failed ? nullptr : static_cast<const char*>(std::memchr(str, '.', static_cast<std::size_t>(last - str)))};
    if (point != nullptr)
    {
        put_run(static_cast<std::size_t>(point - str));
        if (!failed)
        {
            put(np.decimal_point());
        }
        ++str;
    }
    put_run(static_cast<std::size_t>(last - str));
    put_padding();

    if (failed)
    {
        os.setstate(std::ios_base::badbit);
    }
}

// Writes d as num_put writes a double
template <typename charT, typename traits, BOOST_DECIMAL_DECIMAL_FLOATING_TYPE DecimalType>
void put_decimal(std::basic_ostream<charT, traits>& os, const DecimalType& d)
{
    const auto flags {os.flags()};
    const auto fmt {float_field_format(flags)};

    // A negative precision means 6, as for printf. hexfloat, inf and NaN do not use the precision,
    // so it is 0 for them and their short text needs no large buffer
    constexpr std::streamsize max_precision {(std::numeric_limits<int>::max)() / 2};
    const auto stream_precision {os.precision() < 0 ? 6 : os.precision() < max_precision ? os.precision() : max_precision};
    const auto local_precision {fmt == chars_format::hex || !isfinite(d) ? 0 : static_cast<int>(stream_precision)};

    const auto print = [&](char* first, char* last)
    {
        if (flags & std::ios_base::showpoint)
        {
            return detail::to_chars_showpoint(first, last, d, fmt, local_precision);
        }

        // hexfloat ignores the precision
        return fmt == chars_format::hex ? to_chars(first, last, d, fmt) : to_chars(first, last, d, fmt, local_precision);
    };

    // Most values fit the local buffer. A longer one gets the length that to_chars needs at most,
    // where showpoint keeps the trailing zeros of the general format, as the scientific format does
    char local_buffer[512];
    std::unique_ptr<char[]> heap_buffer;
    char* buffer {local_buffer};
    auto r {print(local_buffer, local_buffer + sizeof(local_buffer))};
    if (r.ec == std::errc::value_too_large)
    {
        const auto sizing_fmt {fmt == chars_format::general && (flags & std::ios_base::showpoint) ? chars_format::scientific : fmt};
        const auto length {detail::to_chars_length(d, sizing_fmt, local_precision)};
        heap_buffer.reset(new char[length]);
        buffer = heap_buffer.get();
        r = print(buffer, buffer + length);
    }

    // The buffer sizes make this fail never, and a failure writes nothing and sets badbit
    if (BOOST_DECIMAL_UNLIKELY(!r))
    {
        os.setstate(std::ios_base::badbit);
        return;
    }

    detail::put_chars(os, buffer, r.ptr);
}

} // namespace detail

// 3.2.11 Formatted output
BOOST_DECIMAL_EXPORT template <typename charT, typename traits, BOOST_DECIMAL_DECIMAL_FLOATING_TYPE DecimalType>
auto operator<<(std::basic_ostream<charT, traits>& os, const DecimalType& d)
    -> std::enable_if_t<detail::is_decimal_floating_point_v<DecimalType>, std::basic_ostream<charT, traits>&>
{
    const typename std::basic_ostream<charT, traits>::sentry guard(os);
    if (guard)
    {
        #ifndef BOOST_DECIMAL_DISABLE_EXCEPTIONS
        try
        {
            detail::put_decimal(os, d);
        }
        #ifdef __GLIBCXX__
        catch (const abi::__forced_unwind&)
        {
            // The cancellation of a thread goes on, as in num_put, or glibc ends the program
            detail::set_badbit(os);
            throw;
        }
        #endif
        catch (...)
        {
            // An exception during the output sets badbit, and goes to the caller only when badbit is in the
            // exception mask. setstate throws ios_base::failure for that mask, so the original exception is rethrown
            detail::set_badbit(os);
            if (os.exceptions() & std::ios_base::badbit)
            {
                throw;
            }
        }
        #else
        detail::put_decimal(os, d);
        #endif
    }

    return os;
}

} //namespace decimal
} //namespace boost

#endif // BOOST_DECIMAL_DISABLE_CLIB

#endif //BOOST_DECIMAL_DETAIL_IO_HPP
