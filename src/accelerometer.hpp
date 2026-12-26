#pragma once
#include <string_view>

#include "klipper_client.hpp"
#include "measurement_quality.hpp"
#include "recording.hpp"

namespace shaketune {

class AccelerometerStream {
public:
    AccelerometerStream(KlipperClient& klipper, std::string_view accelerometer);
    AccelerometerStream(const AccelerometerStream&) = delete;
    AccelerometerStream& operator=(const AccelerometerStream&) = delete;

    void wait_until_received(double print_time);
    AccelerometerRecording take_recording(double start_print_time, double end_print_time);
    void forget_losses();
    SampleLosses losses() const;

private:
    void store(const nlohmann::json& batch);

    KlipperClient& klipper_;
    AccelerometerRecording received_;
    SampleLosses losses_;
    SampleLosses forgotten_losses_;
};

}
