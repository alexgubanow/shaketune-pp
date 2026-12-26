#include "file_descriptor.hpp"

#include <sys/epoll.h>
#include <unistd.h>

#include <cerrno>
#include <system_error>

namespace shaketune {

void throw_system_error(const char* action) {
    throw std::system_error(errno, std::generic_category(), action);
}

FileDescriptor::FileDescriptor(int descriptor) : descriptor_(descriptor) {}

FileDescriptor::~FileDescriptor() {
    if (descriptor_ >= 0) {
        ::close(descriptor_);
    }
}

int FileDescriptor::get() const {
    return descriptor_;
}

ReadinessWaiter::ReadinessWaiter(const FileDescriptor& watched)
    : epoll_(::epoll_create1(EPOLL_CLOEXEC)) {
    if (epoll_.get() < 0) {
        throw_system_error("cannot create an epoll instance");
    }
    epoll_event interest{};
    interest.events = EPOLLIN;
    if (::epoll_ctl(epoll_.get(), EPOLL_CTL_ADD, watched.get(), &interest) != 0) {
        throw_system_error("cannot watch a file descriptor");
    }
}

void ReadinessWaiter::wait_until_readable() const {
    while (!wait_until_readable(std::chrono::hours(1))) {
    }
}

bool ReadinessWaiter::wait_until_readable(std::chrono::milliseconds timeout) const {
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + timeout;
    while (true) {
        const std::chrono::milliseconds remaining = std::chrono::ceil<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now());
        epoll_event event{};
        const int ready_count =
            ::epoll_wait(epoll_.get(), &event, 1,
                         remaining.count() > 0 ? static_cast<int>(remaining.count()) : 0);
        if (ready_count >= 0) {
            return ready_count > 0;
        }
        if (errno != EINTR) {
            throw_system_error("cannot wait for data");
        }
    }
}

}
