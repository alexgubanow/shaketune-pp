#include "shaper.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <numeric>
#include <span>
#include <stdexcept>
#include <utility>

namespace shaketune {
namespace {

constexpr std::size_t kMaxImpulses = 5;
constexpr double kShaperVibrationReduction = 20.0;
constexpr double kMaxShaperFrequencyHz = 150.0;
constexpr double kShaperFrequencyStepHz = 0.2;
constexpr double kSmoothingForMaxAcceleration = 0.12;
constexpr double kAccelerationForSmoothing = 5000.0;
constexpr double kMaxPerformanceVibrations = 0.05;
constexpr double kNoticeableVibrations = 0.005;
constexpr std::array<double, 3> kTestedDampingRatios{0.075, 0.1, 0.15};

struct ImpulseSequence {
    std::size_t count = 0;
    std::array<double, kMaxImpulses> amplitude{};
    std::array<double, kMaxImpulses> time{};

    double total_amplitude() const {
        return std::accumulate(amplitude.begin(), amplitude.end(), 0.0);
    }
};

ImpulseSequence make_zv(double frequency, double damping) {
    const double damped_ratio = std::sqrt(1.0 - damping * damping);
    return {2,
            {1.0, std::exp(-damping * std::numbers::pi / damped_ratio)},
            {0.0, 0.5 / (frequency * damped_ratio)}};
}

ImpulseSequence make_mzv(double frequency, double damping) {
    const double damped_ratio = std::sqrt(1.0 - damping * damping);
    const double decay = std::exp(-0.75 * damping * std::numbers::pi / damped_ratio);
    const double period = 1.0 / (frequency * damped_ratio);
    const double outer = 1.0 - 1.0 / std::numbers::sqrt2;
    const double inner = std::numbers::sqrt2 - 1.0;
    const double sum = 2.0 * outer + inner;
    return {3,
            {outer / sum, inner / sum * decay, outer / sum * decay * decay},
            {0.0, 0.375 * period, 0.75 * period}};
}

ImpulseSequence make_ei(double frequency, double damping) {
    constexpr double tolerance = 1.0 / kShaperVibrationReduction;
    const double period = 1.0 / (frequency * std::sqrt(1.0 - damping * damping));
    const double first_amplitude =
        (0.24968 + 0.24961 * tolerance) +
        ((0.80008 + 1.23328 * tolerance) + (0.49599 + 3.17316 * tolerance) * damping) * damping;
    const double last_amplitude =
        (0.25149 + 0.21474 * tolerance) +
        ((-0.83249 + 1.41498 * tolerance) + (0.85181 - 4.90094 * tolerance) * damping) * damping;
    const double middle_time = 0.4999 + (((0.46159 + 8.57843 * tolerance) * tolerance) +
                                         (((4.26169 - 108.644 * tolerance) * tolerance) +
                                          ((1.75601 + 336.989 * tolerance) * tolerance) * damping) *
                                             damping) *
                                            damping;
    return {3,
            {first_amplitude, 1.0 - first_amplitude - last_amplitude, last_amplitude},
            {0.0, middle_time * period, period}};
}

struct ImpulsePolynomials {
    std::array<double, 4> time;
    std::array<double, 4> amplitude;
};

double evaluate_cubic(const std::array<double, 4>& coefficients, double x) {
    return ((coefficients[3] * x + coefficients[2]) * x + coefficients[1]) * x + coefficients[0];
}

ImpulseSequence from_damping_polynomials(double frequency, double damping,
                                         std::span<const ImpulsePolynomials> impulses) {
    ImpulseSequence shaper{impulses.size(), {}, {}};
    for (std::size_t i = 0; i < impulses.size(); ++i) {
        shaper.time[i] = evaluate_cubic(impulses[i].time, damping) / frequency;
        shaper.amplitude[i] = evaluate_cubic(impulses[i].amplitude, damping);
    }
    return shaper;
}

ImpulseSequence make_two_hump_ei(double frequency, double damping) {
    static constexpr std::array<ImpulsePolynomials, 4> impulses{{
        {{0.0, 0.0, 0.0, 0.0}, {0.16054, 0.76699, 2.26560, -1.22750}},
        {{0.49890, 0.16270, -0.54262, 6.16180}, {0.33911, 0.45081, -2.58080, 1.73650}},
        {{0.99748, 0.18382, -1.58270, 8.17120}, {0.34089, -0.61533, -0.68765, 0.42261}},
        {{1.49920, -0.09297, -0.28338, 1.85710}, {0.15997, -0.60246, 1.00280, -0.93145}},
    }};
    return from_damping_polynomials(frequency, damping, impulses);
}

ImpulseSequence make_three_hump_ei(double frequency, double damping) {
    static constexpr std::array<ImpulsePolynomials, 5> impulses{{
        {{0.0, 0.0, 0.0, 0.0}, {0.11275, 0.76632, 3.29160, -1.44380}},
        {{0.49974, 0.23834, 0.44559, 12.4720}, {0.23698, 0.61164, -2.57850, 4.85220}},
        {{0.99849, 0.29808, -2.36460, 23.3990}, {0.30008, -0.19062, -2.14560, 0.13744}},
        {{1.49870, 0.10306, -2.01390, 17.0320}, {0.23775, -0.73297, 0.46885, -2.08650}},
        {{1.99960, -0.28231, 0.61536, 5.40450}, {0.11244, -0.45439, 0.96382, -1.46000}},
    }};
    return from_damping_polynomials(frequency, damping, impulses);
}

struct ShaperDefinition {
    std::string_view name;
    double min_frequency_hz;
    ImpulseSequence (*make)(double frequency, double damping);
};

constexpr std::array<ShaperDefinition, 5> kShaperDefinitions{
    {{"zv", 21.0, make_zv},
     {"mzv", 23.0, make_mzv},
     {"ei", 29.0, make_ei},
     {"2hump_ei", 39.0, make_two_hump_ei},
     {"3hump_ei", 48.0, make_three_hump_ei}}};

double smoothing_at_acceleration(const ImpulseSequence& shaper, double acceleration,
                                 double square_corner_velocity) {
    const double total = shaper.total_amplitude();
    const double half_acceleration = acceleration * 0.5;
    const double mean_time = std::inner_product(shaper.amplitude.begin(), shaper.amplitude.end(),
                                                shaper.time.begin(), 0.0) /
                             total;
    double corner_offset = 0.0;
    double reversal_offset = 0.0;
    for (std::size_t i = 0; i < shaper.count; ++i) {
        const double delay = shaper.time[i] - mean_time;
        if (delay >= 0.0) {
            corner_offset +=
                shaper.amplitude[i] * (square_corner_velocity + half_acceleration * delay) * delay;
        }
        reversal_offset += shaper.amplitude[i] * half_acceleration * delay * delay;
    }
    return std::max(corner_offset * std::numbers::sqrt2, reversal_offset) / total;
}

double max_acceleration(const ImpulseSequence& shaper, double square_corner_velocity) {
    const auto is_smooth_enough = [&](double acceleration) {
        return smoothing_at_acceleration(shaper, acceleration, square_corner_velocity) <=
               kSmoothingForMaxAcceleration;
    };
    if (!is_smooth_enough(1e-9)) {
        return 0.0;
    }
    double accepted = 1.0;
    double rejected = 1.0;
    while (!is_smooth_enough(accepted)) {
        rejected = accepted;
        accepted *= 0.5;
    }
    if (accepted == rejected) {
        while (is_smooth_enough(rejected)) {
            rejected *= 2.0;
        }
    }
    while (rejected - accepted > 1e-8) {
        const double middle = (accepted + rejected) * 0.5;
        (is_smooth_enough(middle) ? accepted : rejected) = middle;
    }
    return accepted;
}

double passed_vibration_share(const ImpulseSequence& shaper, double total_amplitude, double damping,
                              double frequency_hz) {
    const double omega = 2.0 * std::numbers::pi * frequency_hz;
    const double damped_omega = omega * std::sqrt(1.0 - damping * damping);
    double sine_sum = 0.0;
    double cosine_sum = 0.0;
    for (std::size_t i = 0; i < shaper.count; ++i) {
        const double weight =
            shaper.amplitude[i] *
            std::exp(-damping * omega * (shaper.time[shaper.count - 1] - shaper.time[i]));
        sine_sum += weight * std::sin(damped_omega * shaper.time[i]);
        cosine_sum += weight * std::cos(damped_omega * shaper.time[i]);
    }
    return std::sqrt(sine_sum * sine_sum + cosine_sum * cosine_sum) / total_amplitude;
}

struct ReducibleVibrations {
    std::vector<double> frequency_hz;
    std::vector<double> density;
    double threshold = 0.0;
    double total_above_threshold = 0.0;
};

ReducibleVibrations select_reducible_vibrations(const Spectrum& spectrum, double max_frequency_hz) {
    ReducibleVibrations selected;
    double highest = 0.0;
    for (std::size_t i = 0;
         i < spectrum.frequency_hz.size() && spectrum.frequency_hz[i] <= max_frequency_hz; ++i) {
        highest = std::max(highest, spectrum.density_sum[i]);
    }
    selected.threshold = highest / kShaperVibrationReduction;
    for (std::size_t i = 0;
         i < spectrum.frequency_hz.size() && spectrum.frequency_hz[i] <= max_frequency_hz; ++i) {
        const double density = spectrum.density_sum[i];
        if (density > selected.threshold) {
            selected.frequency_hz.push_back(spectrum.frequency_hz[i]);
            selected.density.push_back(density);
            selected.total_above_threshold += density - selected.threshold;
        }
    }
    if (!(selected.total_above_threshold > 0.0)) {
        throw std::runtime_error("the recording has no vibrations to analyse");
    }
    return selected;
}

double worst_remaining_vibrations(const ImpulseSequence& shaper,
                                  const ReducibleVibrations& vibrations) {
    const double total_amplitude = shaper.total_amplitude();
    double worst = 0.0;
    for (const double damping : kTestedDampingRatios) {
        double remaining = 0.0;
        for (std::size_t i = 0; i < vibrations.density.size(); ++i) {
            const double passed = passed_vibration_share(shaper, total_amplitude, damping,
                                                         vibrations.frequency_hz[i]);
            remaining += std::max(passed * vibrations.density[i] - vibrations.threshold, 0.0);
        }
        worst = std::max(worst, remaining / vibrations.total_above_threshold);
    }
    return worst;
}

double klipper_score(double smoothing, double vibrations) {
    return smoothing * (std::pow(vibrations, 1.5) + vibrations * 0.2 + 0.01);
}

std::vector<ShaperFit> try_frequencies_from_high_to_low(const ShaperDefinition& definition,
                                                        const ReducibleVibrations& vibrations,
                                                        const ShaperFitOptions& options) {
    std::vector<ShaperFit> tried;
    const double range = kMaxShaperFrequencyHz - definition.min_frequency_hz;
    const std::size_t step_count =
        static_cast<std::size_t>(std::ceil(range / kShaperFrequencyStepHz));
    for (std::size_t step = step_count; step-- > 0;) {
        const double frequency =
            definition.min_frequency_hz + static_cast<double>(step) * kShaperFrequencyStepHz;
        const ImpulseSequence shaper = definition.make(frequency, options.damping_ratio);
        const double smoothing = smoothing_at_acceleration(shaper, kAccelerationForSmoothing,
                                                           options.square_corner_velocity);
        if (options.max_smoothing && smoothing > *options.max_smoothing && !tried.empty()) {
            break;
        }
        const double remaining = worst_remaining_vibrations(shaper, vibrations);
        tried.push_back(
            {.name = definition.name,
             .frequency_hz = frequency,
             .remaining_vibrations_share = remaining,
             .smoothing = smoothing,
             .score = klipper_score(smoothing, remaining),
             .max_acceleration = max_acceleration(shaper, options.square_corner_velocity),
             .passed_share_by_frequency = {}});
    }
    return tried;
}

ShaperFit select_fit(const std::vector<ShaperFit>& tried, bool stopped_at_max_smoothing) {
    const ShaperFit& least_vibrations =
        *std::ranges::min_element(tried, {}, &ShaperFit::remaining_vibrations_share);
    if (stopped_at_max_smoothing) {
        return least_vibrations;
    }
    const double acceptable_vibrations = least_vibrations.remaining_vibrations_share * 1.1 + 0.0005;
    const ShaperFit* selected = &least_vibrations;
    for (std::size_t i = tried.size(); i-- > 0;) {
        if (tried[i].remaining_vibrations_share < acceptable_vibrations &&
            tried[i].score < selected->score) {
            selected = &tried[i];
        }
    }
    return *selected;
}

bool is_clearly_better(const ShaperFit& candidate, const ShaperFit& current) {
    const bool much_better_score = candidate.score * 1.2 < current.score;
    const bool better_score_and_smoothing =
        candidate.score * 1.05 < current.score && candidate.smoothing * 1.1 < current.smoothing;
    return much_better_score || better_score_and_smoothing;
}

bool has_noticeably_less_vibrations_and_less_smoothing(const ShaperFit& candidate,
                                                       const ShaperFit& current) {
    return candidate.remaining_vibrations_share + kNoticeableVibrations <
               current.remaining_vibrations_share &&
           candidate.smoothing < current.smoothing;
}

std::optional<std::size_t> find_performance_index(const std::vector<ShaperFit>& fits,
                                                  std::size_t low_vibration_index) {
    std::optional<std::size_t> fastest;
    for (std::size_t i = 0; i < fits.size(); ++i) {
        const bool is_faster =
            !fastest || fits[i].max_acceleration > fits[*fastest].max_acceleration;
        if (fits[i].remaining_vibrations_share < kMaxPerformanceVibrations && is_faster) {
            fastest = i;
        }
    }
    if (fastest && *fastest != low_vibration_index &&
        fits[*fastest].max_acceleration >= fits[low_vibration_index].max_acceleration) {
        return fastest;
    }
    return std::nullopt;
}

std::vector<double> worst_passed_shares(const ImpulseSequence& shaper,
                                        const std::vector<double>& frequency_hz) {
    const double total_amplitude = shaper.total_amplitude();
    std::vector<double> shares;
    for (const double frequency : frequency_hz) {
        double worst = 0.0;
        for (const double damping : kTestedDampingRatios) {
            worst = std::max(worst,
                             passed_vibration_share(shaper, total_amplitude, damping, frequency));
        }
        shares.push_back(worst);
    }
    return shares;
}

}

ShaperRecommendation recommend_shaper(const Spectrum& normalized_spectrum,
                                      const ShaperFitOptions& options) {
    const ReducibleVibrations vibrations = select_reducible_vibrations(
        normalized_spectrum, std::max(options.max_frequency_hz, kMaxShaperFrequencyHz));
    ShaperRecommendation recommendation;
    std::vector<ShaperFit>& fits = recommendation.fits;
    std::size_t& best = recommendation.low_vibration_index;

    for (std::size_t index = 0; index < kShaperDefinitions.size(); ++index) {
        const ShaperDefinition& definition = kShaperDefinitions[index];
        const std::vector<ShaperFit> tried =
            try_frequencies_from_high_to_low(definition, vibrations, options);
        const bool stopped_at_max_smoothing =
            tried.back().frequency_hz > definition.min_frequency_hz;
        fits.push_back(select_fit(tried, stopped_at_max_smoothing));
        if (is_clearly_better(fits[index], fits[best])) {
            best = index;
        }
        for (std::size_t i = tried.size(); i-- > 0;) {
            if (has_noticeably_less_vibrations_and_less_smoothing(tried[i], fits[best])) {
                fits[index] = tried[i];
                best = index;
            }
        }
    }

    const bool plain_zv_won = best == 0;
    for (std::size_t index = 1; plain_zv_won && index < fits.size(); ++index) {
        if (fits[index].remaining_vibrations_share * 1.1 < fits[0].remaining_vibrations_share) {
            best = index;
            break;
        }
    }

    recommendation.performance_index = find_performance_index(fits, best);
    for (std::size_t index = 0; index < fits.size(); ++index) {
        const ImpulseSequence shaper =
            kShaperDefinitions[index].make(fits[index].frequency_hz, options.damping_ratio);
        fits[index].passed_share_by_frequency =
            worst_passed_shares(shaper, normalized_spectrum.frequency_hz);
    }
    return recommendation;
}

}
