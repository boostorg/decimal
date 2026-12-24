// Copyright 2026 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// The parser stays constexpr: a literal format string with L, a dynamic width or c is checked
// when the program is compiled, so it has to be accepted there.

#include <boost/decimal/detail/int128/format.hpp>

#ifdef BOOST_DECIMAL_DETAIL_INT128_HAS_FORMAT

#include <format>

int main()
{
    const boost::int128::uint128 u {65U};
    const boost::int128::int128 i {-65};
    const int width {8};

    const auto a {std::format("{:L}", u)};
    const auto b {std::format("{:#012Lx}", i)};
    const auto c {std::format("{:{}}", u, width)};
    const auto d {std::format("{:<{}d}", i, width)};
    const auto e {std::format("{1:{0}}", width, u)};
    const auto f {std::format("{0:0{1}L}", i, width)};
    const auto g {std::format("{:c}", u)};
    const auto h {std::format("{:*^5c}", u)};
    const auto j {std::format("{:{}c}", u, width)};
    const auto k {std::format("{:+#05c}", u)};

    return a.empty() || b.empty() || c.empty() || d.empty() || e.empty() || f.empty() || g.empty() || h.empty() || j.empty() || k.empty() ? 1 : 0;
}

#else

int main()
{
    return 0;
}

#endif
