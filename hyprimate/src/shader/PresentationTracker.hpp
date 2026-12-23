#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace hyprimate::shader {
    enum class PresentationProvenance : std::uint8_t { None, BestEffort, Exact };

    // Per-worker, bounded owner-draw history. Pending entries remain protected until
    // the corresponding monitor event has resolved; scratch work never enters it.
    class PresentationTracker {
      public:
        [[nodiscard]] static constexpr bool capture_target(bool capture, bool snapshot, bool read_only,
            bool workspace_source, bool workspace_destination) noexcept {
            return capture || snapshot || read_only || workspace_source || workspace_destination;
        }

        // Copying monitor output for screencopy or mirroring does not change
        // the target of this draw. Only a draw into a capture target is private.
        [[nodiscard]] static constexpr bool monitor_draw_eligible(
            bool captures_pixels, [[maybe_unused]] bool monitor_output_copied) noexcept {
            return !captures_pixels;
        }

        struct Checkpoint {
            std::uint64_t serial = 0, monitor = 0, frame = 0;
            PresentationProvenance provenance = PresentationProvenance::None;
            bool pending = false;
            std::vector<std::byte> handoff;
        };
        // Private owner rasters age confirmations even if later presentation
        // guards reject them; never admit them as confirmable checkpoints.
        bool advance_owner_frame(std::uint64_t monitor, std::uint64_t frame) noexcept {
            if (!monitor || !frame || (owner_monitor && owner_monitor != monitor) ||
                (latest_frame && frame < latest_frame)) return false;
            owner_monitor = monitor;
            latest_frame = frame;
            return true;
        }


        bool note_owner_draw(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame,
            std::span<const std::byte> handoff, unsigned capacity) {
            if (!serial || !capacity || capacity > entries.size() ||
                !advance_owner_frame(monitor, frame)) return false;
            const auto *selected = select_continuation();
            Checkpoint *slot = nullptr;
            for (unsigned i = 0; i < capacity; ++i) {
                auto &entry = entries[i];
                if (entry.serial == serial && entry.monitor == monitor && entry.frame == frame) return true;
                if (!entry.serial) { slot = &entry; break; }
                if ((!entry.pending || latest_frame - entry.frame > 2) &&
                    &entry != selected && (!slot || entry.frame < slot->frame)) slot = &entry;
            }
            // Keep every unresolved draw that can still be selected, and the
            // newest eligible confirmation. Older entries can never be selected.
            if (!slot) return false;
            Checkpoint replacement{.serial = serial, .monitor = monitor, .frame = frame,
                .pending = true, .handoff = {}};
            replacement.handoff.assign(handoff.begin(), handoff.end());
            *slot = std::move(replacement);
            return true;
        }

        bool confirm_presented(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame,
            PresentationProvenance provenance) noexcept {
            if (provenance == PresentationProvenance::BestEffort && exact_authority) return false;
            if (provenance == PresentationProvenance::None) return false;
            for (auto &entry : entries) {
                if (entry.serial != serial || entry.monitor != monitor || entry.frame != frame) continue;
                if (provenance == PresentationProvenance::Exact) exact_authority = true;
                entry.pending = false;
                if (provenance > entry.provenance) entry.provenance = provenance;
                return true;
            }
            return false;
        }
        void discard_pending(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame) noexcept {
            for (auto &entry : entries)
                if (entry.serial == serial && entry.monitor == monitor && entry.frame == frame)
                    entry.pending = false;
        }
        [[nodiscard]] std::uint64_t retain_from_serial() const noexcept {
            std::uint64_t oldest = 0;
            for (const auto &entry : entries)
                if (entry.serial && entry.frame <= latest_frame && latest_frame - entry.frame <= 2 &&
                    (!oldest || entry.serial < oldest)) oldest = entry.serial;
            return oldest;
        }
        [[nodiscard]] const Checkpoint *select_continuation() const noexcept {
            const Checkpoint *best = nullptr;
            for (const auto &entry : entries) {
                if (!entry.serial || entry.provenance == PresentationProvenance::None ||
                    (exact_authority && entry.provenance != PresentationProvenance::Exact) ||
                    entry.frame > latest_frame || latest_frame - entry.frame > 2) continue;
                if (!best || entry.frame > best->frame ||
                    (entry.frame == best->frame && entry.provenance > best->provenance)) best = &entry;
            }
            return best;
        }
        // Newest owner draw whose monitor present event has not landed yet.
        // Close admission may confirm it only together with the retired
        // bridge that presents it before the first Close raster.
        [[nodiscard]] const Checkpoint *newest_pending() const noexcept {
            const Checkpoint *best = nullptr;
            for (const auto &entry : entries) {
                if (!entry.serial || !entry.pending ||
                    entry.provenance != PresentationProvenance::None ||
                    entry.frame > latest_frame || latest_frame - entry.frame > 2) continue;
                if (!best || entry.frame > best->frame) best = &entry;
            }
            return best;
        }
      private:
        std::array<Checkpoint, 8> entries{};
        std::uint64_t latest_frame = 0;
        std::uint64_t owner_monitor = 0;
        bool exact_authority = false;
    };
}
