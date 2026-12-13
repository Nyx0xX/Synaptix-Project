#pragma once

#ifdef _DEBUG

#include <cstdio>
#include <cstdlib>
#include <intrin.h>

#define SYN_ASSERT(expr)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(expr))                                                                                                   \
        {                                                                                                              \
            std::fprintf(stderr, "%s(%d): assertion failed: %s\n", __FILE__, __LINE__, #expr);                         \
            __debugbreak();                                                                                            \
            std::abort();                                                                                              \
        }                                                                                                              \
    } while (false)

#define SYN_VERIFY(expr) SYN_ASSERT(expr)

#else

#define SYN_ASSERT(expr)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        (void)sizeof(!(expr));                                                                                         \
    } while (false)

#define SYN_VERIFY(expr)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        (void)(expr);                                                                                                  \
    } while (false)

#endif
