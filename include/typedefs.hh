#pragma once

#include <cstdint>

/* Global Types */
using byte = unsigned char;
using int16 = std::int16_t;
using uint16 = std::uint16_t;
using int32 = std::int32_t;
using uint32 = std::uint32_t;
using long64 = long;
using float32 = float;

/* Other Types */
using pid = int32;
using tid = int32;


/* Global Definitions */
constexpr int32 SYSERR = -1; /* For system level errors (e.g. POSIX API) */