#include "stop_signals.hpp"

#include <sys/signalfd.h>

namespace shaketune {
namespace {

sigset_t interrupt_and_terminate() {
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    return signals;
}

}

PostponedStopSignals::PostponedStopSignals()
    : stop_signals_(interrupt_and_terminate()),
      usual_mask_(),
      signals_(::signalfd(-1, &stop_signals_, SFD_CLOEXEC)) {
    if (signals_.get() < 0) {
        throw_system_error("cannot watch for stop signals");
    }
    if (::sigprocmask(SIG_BLOCK, &stop_signals_, &usual_mask_) != 0) {
        throw_system_error("cannot postpone stop signals");
    }
}

PostponedStopSignals::~PostponedStopSignals() {
    ::sigprocmask(SIG_SETMASK, &usual_mask_, nullptr);
}

const FileDescriptor& PostponedStopSignals::readable_when_stopped() const {
    return signals_;
}

}
