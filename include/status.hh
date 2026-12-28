#pragma once

#include <string>
#include <vector>

#include <cstdarg>

class Status {
public:
    /* Error codes for the whole codebase */
    enum class Code {
        OK,
        // Files and Pages
        FileNotOpen, FileAlreadyExists, FileAlreadyOpen, InvalidPage, IOError, 
        // Buffer
        BufferFull, NegativePins, 
        // Records
        NotFound, InvalidSlot, EmptySlot, NoSpace, TooLarge, BufferTooSmall,
        // Pragmatic
        Corrupt
    };

    /* Each level up the call stack */
    struct Frame {
        Code code;
        std::string msg;
        const char *file;
        int line;
        const char *func;
    };

    Status() = default; // OK
    Status(Code c, const char *file, int line, const char *func, const char *fmt, ...);
    ~Status();

    Status::Code getCode();
    bool is(Code c);
    bool ok();
    void describe();

    Status &addFrame(Code c, const char *file, int line, const char *func, const char *fmt, ...);
private:
    std::vector<Frame> frames; /* Error chain. Empty means OK */
};

/* Creates */
#define STATUS(code, ...) Status ((code), __FILE__, __LINE__, __func__, __VA_ARGS__)  
#define ADD_FRAME(s, code, ...) (s).addFrame((code), __FILE__, __LINE__, __func__, __VA_ARGS__)
