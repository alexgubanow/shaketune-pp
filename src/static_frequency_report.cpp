#include "static_frequency_report.hpp"

#include <span>
#include <utility>

#include "numeric.hpp"

namespace shaketune {

StaticFrequencyReport analyze_static_frequency(const AccelerometerRecording& recording,
                                               const StaticFrequencyAnalysisSettings& settings) {
    Spectrum spectrum = compute_welch_spectrum(recording, settings.steps_per_window);
    spectrum.drop_frequencies_above(settings.max_frequency_hz);
    StaticFrequencyReport report{.frequency_hz = std::move(spectrum.frequency_hz),
                                 .spectrogram = std::move(spectrum.spectrogram),
                                 .energy_by_segment = {}};
    const std::span<const double> power = report.spectrogram.power_by_segment_and_frequency;
    const std::size_t frequencies = report.frequency_hz.size();
    for (std::size_t segment = 0; segment < report.spectrogram.segment_time_seconds.size();
         ++segment) {
        report.energy_by_segment.push_back(
            area_under(report.frequency_hz, power.subspan(segment * frequencies, frequencies)));
    }
    return report;
}

}
