#pragma once
#include <malloc.h>
#include <cstring>
#include <cstdint>
#include <cassert>

#ifndef _CRT_WIDE
#define _CRT_WIDE(s) s
#endif

#ifndef _wassert
#define _wassert(expr, file, line) __assert_fail(expr, file, line, __func__)
#endif
