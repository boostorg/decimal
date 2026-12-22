// Copyright 2026 Shen-Ta Hsieh
// Distributed under the Boost Software License, Version 1.0.
// https://www.boost.org/LICENSE_1_0.txt

// The cancellation or exit of a thread leaves operator>> and operator<< and does not end the program

#include <boost/decimal.hpp>

// The UBSan of GCC reports each catch of abi::__forced_unwind as a null reference
#if defined(__GLIBC__) && defined(__GLIBCXX__) && !defined(BOOST_DECIMAL_DISABLE_EXCEPTIONS) && \
    (!defined(UBSAN) || defined(__clang__))

#include <boost/core/lightweight_test.hpp>
#include <pthread.h>
#include <istream>
#include <ostream>
#include <streambuf>

using namespace boost::decimal;

// Ends the thread, which unwinds the stack as pthread_cancel does
class exit_buffer : public std::streambuf
{
private:
    auto underflow() -> int_type override { pthread_exit(nullptr); }
    auto overflow(int_type) -> int_type override { pthread_exit(nullptr); }
};

static void* read_value(void* stream)
{
    auto& in {*static_cast<std::iostream*>(stream)};
    in.unsetf(std::ios_base::skipws);
    decimal64_t value {};
    in >> value;
    return stream;
}

static void* write_value(void* stream)
{
    *static_cast<std::iostream*>(stream) << decimal64_t{1};
    return stream;
}

static void test(void* (*function)(void*))
{
    // The exception for badbit does not replace the cancellation
    for (const auto mask : {std::ios_base::goodbit, std::ios_base::badbit})
    {
        exit_buffer buffer;
        std::iostream stream {&buffer};
        stream.exceptions(mask);
        pthread_t thread {};
        void* returned {&stream};
        if (pthread_create(&thread, nullptr, function, &stream) != 0 || pthread_join(thread, &returned) != 0)
        {
            BOOST_ERROR("The thread did not run");
            return;
        }
        BOOST_TEST(returned == nullptr);
        BOOST_TEST(stream.bad());
    }
}

int main()
{
    test(read_value);
    test(write_value);
    return boost::report_errors();
}

#else

int main()
{
    return 0;
}

#endif
