#include "shader/PresentationTracker.hpp"
#include "Check.hpp"

#include <array>
#include <cstddef>

using hyprimate::shader::PresentationProvenance;
using hyprimate::shader::PresentationTracker;

int main() {
    constexpr auto best = PresentationProvenance::BestEffort;
    constexpr auto exact = PresentationProvenance::Exact;
    const std::array payload{std::byte{0x42}};
    // Copying a physical monitor for screencopy/mirroring is not an offscreen
    // draw; capture, snapshot, read-only and workspace targets remain private.
    for (const bool output_copied : {false, true}) {
        const auto eligible = [output_copied](bool capture, bool snapshot, bool read_only,
                                  bool workspace_source, bool workspace_destination) {
            return PresentationTracker::monitor_draw_eligible(
                PresentationTracker::capture_target(capture, snapshot, read_only,
                    workspace_source, workspace_destination), output_copied);
        };
        CHECK(eligible(false, false, false, false, false));
        PresentationTracker copied_monitor;
        if (eligible(false, false, false, false, false))
            CHECK(copied_monitor.note_owner_draw(1, 1, 1, payload, 3));
        CHECK(copied_monitor.confirm_presented(1, 1, 1, exact));
        PresentationTracker offscreen;
        if (eligible(true, false, false, false, false))
            CHECK(offscreen.note_owner_draw(2, 1, 1, payload, 3));
        CHECK(!offscreen.confirm_presented(2, 1, 1, exact));
        CHECK(!eligible(true, false, false, false, false));
        CHECK(!eligible(false, true, false, false, false));
        CHECK(!eligible(false, false, true, false, false));
        CHECK(!eligible(false, false, false, true, false));
        CHECK(!eligible(false, false, false, false, true));
    }
    PresentationTracker tracker;
    CHECK(tracker.note_owner_draw(10, 1, 100, payload, 3));
    CHECK(!tracker.confirm_presented(10, 2, 100, best));
    CHECK(tracker.confirm_presented(10, 1, 100, best));
    CHECK(tracker.select_continuation() && tracker.select_continuation()->provenance == best);
    PresentationTracker authority;
    CHECK(authority.note_owner_draw(10, 1, 100, payload, 3));
    CHECK(authority.confirm_presented(10, 1, 100, best));
    CHECK(authority.confirm_presented(10, 1, 100, exact));
    CHECK(!authority.confirm_presented(10, 1, 100, best));
    CHECK(authority.note_owner_draw(20, 1, 101, payload, 3));
    CHECK(!authority.confirm_presented(20, 1, 101, best));
    CHECK(authority.select_continuation() && authority.select_continuation()->provenance == exact);
    CHECK(tracker.select_continuation() && tracker.select_continuation()->handoff ==
        std::vector<std::byte>(payload.begin(), payload.end()));
    CHECK(tracker.note_owner_draw(20, 1, 101, payload, 3));
    CHECK(tracker.note_owner_draw(30, 1, 102, payload, 3));
    CHECK(tracker.select_continuation() && tracker.select_continuation()->serial == 10);
    CHECK(tracker.retain_from_serial() == 10);
    CHECK(tracker.note_owner_draw(40, 1, 103, payload, 3));
    CHECK(!tracker.select_continuation());
    CHECK(tracker.retain_from_serial() == 20);
    CHECK(!tracker.confirm_presented(10, 1, 100, exact));
    CHECK(tracker.confirm_presented(20, 1, 101, best));
    CHECK(tracker.select_continuation() && tracker.select_continuation()->serial == 20);
    CHECK(tracker.confirm_presented(30, 1, 102, best));
    CHECK(tracker.select_continuation() && tracker.select_continuation()->serial == 30);
    CHECK(tracker.note_owner_draw(50, 1, 104, payload, 3));
    CHECK(tracker.select_continuation() && tracker.select_continuation()->serial == 30);
    tracker.discard_pending(40, 1, 103);
    CHECK(tracker.note_owner_draw(60, 1, 105, payload, 3));
    CHECK(!tracker.select_continuation());
    // Delayed stock output receipts must not replace a newer confirmed pose.
    PresentationTracker stock_motion;
    const std::array older{std::byte{0x11}}, newer{std::byte{0x22}};
    CHECK(stock_motion.note_owner_draw(77, 1, 201, older, 8));
    CHECK(stock_motion.note_owner_draw(78, 1, 202, newer, 8));
    CHECK(stock_motion.confirm_presented(78, 1, 202, best));
    CHECK(stock_motion.confirm_presented(77, 1, 201, best));
    const auto *stock_selected = stock_motion.select_continuation();
    CHECK(stock_selected && stock_selected->serial == 78 &&
        stock_selected->provenance == best &&
        stock_selected->handoff == std::vector<std::byte>(newer.begin(), newer.end()));
    CHECK(stock_motion.advance_owner_frame(1, 204));
    CHECK(stock_motion.select_continuation() && stock_motion.select_continuation()->serial == 78);
    CHECK(stock_motion.advance_owner_frame(1, 205));
    CHECK(!stock_motion.select_continuation());
    PresentationTracker private_draws;
    CHECK(private_draws.note_owner_draw(1, 7, 10, payload, 3));
    CHECK(private_draws.confirm_presented(1, 7, 10, best));
    CHECK(!private_draws.advance_owner_frame(8, 100));
    CHECK(private_draws.advance_owner_frame(7, 12));
    CHECK(private_draws.retain_from_serial() == 1);
    CHECK(private_draws.select_continuation());
    CHECK(private_draws.advance_owner_frame(7, 13));
    CHECK(private_draws.retain_from_serial() == 0);
    CHECK(!private_draws.select_continuation());
    CHECK(!private_draws.confirm_presented(2, 7, 13, best));
    return g_failures == 0 ? 0 : 1;
}
