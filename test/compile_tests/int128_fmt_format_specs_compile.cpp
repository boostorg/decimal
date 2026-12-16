// Copyright 2026 Matt Borland
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt
//
// The parser stays constexpr: with C++20 {fmt} checks a literal format string when the program is
// compiled, so L, a dynamic width and c have to be accepted there.

#define FMT_HEADER_ONLY
#include <boost/decimal/detail/int128/fmt_format.hpp>

#ifdef BOOST_DECIMAL_DETAIL_INT128_HAS_FMT_FORMAT

int main()
{
    const boost::int128::uint128 u {65U};
    const boost::int128::int128 i {-65};
    const int width {8};

    const auto a = fmt::format("{:L}", u);
    const auto b = fmt::format("{:#012Lx}", i);
    const auto c = fmt::format("{:{}}", u, width);
    const auto d = fmt::format("{:<{}d}", i, width);
    const auto e = fmt::format("{1:{0}}", width, u);
    const auto f = fmt::format("{0:0{1}L}", i, width);
    const auto g = fmt::format("{:c}", u);
    const auto h = fmt::format("{:*^5c}", u);
    const auto j = fmt::format("{:{}c}", u, width);
    const auto k = fmt::format("{:+#05c}", u);

    return a.empty() || b.empty() || c.empty() || d.empty() || e.empty() || f.empty() || g.empty() || h.empty() || j.empty() || k.empty() ? 1 : 0;
}

#else

int main()
{
    return 0;
}

#endif
