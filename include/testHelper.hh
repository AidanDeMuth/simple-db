#pragma once

#include <sys/wait.h>
#include <unistd.h>
#include <signal.h>

#include <assert.h>
#include <cerrno>

#define EXPECT_ABORT(...) \
    assert(TestHelper::wasAborted([&] { __VA_ARGS__; }))

class TestHelper {
    /* Sometimes we want to kill the app (ex... attempt to write corrupted data)
     * instead of throw an exception, so we need to be able to run the function
     * and check that it was killed with abort.
     */
public:
    template <typename F>
    static bool wasAborted(F&& fn) {
        pid_t id = fork();
        if (id == -1) { return false; }

        if (id == 0) { // in child process
            try { fn(); } catch (...) { _exit(1); }
            // If it didn't throw, the test failed. Exit the child process,
            // deal with it outside.
            _exit(0);
        }

        // parent
        int status;
        while (waitpid(id, &status, 0) == -1) {
            if (errno != EINTR) { return false; }
        }

        // return whether the process ended wth SIGABRT
        return WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT;
    }
};