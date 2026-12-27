#pragma once

#include <string>
#include <vector>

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
    Status(Code c, std::string msg, const char *file, int line, const char *func);
    ~Status();

    Status::Code getCode();
    bool is(Code c);
    bool ok();
    void describe();

    Status &addFrame(Code c, std::string msg, const char *file, int line, const char *func);
private:
    std::vector<Frame> frames; /* Error chain. Empty means OK */
};

/* Creates  */
#define STATUS(code, msg) Status ((code), (msg), __FILE__, __LINE__, __func__)  
#define ADD_FRAME(s, code, msg) (s).addFrame((code), (msg), __FILE__, __LINE__, __func__)
