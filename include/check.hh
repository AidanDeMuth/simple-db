#pragma once

#define CHECK(cond, msg) \
        do { \
            if (!(cond)) { \
                fprintf(stderr, "%s:%d: CHECK failed: %s (%s)\n", \
                        __FILE__, __LINE__, #cond, msg); \
                abort(); \
            } \
        } while (0)  
