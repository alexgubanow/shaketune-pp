#include "spectrum.hpp"

#include <pocketfft_hdronly.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <functional>
#include <numeric>
#include <span>
#include <stdexcept>
#include <utility>

namespace shaketune {
namespace {

constexpr double kMinSegmentSeconds = 0.5;
constexpr double kKaiserBeta = 6.0;
constexpr double kNoiseFadeOutBelowHz = 10.0;
constexpr double kZeroDivisionGuardHz = 0.1;

std::vector<double> kaiser_window(std::size_t size) {
    std::vector<double> window(size);
    const double peak = std::cyl_bessel_i(0.0, kKaiserBeta);
    for (std::size_t i = 0; i < size; ++i) {
        const double position = 2.0 * static_cast<double>(i) / static_cast<double>(size - 1) - 1.0;
        const double height = std::sqrt(std::max(0.0, 1.0 - position * position));
        window[i] = std::cyl_bessel_i(0.0, kKaiserBeta * height) / peak;
    }
    return window;
}

double sampling_rate(const AccelerometerRecording& recording) {
    const std::vector<double>& time = recording.time_seconds;
    if (time.size() < 2 || !(time.back() > time.front())) {
        throw std::runtime_error("the recording has no usable samples");
    }
    return static_cast<double>(time.size()) / (time.back() - time.front());
}

std::size_t segment_size(double rate, std::size_t sample_count) {
    const double min_size = rate * kMinSegmentSeconds - 1.0;
    if (min_size < 1.0) {
        throw std::runtime_error("the sampling rate is too low");
    }
    const std::size_t size = std::size_t{1} << std::bit_width(static_cast<std::size_t>(min_size));
    if (sample_count <= size) {
        throw std::runtime_error("the recording is too short");
    }
    return size;
}

void normalize_density(std::vector<double>& density, const std::vector<double>& frequency_hz) {
    for (std::size_t i = 0; i < density.size(); ++i) {
        const double divisor = frequency_hz[i] + kZeroDivisionGuardHz;
        density[i] /= divisor;
        if (frequency_hz[i] < kNoiseFadeOutBelowHz) {
            density[i] *= std::exp(1.0 - std::pow(kNoiseFadeOutBelowHz / divisor, 2));
        }
    }
}

}

Spectrum compute_welch_spectrum(const AccelerometerRecording& recording,
                                std::size_t steps_per_window) {
    const std::size_t sample_count = recording.time_seconds.size();
    const double rate = sampling_rate(recording);
    const std::size_t size = segment_size(rate, sample_count);
    const std::size_t step = size / steps_per_window;
    const std::size_t segment_count = (sample_count - size) / step + 1;
    const std::size_t bin_count = size / 2 + 1;
    const std::vector<double> window = kaiser_window(size);
    const double window_energy =
        std::inner_product(window.begin(), window.end(), window.begin(), 0.0);
    const double density_scale = 1.0 / (rate * window_energy);

    Spectrum spectrum;
    spectrum.density_sum.assign(bin_count, 0.0);
    spectrum.spectrogram.power_by_segment_and_frequency.assign(segment_count * bin_count, 0.0);
    for (std::size_t bin = 0; bin < bin_count; ++bin) {
        spectrum.frequency_hz.push_back(static_cast<double>(bin) * rate /
                                        static_cast<double>(size));
    }
    for (std::size_t segment = 0; segment < segment_count; ++segment) {
        spectrum.spectrogram.segment_time_seconds.push_back(
            static_cast<double>(segment * step + size / 2) / rate);
    }

    std::vector<double> windowed(size);
    std::vector<std::complex<double>> transformed(bin_count);
    for (std::size_t axis = 0; axis < 3; ++axis) {
        std::vector<double>& density = spectrum.density_xyz[axis];
        density.assign(bin_count, 0.0);
        for (std::size_t segment = 0; segment < segment_count; ++segment) {
            const std::span<const double> samples =
                std::span<const double>(recording.acceleration_xyz[axis])
                    .subspan(segment * step, size);
            const double mean =
                std::reduce(samples.begin(), samples.end()) / static_cast<double>(size);
            for (std::size_t i = 0; i < size; ++i) {
                windowed[i] = window[i] * (samples[i] - mean);
            }
            pocketfft::r2c({size}, {sizeof(double)}, {sizeof(std::complex<double>)}, 0,
                           pocketfft::FORWARD, windowed.data(), transformed.data(), 1.0);
            for (std::size_t bin = 0; bin < bin_count; ++bin) {
                const bool has_mirrored_bin = bin != 0 && bin != bin_count - 1;
                const double real = transformed[bin].real();
                const double imaginary = transformed[bin].imag();
                const double power = (real * real + imaginary * imaginary) * density_scale *
                                     (has_mirrored_bin ? 2.0 : 1.0);
                spectrum.spectrogram.power_by_segment_and_frequency[segment * bin_count + bin] +=
                    power;
                density[bin] += power / static_cast<double>(segment_count);
            }
        }
        std::transform(density.begin(), density.end(), spectrum.density_sum.begin(),
                       spectrum.density_sum.begin(), std::plus<double>());
    }
    return spectrum;
}

void Spectrum::normalize_to_frequencies() {
    normalize_density(density_sum, frequency_hz);
    for (std::vector<double>& density : density_xyz) {
        normalize_density(density, frequency_hz);
    }
}

void Spectrum::drop_frequencies_above(double max_frequency_hz) {
    const std::size_t old_bin_count = frequency_hz.size();
    std::erase_if(frequency_hz,
                  [max_frequency_hz](double frequency) { return frequency > max_frequency_hz; });
    const std::size_t bin_count = frequency_hz.size();
    density_sum.resize(bin_count);
    for (std::vector<double>& density : density_xyz) {
        density.resize(bin_count);
    }

    std::vector<double> kept_power;
    const std::span<const double> power(spectrogram.power_by_segment_and_frequency);
    for (std::size_t segment = 0; segment < spectrogram.segment_time_seconds.size(); ++segment) {
        const std::span<const double> kept = power.subspan(segment * old_bin_count, bin_count);
        kept_power.insert(kept_power.end(), kept.begin(), kept.end());
    }
    spectrogram.power_by_segment_and_frequency = std::move(kept_power);
}

}
