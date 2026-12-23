#include "SwarmProbe.hpp"
#include <new>

namespace {
alignas(hyprimate::Swarm) unsigned char storage[sizeof(hyprimate::Swarm)];
hyprimate::Swarm *swarm;
}
extern "C" HYPRIMATE_ENTRY("initialize") std::int32_t initialize() {
    swarm = new (storage) hyprimate::Swarm();
    return 0;
}
extern "C" HYPRIMATE_ENTRY("step") std::int32_t step() {
    HyprimateWindowObservationV1 command{};
    if (!swarm || hyprimate_window_observation(&command)) return -1;
    hyprimate::swarm_probe_command(*swarm, command);
    return 0;
}
extern "C" HYPRIMATE_ENTRY("snapshot") std::int32_t snapshot() {
    if (!swarm) return -1;
    const auto words = hyprimate::SwarmTestAccess::snapshot(*swarm);
    return hyprimate_window_stage_output(0, words.data(), static_cast<std::uint32_t>(words.size() * sizeof(words[0])));
}
