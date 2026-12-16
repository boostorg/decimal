// Copyright 2026 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// Automatic and manual argument indexing cannot be mixed. The parser reports it through the parse
// context, and with a literal format string that is a compile error, as it is for the builtin integers.

#include <boost/decimal/detail/int128/format.hpp>
#include <format>

int main()
{
    const auto text {std::format("{:{1}}", boost::int128::uint128 {65U}, 8)};

    return static_cast<int>(text.size());
}
