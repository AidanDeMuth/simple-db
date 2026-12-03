#include <status.hh>

Status::Status(Code code, std::string msg, const char *file, int line, const char *func) {
    if (code != Status::Code::OK) {
        frames.push_back({code, msg, file, line, func});
    }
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

Status &Status::addFrame(Code code, std::string msg, const char *file, int line, const char *func) {
    frames.push_back({code, msg, file, line, func});
    return *this;
}