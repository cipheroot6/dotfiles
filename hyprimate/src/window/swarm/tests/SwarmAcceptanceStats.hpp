#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace swarm_acceptance {
    struct PixelStats {
        unsigned max = 0;
        unsigned p999 = 0;
        double mean = 0;
        double over2 = 0;
        double over5 = 0;
        double over8 = 0;
        std::size_t covered_native = 0;
        std::size_t covered_package = 0;
        std::size_t pixels = 0;
        bool native_empty = true;
    };

    inline PixelStats compare_rgba(std::span<const std::uint8_t> native,
                                   std::span<const std::uint8_t> package) {
        if (native.empty() || native.size() != package.size() || native.size() % 4 != 0)
            throw std::invalid_argument("RGBA inputs must have equal, nonempty, four-byte-aligned sizes");

        std::array<std::size_t, 256> histogram{};
        PixelStats stats;
        stats.pixels = native.size() / 4;
        std::uint64_t sum = 0;
        std::size_t over2 = 0, over5 = 0, over8 = 0;
        for (std::size_t i = 0; i < native.size(); i += 4) {
            unsigned difference = 0;
            for (std::size_t channel = 0; channel < 4; ++channel) {
                const int delta = static_cast<int>(native[i + channel]) - static_cast<int>(package[i + channel]);
                stats.native_empty &= native[i + channel] == 0;
                difference = std::max(difference, static_cast<unsigned>(delta < 0 ? -delta : delta));
            }
            ++histogram[difference];
            stats.max = std::max(stats.max, difference);
            sum += difference;
            over2 += difference > 2;
            over5 += difference > 5;
            over8 += difference > 8;
            stats.covered_native += native[i + 3] > 0;
            stats.covered_package += package[i + 3] > 0;
        }
        stats.mean = static_cast<double>(sum) / static_cast<double>(stats.pixels);
        stats.over2 = static_cast<double>(over2) / static_cast<double>(stats.pixels);
        stats.over5 = static_cast<double>(over5) / static_cast<double>(stats.pixels);
        stats.over8 = static_cast<double>(over8) / static_cast<double>(stats.pixels);
        const double target = 0.999 * static_cast<double>(stats.pixels);
        std::size_t cumulative = 0;
        for (std::size_t difference = 0; difference < histogram.size(); ++difference) {
            cumulative += histogram[difference];
            if (static_cast<double>(cumulative) >= target) {
                stats.p999 = static_cast<unsigned>(difference);
                break;
            }
        }
        return stats;
    }

    inline bool perceptual_gate(const PixelStats &stats) {
        return stats.max <= 8 && stats.mean <= 0.25 && stats.over5 <= 0.001 &&
            (!stats.native_empty || stats.max == 0);
    }

    inline double percentile(std::vector<double> samples, double q) {
        if (samples.empty() || !std::isfinite(q) || q < 0 || q > 1)
            throw std::invalid_argument("percentile requires samples and q in [0,1]");
        for (double sample : samples)
            if (!std::isfinite(sample) || sample < 0)
                throw std::invalid_argument("percentile samples must be finite and nonnegative");
        std::sort(samples.begin(), samples.end());
        return samples[std::min(samples.size() - 1, static_cast<std::size_t>(q * samples.size()))];
    }

    struct TimingStats { double p50, p95, p99; };

    inline TimingStats summarize(std::span<const double> samples) {
        if (samples.empty()) throw std::invalid_argument("timing samples must not be empty");
        std::vector<double> sorted(samples.begin(), samples.end());
        for (double sample : sorted)
            if (!std::isfinite(sample) || sample < 0)
                throw std::invalid_argument("timing samples must be finite and nonnegative");
        std::sort(sorted.begin(), sorted.end());
        const auto at = [&sorted](double q) {
            return sorted[std::min(sorted.size() - 1, static_cast<std::size_t>(q * sorted.size()))];
        };
        return {at(0.50), at(0.95), at(0.99)};
    }

    inline bool timing_pass(const TimingStats& native, const TimingStats& package) {
        const auto valid = [](const TimingStats& stats) {
            return std::isfinite(stats.p50) && stats.p50 >= 0 &&
                   std::isfinite(stats.p95) && stats.p95 >= 0 &&
                   std::isfinite(stats.p99) && stats.p99 >= 0;
        };
        return valid(native) && valid(package) && package.p50 <= native.p50 + 0.10 && package.p95 <= native.p95;
    }
}
