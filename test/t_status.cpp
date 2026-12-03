#include <status.hh>
#include <assert.h>

void testStatus() {
    Status ok = Status();

    assert(ok.is(Status::Code::OK));
    assert(ok.getCode() == Status::Code::OK);
    assert(ok.ok());
    ok.describe();

    Status io = STATUS(Status::Code::IOError, "IOError");
    assert(io.is(Status::Code::IOError));
    assert(io.getCode() == Status::Code::IOError);
    io.describe();
}

int main() {
    testStatus();
}