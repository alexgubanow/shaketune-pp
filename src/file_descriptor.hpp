#pragma once
#include <chrono>

namespace shaketune {

class FileDescriptor {
public:
    explicit FileDescriptor(int descriptor);
    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;
    ~FileDescriptor();
    int get() const;

private:
    int descriptor_;
};

class ReadinessWaiter {
public:
    explicit ReadinessWaiter(const FileDescriptor& watched);
    bool wait_until_readable(std::chrono::milliseconds timeout) const;
    void wait_until_readable() const;

private:
    FileDescriptor epoll_;
};

[[noreturn]] void throw_system_error(const char* action);

}
