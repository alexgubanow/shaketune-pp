#include "file_descriptor.hpp"

#include <sys/epoll.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <span>
#include <system_error>

namespace shaketune {
namespace {

constexpr std::uint32_t kStopEvent = 1;

}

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

StopRequested::StopRequested() : std::runtime_error("stopped before the test was done") {}

ReadinessWaiter::ReadinessWaiter(const FileDescriptor& watched)
    : epoll_(::epoll_create1(EPOLL_CLOEXEC)) {
    if (epoll_.get() < 0) {
        throw_system_error("cannot create an epoll instance");
    }
    watch(watched, false);
}

void ReadinessWaiter::stop_when_readable(const FileDescriptor& stop) {
    watch(stop, true);
}

void ReadinessWaiter::watch(const FileDescriptor& descriptor, bool is_stop) {
    epoll_event interest{};
    interest.events = EPOLLIN;
    interest.data.u32 = is_stop ? kStopEvent : 0;
    if (::epoll_ctl(epoll_.get(), EPOLL_CTL_ADD, descriptor.get(), &interest) != 0) {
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
        std::array<epoll_event, 2> events{};
        const int ready_count =
            ::epoll_wait(epoll_.get(), events.data(), static_cast<int>(events.size()),
                         remaining.count() > 0 ? static_cast<int>(remaining.count()) : 0);
        if (ready_count >= 0) {
            const std::span<const epoll_event> ready =
                std::span(events).first(static_cast<std::size_t>(ready_count));
            if (std::ranges::any_of(
                    ready, [](const epoll_event& event) { return event.data.u32 == kStopEvent; })) {
                throw StopRequested();
            }
            return ready_count > 0;
        }
        if (errno != EINTR) {
            throw_system_error("cannot wait for data");
        }
    }
}

}
