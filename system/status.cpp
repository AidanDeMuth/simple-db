#include <status.hh>

std::string vformat(const char *fmt, va_list args) {
    char buf[256];
    vsnprintf(buf, sizeof(buf), fmt, args);
    return buf;
}

Status::Status(Code code, const char *file, int line, const char *func, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    if (code != Status::Code::OK) {
        frames.push_back({code, vformat(fmt, args), file, line, func});
    }
    va_end(args);
}
Status::~Status() {}

Status::Code Status::getCode() {
    if (this->frames.empty()) { return Status::Code::OK; }
    
    return this->frames.back().code;
}
bool Status::is(Code c) {
    return (c == getCode());
}
bool Status::ok() {
    return (getCode() == Status::Code::OK);
}
void Status::describe() {
    if (is(Status::Code::OK)) {
        fprintf(stdout, "OK\n");
        return;
    }

    fprintf(stdout, "Error Call Stack:\n");
    for (Frame &f : this->frames) {
        fprintf(stdout, "Error Code %d %s %s:%d: %s\n",
                (int) f.code, f.file, f.func, f.line, f.msg.c_str());
    }
}

Status &Status::addFrame(Code code, const char *file, int line, const char *func, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    frames.push_back({code, vformat(fmt, args), file, line, func});
    va_end(args);
    return *this;
}