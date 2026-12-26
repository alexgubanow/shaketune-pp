#pragma once
#include <chrono>
#include <stdexcept>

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

class StopRequested : public std::runtime_error {
public:
    StopRequested();
};

class ReadinessWaiter {
public:
    explicit ReadinessWaiter(const FileDescriptor& watched);
    bool wait_until_readable(std::chrono::milliseconds timeout) const;
    void wait_until_readable() const;
    void stop_when_readable(const FileDescriptor& stop);

private:
    void watch(const FileDescriptor& descriptor, bool is_stop);

    FileDescriptor epoll_;
};

[[noreturn]] void throw_system_error(const char* action);

}
