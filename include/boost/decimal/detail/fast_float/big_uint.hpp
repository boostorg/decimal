// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

#ifndef BOOST_DECIMAL_DETAIL_FAST_FLOAT_BIG_UINT_HPP
#define BOOST_DECIMAL_DETAIL_FAST_FLOAT_BIG_UINT_HPP

#include <boost/decimal/detail/config.hpp>
#include <boost/decimal/detail/countl.hpp>
#include <boost/decimal/detail/int128.hpp>
#include <boost/decimal/detail/power_tables.hpp>

#ifndef BOOST_DECIMAL_BUILD_MODULE
#include <cstddef>
#include <cstdint>
#endif

namespace boost {
namespace decimal {
namespace detail {
namespace fast_float {

// A big integer for the exact compares of the conversions to binary, and for the exact digits of a double. It works on
// the words of the caller, one copy of the code for each capacity, and writes each word before it reads it.
class big_uint
{
    std::uint64_t* words_;
    std::size_t capacity_;
    // The words in use, at least 1. The top one is not zero, unless the value is zero, which has one word.
    std::size_t size_;

public:
    constexpr big_uint(std::uint64_t* words, const std::size_t capacity, const int128::uint128_t value) noexcept
        : words_ {words}, capacity_ {capacity}, size_ {value.high != 0U ? 2U : 1U}
    {
        BOOST_DECIMAL_ASSERT(capacity >= 2U);
        words_[0] = value.low;
        words_[1] = value.high;
    }

    // The number of words that the caller gave, which a debug build checks
    constexpr auto capacity() const noexcept -> std::size_t
    {
        return capacity_;
    }

    // A factor of zero would leave words of zero above the value
    BOOST_DECIMAL_CXX20_CONSTEXPR auto mul(const std::uint64_t factor) noexcept -> void
    {
        BOOST_DECIMAL_ASSERT(factor != 0U);
        std::uint64_t carry {};
        for (std::size_t i {}; i < size_; ++i)
        {
            const auto product {static_cast<int128::uint128_t>(words_[i]) * factor + int128::uint128_t {carry}};
            words_[i] = product.low;
            carry = product.high;
        }
        if (carry != 0U)
        {
            BOOST_DECIMAL_ASSERT(size_ < capacity());
            words_[size_++] = carry;
        }
    }

    BOOST_DECIMAL_CXX20_CONSTEXPR auto mul_pow5(std::int64_t n) noexcept -> void
    {
        constexpr std::uint64_t pow5_27 {UINT64_C(7450580596923828125)};
        for (; n >= 27; n -= 27)
        {
            mul(pow5_27);
        }
        const auto half {static_cast<std::uint64_t>(n / 2)};
        const auto other_half {static_cast<std::uint64_t>(n) - half};
        mul((pow10(half) >> half) * (pow10(other_half) >> other_half));
    }

    constexpr auto shl(const std::int64_t n) noexcept -> void
    {
        BOOST_DECIMAL_ASSERT(n >= 0);
        const auto word_shift {static_cast<std::size_t>(n / 64)};
        const auto bit_shift {static_cast<unsigned>(n % 64)};

        std::uint64_t top {};
        if (bit_shift != 0U)
        {
            top = words_[size_ - 1U] >> (64U - bit_shift);
            for (std::size_t i {size_ - 1U}; i > 0U; --i)
            {
                words_[i] = (words_[i] << bit_shift) | (words_[i - 1U] >> (64U - bit_shift));
            }
            words_[0] <<= bit_shift;
        }
        if (top != 0U)
        {
            BOOST_DECIMAL_ASSERT(size_ < capacity());
            words_[size_++] = top;
        }
        // Zero keeps one word
        if (word_shift != 0U && words_[size_ - 1U] != 0U)
        {
            BOOST_DECIMAL_ASSERT(size_ + word_shift <= capacity());
            for (std::size_t i {size_}; i > 0U; --i)
            {
                words_[i - 1U + word_shift] = words_[i - 1U];
            }
            for (std::size_t i {}; i < word_shift; ++i)
            {
                words_[i] = 0U;
            }
            size_ += word_shift;
        }
    }

    // Returns whether any of the bits shifted out was set
    constexpr auto shr(const std::int64_t n) noexcept -> bool
    {
        const auto word_shift {static_cast<std::size_t>(n / 64)};
        const auto bit_shift {static_cast<unsigned>(n % 64)};

        bool lost {};
        for (std::size_t i {}; i < word_shift && i < size_; ++i)
        {
            lost = lost || words_[i] != 0U;
            words_[i] = 0U;
        }
        if (word_shift >= size_)
        {
            size_ = 1U;
            return lost;
        }
        if (bit_shift != 0U)
        {
            lost = lost || (words_[word_shift] << (64U - bit_shift)) != 0U;
        }
        for (std::size_t i {word_shift}; i < size_; ++i)
        {
            const std::uint64_t next {i + 1U < size_ ? words_[i + 1U] : 0U};
            const auto shifted {bit_shift == 0U ? words_[i] : (words_[i] >> bit_shift) | (next << (64U - bit_shift))};
            words_[i] = 0U;
            words_[i - word_shift] = shifted;
        }
        size_ -= word_shift;
        trim();
        return lost;
    }

    // Returns the remainder
    BOOST_DECIMAL_CXX20_CONSTEXPR auto divide(const std::uint64_t divisor) noexcept -> std::uint64_t
    {
        std::uint64_t remainder {};
        for (std::size_t i {size_}; i > 0U; --i)
        {
            const int128::uint128_t current {remainder, words_[i - 1U]};
            const auto quotient {current / divisor};
            words_[i - 1U] = quotient.low;
            remainder = static_cast<std::uint64_t>(current - quotient * divisor);
        }
        trim();
        return remainder;
    }

    constexpr auto to_uint128() const noexcept -> int128::uint128_t
    {
        return {words_[1], words_[0]};
    }

    // The sign of this * 2^shift - other: the bit lengths decide, then the top 128 bits, then any bit below them
    constexpr auto compare_shifted(int128::uint128_t other, const std::int64_t shift) const noexcept -> int
    {
        int128::uint128_t top {words_[size_ - 1U], size_ > 1U ? words_[size_ - 2U] : 0U};
        if (top.high == 0U || other == 0U)
        {
            return static_cast<int>(top.high != 0U) - static_cast<int>(other != 0U);
        }

        const auto zeros {countl_zero(top.high)};
        const auto other_zeros {countl_zero(other)};
        // The shift that makes the bit lengths equal, as a sum with an arbitrary shift can overflow
        const auto equal_shift {128 - other_zeros - (static_cast<std::int64_t>(size_) * 64 - zeros)};
        if (shift != equal_shift)
        {
            return shift < equal_shift ? -1 : 1;
        }

        // The high bits of the third word move into the top 128 bits, and the tail keeps the others. The top 128 bits
        // hold all of other, so the values are equal only if the tail and the words below it are zero.
        auto tail {size_ > 2U ? words_[size_ - 3U] : 0U};
        if (zeros != 0)
        {
            top <<= zeros;
            top.low |= tail >> (64 - zeros);
            tail <<= zeros;
        }
        other <<= other_zeros;
        if (top != other)
        {
            return top < other ? -1 : 1;
        }
        for (std::size_t i {3U}; tail == 0U && i < size_; ++i)
        {
            tail = words_[size_ - 1U - i];
        }
        return tail != 0U ? 1 : 0;
    }

private:
    constexpr auto trim() noexcept -> void
    {
        while (size_ > 1U && words_[size_ - 1U] == 0U)
        {
            --size_;
        }
    }
};

// The largest |q| of the small exact compare, and the words of the small and the large one
BOOST_DECIMAL_INLINE_CONSTEXPR_VARIABLE int max_small_compare_exp {550};
BOOST_DECIMAL_INLINE_CONSTEXPR_VARIABLE std::size_t small_compare_words {24};
BOOST_DECIMAL_INLINE_CONSTEXPR_VARIABLE std::size_t large_compare_words {200};

// Words for a value of at most the given bits times 5^max_exp, as 1189 / 512 > log2(5)
constexpr auto exact_compare_words(const int bits, const int max_exp) noexcept -> std::size_t
{
    return static_cast<std::size_t>((bits + 1 + max_exp * 1189 / 512) / 64 + 1);
}

static_assert(exact_compare_words(128, max_small_compare_exp) <= small_compare_words,
              "The small compare needs more words");

// The sign of sig * 10^q - m * 2^e, for exponents of floating-point values, as q - e must not overflow. The words hold
// sig * 5^q, or for q < 0 m * 5^-q, which gives the opposite sign. exact_compare_words gives the capacity they need.
BOOST_DECIMAL_NO_INLINE BOOST_DECIMAL_CXX20_CONSTEXPR auto compare_exact_words(std::uint64_t* value_words,
                                                                               const std::size_t capacity,
                                                                               const std::int64_t q,
                                                                               const int128::uint128_t sig,
                                                                               const int128::uint128_t m,
                                                                               const std::int64_t e) noexcept -> int
{
    // One value chosen from sig and m would go through memory, where GCC loads its two halves with one 16-byte load,
    // which waits on the 8-byte stores
    if (q >= 0)
    {
        big_uint value {value_words, capacity, sig};
        value.mul_pow5(q);
        return value.compare_shifted(m, q - e);
    }
    big_uint value {value_words, capacity, m};
    value.mul_pow5(-q);
    return -value.compare_shifted(sig, e - q);
}

// The same with the words on the stack. It is not inline, because it runs only next to a boundary.
template <std::size_t capacity = small_compare_words>
BOOST_DECIMAL_NO_INLINE BOOST_DECIMAL_CXX20_CONSTEXPR auto compare_exact(const std::int64_t q,
                                                                         const int128::uint128_t sig,
                                                                         const int128::uint128_t m,
                                                                         const std::int64_t e) noexcept -> int
{
    std::uint64_t value_words[capacity];
    return compare_exact_words(value_words, capacity, q, sig, m, e);
}

} // namespace fast_float
} // namespace detail
} // namespace decimal
} // namespace boost

#endif // BOOST_DECIMAL_DETAIL_FAST_FLOAT_BIG_UINT_HPP
