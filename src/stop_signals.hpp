#pragma once
#include <csignal>

#include "file_descriptor.hpp"

namespace shaketune {

class PostponedStopSignals {
public:
    PostponedStopSignals();
    ~PostponedStopSignals();
    PostponedStopSignals(const PostponedStopSignals&) = delete;
    PostponedStopSignals& operator=(const PostponedStopSignals&) = delete;

    const FileDescriptor& readable_when_stopped() const;

private:
    sigset_t stop_signals_;
    sigset_t usual_mask_;
    FileDescriptor signals_;
};

}
