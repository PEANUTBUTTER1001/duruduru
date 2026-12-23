#pragma once
#include <windows.h>

#include <cstdio>
#include <string>
inline int g_fail = 0, g_count = 0;
#define CHECK(x) (++g_count, (x) ? (void)0 : (void)(++g_fail, std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x)))
inline int report(const char* name) {
    std::printf("%s: %d checks, %d failed\n", name, g_count, g_fail);
    return g_fail ? 1 : 0;
}
