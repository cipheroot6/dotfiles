// Independent Bubble screen simulation; the package build also packs draw ranges.
// The wire protocol (producer tokens, notices, placement, upload) lives in the screen-layer SDK.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <new>

#include "hyprimate_wasm_v1.h"
#include "hyprimate_screen_layer_v1.hpp"
#include "window/bubble/BubbleScreen.hpp"
#ifdef BUBBLE_DRAWABLE
#include "screen_draw.hpp"
#endif

namespace {
using namespace hyprimate::bubble_screen;
static_assert(sizeof(Record) == 100);

struct Policy;
using BubbleLayer = hyprimate::screen::Layer<Policy>;

View view{}, part{};

void include(Lane &a, const Lane &b) {
    if (!(b[2] > 0 && b[3] > 0)) return;
    if (!(a[2] > 0 && a[3] > 0)) { a = b; return; }
    const float x = std::min(a[0], b[0]), y = std::min(a[1], b[1]);
    a[2] = std::max(a[0] + a[2], b[0] + b[2]) - x;
    a[3] = std::max(a[1] + a[3], b[1] + b[3]) - y;
    a[0] = x; a[1] = y;
}
// Replay oracle: publishes the merged native-lane view instead of draw ranges.
template <typename L>
bool publish_view(L &layer, const HyprimateContinuationOutputV1 &output) {
    view = {};
    // First determine the common wake centre; wake vertices are centre-relative.
    layer.for_each([&](auto owner) {
        owner.state.view(part);
        include(view.bounds, part.bounds);
        include(view.wake_bounds, part.wake_bounds);
        return true;
    });
    std::size_t nodes = 0, segments = 0, bubbles = 0, beads = 0;
    bool material = false;
    const bool merged = layer.for_each([&](auto owner) {
        owner.state.view(part);
        const auto n = static_cast<std::size_t>(part.counts[0]);
        const auto s = static_cast<std::size_t>(part.counts[1]);
        const auto b = static_cast<std::size_t>(part.counts[2]);
        const auto d = static_cast<std::size_t>(part.counts[3]);
        if (n > hyprimate::K_BUBBLE_WAKE_NODES - nodes || s > hyprimate::K_BUBBLE_WAKE_SEGMENTS - segments ||
            b > hyprimate::K_BUBBLE_WAKE_BUBBLES - bubbles || d > MAX_BEADS - beads) return false;
        if (!material) { view.material = part.material; material = true; }
        const float dx = part.wake_bounds[0] + part.wake_bounds[2] * .5f -
            view.wake_bounds[0] - view.wake_bounds[2] * .5f;
        const float dy = part.wake_bounds[1] + part.wake_bounds[3] * .5f -
            view.wake_bounds[1] - view.wake_bounds[3] * .5f;
        for (std::size_t i = 0; i < n; ++i) {
            view.nodes[(nodes+i)*2] = part.nodes[i*2];
            view.nodes[(nodes+i)*2][0] += dx; view.nodes[(nodes+i)*2][1] += dy;
            view.nodes[(nodes+i)*2+1] = part.nodes[i*2+1];
        }
        for (std::size_t i = 0; i < s; ++i) {
            view.segments[segments+i] = part.segments[i];
            view.segments[segments+i][0] += static_cast<float>(nodes);
        }
        for (std::size_t i = 0; i < b; ++i) {
            view.bubbles[bubbles+i] = part.bubbles[i];
            auto &bubble = view.bubbles[bubbles+i];
            bubble[0][0] += dx; bubble[0][1] += dy;
            bubble[1][0] += dx; bubble[1][1] += dy;
        }
        for (std::size_t i = 0; i < d; ++i) view.beads[beads+i] = part.beads[i];
        nodes += n; segments += s; bubbles += b; beads += d;
        return true;
    });
    if (!merged) return false;
    // Stores remain in global logical coordinates. Translate only the published
    // absolute coordinates so output layout changes cannot move existing deposits.
    for (Lane *bounds : {&view.bounds, &view.wake_bounds}) {
        if ((*bounds)[2] > 0 && (*bounds)[3] > 0) {
            (*bounds)[0] -= static_cast<float>(output.logical[0]);
            (*bounds)[1] -= static_cast<float>(output.logical[1]);
        }
    }
    for (std::size_t i = 0; i < beads; ++i) {
        auto &geometry = view.beads[i][0];
        geometry[0] -= static_cast<float>(output.logical[0]);
        geometry[1] -= static_cast<float>(output.logical[1]);
        geometry[2] -= static_cast<float>(output.logical[0]);
        geometry[3] -= static_cast<float>(output.logical[1]);
    }
    view.counts = {float(nodes), float(segments), float(bubbles), float(beads)};
    return true;
}

struct Policy {
    using Record = hyprimate::bubble_screen::Record;
    using Owner = Store;
    static constexpr std::size_t MaxOwners = 8, MaxRecords = MAX_RECORDS;
#ifdef BUBBLE_DRAWABLE
    static constexpr bool NeedsSize = true;
#else
    static constexpr bool NeedsSize = false;
#endif
    static double duration(const Record &record) { return record.duration; }
    static void create(void *storage, std::uint64_t seed) { new (storage) Store(seed); }
    static void destroy(Store &store) { store.~Store(); }
    static bool advance(Store &store, std::uint64_t revision, std::span<const Record> records, double delta,
        double progress, bool ended, bool cancelled) {
        return store.advance({revision, delta, progress, ended, cancelled}, records);
    }
    static bool done(const Store &store) { return store.done(); }
    static bool present(BubbleLayer &layer, const HyprimateContinuationScreenV1 &clock,
        const HyprimateContinuationOutputV1 &output, hyprimate::screen::Present &out) {
#ifdef BUBBLE_DRAWABLE
        bubble_draw::frame = {};
        bubble_draw::buffer.used = 0;
        const bool drawn = layer.for_each([&](auto owner) {
            owner.state.view(part);
            const float scale = static_cast<float>(output.scale);
            const float x = std::max(0.f, static_cast<float>((part.bounds[0]-output.logical[0])*scale));
            const float y = std::max(0.f, static_cast<float>((part.bounds[1]-output.logical[1])*scale));
            const float right = std::min(float(clock.width),
                static_cast<float>((part.bounds[0]+part.bounds[2]-output.logical[0])*scale));
            const float bottom = std::min(float(clock.height),
                static_cast<float>((part.bounds[1]+part.bounds[3]-output.logical[1])*scale));
            if (!(part.bounds[2] > 0 && part.bounds[3] > 0 && right > x && bottom > y)) return true;
            const auto first = bubble_draw::buffer.used;
            if (!bubble_draw::pack(part, output, clock)) return false;
            if (bubble_draw::buffer.used == first) return true;
            const float clip[4] = {x, y, right - x, bottom - y};
            return bubble_draw::frame.add(owner.token, owner.detached, static_cast<std::uint32_t>(first),
                static_cast<std::uint32_t>(bubble_draw::buffer.used - first), clip);
        });
        if (!drawn) return false;
        out.result = &bubble_draw::frame.header;
        out.upload = bubble_draw::buffer.data.data();
        out.upload_bytes = static_cast<std::uint32_t>(bubble_draw::buffer.used * sizeof(bubble_draw::Vertex));
        return true;
#else
        (void)clock;
        static HyprimateContinuationFrameResultV1 result;
        result = {};
        if (!publish_view(layer, output)) return false;
        out.result = &result;
        out.upload = &view;
        out.upload_bytes = sizeof(view);
        return true;
#endif
    }
};

BubbleLayer layer;
}

#ifdef BUBBLE_DRAWABLE
extern "C" HYPRIMATE_ENTRY("screen_begin") std::int32_t screen_begin() { return layer.begin(); }
extern "C" HYPRIMATE_ENTRY("screen_step") std::int32_t screen_step() { return layer.step(); }
#else
extern "C" HYPRIMATE_ENTRY("begin") std::int32_t begin() { return layer.begin(); }
extern "C" HYPRIMATE_ENTRY("step") std::int32_t step() { return layer.step(); }
#endif
