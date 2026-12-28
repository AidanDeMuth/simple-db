#pragma once

#define CHECK(cond, ...) \
        do { \
            if (!(cond)) { \
                fprintf(stderr, "%s %s:%d: CHECK failed: %s (", \
                        __FILE__, __func__, __LINE__, #cond); \
                fprintf(stderr, __VA_ARGS__); \
                fprintf(stderr, ")\n)"); \
                abort(); \
            } \
        } while (0)  
