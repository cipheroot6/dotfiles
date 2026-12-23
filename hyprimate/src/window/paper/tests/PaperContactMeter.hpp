#pragma once

// Compiled only into the opt-in synthetic WASM guest. These are diagnostic
// work units, not a production budget or a conversion from work to fuel.
#include <cstddef>
#include <cstdint>

namespace hyprimate::paper::contact_meter {
    enum Category : unsigned { Bounds, Sort, Prune, Candidate, Residual, Ccd, Root, Update, Categories };
    struct Receipt {
        std::uint64_t units[Categories]{};
        std::uint64_t comparisons = 0, total = 0, rejected = 0, limit = 0;
        std::uint32_t nodes = 0, faces = 0, edges = 0, solves = 0;
        std::uint32_t phase = 0, iteration = 0, stage = 0, sweep = 0;
        std::uint32_t vf_sweeps = 0, ee_sweeps = 0;
        bool enabled = false, active = false, cut = false;
    };
    inline Receipt receipt;

    inline bool debit(Category category, std::uint64_t amount = 1) {
        auto &r = receipt;
        if (!r.active) return true;
        if (r.cut) return false;
        if (r.limit && amount > r.limit - r.total) {
            r.cut = true;
            r.stage = static_cast<std::uint32_t>(category) + 1;
            r.rejected = amount;
            return false;
        }
        r.units[category] += amount;
        r.total += amount;
        return true;
    }
    inline std::uint64_t sort_charge(std::size_t count) {
        std::uint64_t levels = 0;
        for (auto n = count; n > 1; n = (n + 1) / 2) ++levels;
        // A reproducible diagnostic precharge, not an implementation-independent
        // upper bound for std::sort. Actual comparisons are recorded separately.
        return 2 * static_cast<std::uint64_t>(count) * levels;
    }
    struct Scope {
        Scope(std::size_t nodes, std::size_t faces, std::size_t edges) {
            auto &r = receipt;
            r.active = r.enabled;
            if (!r.enabled || r.cut) return;
            r.nodes = static_cast<std::uint32_t>(nodes);
            r.faces = static_cast<std::uint32_t>(faces);
            r.edges = static_cast<std::uint32_t>(edges);
            ++r.solves;
        }
        ~Scope() { receipt.active = false; }
    };
}
