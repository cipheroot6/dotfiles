// Opt-in GPU-memory and heap bracket probe for the Smoke native-vs-package qualification fixture.
//
// Enabled only when HYPRIMATE_SMOKE_FOOTPRINT=/absolute/out.json is set. Each probe brackets one
// route's own call (package: Instance::initialize/render_window/release; native: simulate+draw/
// CSmokeField::release) with glFinish and reads
//   * NVML device-global free video memory (KiB; GL_NVX_gpu_memory_info is not exposed on NVIDIA GLES), and
//   * glibc mallinfo2 (arena+mmap in-use bytes, process-wide) plus VmRSS as a cross-check only.
// Attribution is by bracket deltas: a route's net residency is the running sum of the
// (before - after) deltas of that route's brackets. Allocation outside brackets (read-back, output
// targets, the other route) is excluded. Device-global counters also see other processes, so an
// idle-control record quantifies drift. Not a presentation or timing measurement.
#pragma once

#include <GLES3/gl32.h>
#include <dlfcn.h>
#include <malloc.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include <algorithm>

namespace smoke_footprint {
    constexpr GLenum NVX_CURRENT_AVAILABLE_KB = 0x9049;
    constexpr GLenum NVX_TOTAL_KB = 0x9048;

    struct Sample {
        long long vram_kb = -1; // -1 = counter unavailable (never zero)
        long long heap_bytes = 0;
        long long rss_kb = 0;
    };

    struct NvmlMemory { unsigned long long total, free, used; };
    // Device-global NVML counters for the GPU named by SMOKE_FOOTPRINT_PCI (e.g. 00000000:04:00.0).
    // GL_NVX_gpu_memory_info is not exposed on NVIDIA GLES contexts, and per-process NVML lists are
    // empty inside this sandbox, so the only available VRAM counter is device-wide memory.
    struct Nvml {
        void *device = nullptr;
        int (*memory)(void *, NvmlMemory *) = nullptr;
        bool ok = false;
        Nvml() {
            const char *pci = std::getenv("SMOKE_FOOTPRINT_PCI");
            void *lib = dlopen("libnvidia-ml.so.1", RTLD_NOW);
            if (!lib || !pci) return;
            auto init = reinterpret_cast<int (*)()>(dlsym(lib, "nvmlInit_v2"));
            auto by_pci = reinterpret_cast<int (*)(const char *, void **)>(dlsym(lib, "nvmlDeviceGetHandleByPciBusId_v2"));
            memory = reinterpret_cast<int (*)(void *, NvmlMemory *)>(dlsym(lib, "nvmlDeviceGetMemoryInfo"));
            ok = init && by_pci && memory && init() == 0 && by_pci(pci, &device) == 0;
        }
    };
    inline Nvml &nvml() { static Nvml n; return n; }
    inline bool has_nvx() { return nvml().ok; }  // name kept: "device VRAM counter available"

    inline long long rss_kb() {
        std::ifstream f("/proc/self/status");
        std::string key;
        while (f >> key) {
            if (key == "VmRSS:") { long long v = 0; f >> v; return v; }
            f.ignore(1 << 12, '\n');
        }
        return 0;
    }

    inline Sample take() {
        glFinish();
        Sample s;
        if (has_nvx()) {
            NvmlMemory m{};
            if (nvml().memory(nvml().device, &m) == 0) s.vram_kb = static_cast<long long>(m.free / 1024);
        }
        const auto mi = mallinfo2();
        s.heap_bytes = static_cast<long long>(mi.uordblks) + static_cast<long long>(mi.hblkhd);
        s.rss_kb = rss_kb();
        return s;
    }

    struct Route {
        long long vram_net_kb = 0, vram_peak_kb = 0, heap_net = 0, heap_peak = 0, rss_net_kb = 0, rss_peak_kb = 0;
        long long samples = 0, vram_samples = 0, brackets_with_vram_growth = 0, max_bracket_vram_kb = 0;
        long long max_bracket_heap = 0;
    };

    struct CaseRecord {
        Route package, native;
        long long total_kb = -1, start_kb = -1, end_kb = -1, start_heap = 0, end_heap = 0;
    };

    class Recorder {
    public:
        static Recorder &get() { static Recorder r; return r; }
        bool enabled() const { return !path_.empty(); }
        void begin_case(const std::string &name) {
            if (!enabled()) return;
            current_ = name;
            auto &c = cases_[name];
            c = {};
            const auto s = take();
            c.start_kb = s.vram_kb; c.start_heap = s.heap_bytes;
            if (has_nvx()) { NvmlMemory m{}; if (nvml().memory(nvml().device, &m) == 0) c.total_kb = static_cast<long long>(m.total / 1024); }
            order_.push_back(name);
        }
        void end_case() {
            if (!enabled() || current_.empty()) return;
            const auto s = take();
            auto &c = cases_[current_];
            c.end_kb = s.vram_kb; c.end_heap = s.heap_bytes;
            current_.clear();
        }
        // Idle control: consecutive samples with no route work between them.
        void idle_control(int samples) {
            if (!enabled()) return;
            auto prior = take();
            for (int i = 0; i < samples; ++i) {
                const auto next = take();
                if (prior.vram_kb >= 0) {
                    const long long d = prior.vram_kb - next.vram_kb;
                    idle_min_ = std::min(idle_min_, d); idle_max_ = std::max(idle_max_, d);
                }
                ++idle_samples_;
                prior = next;
            }
        }
        struct Bracket {
            Recorder &rec; bool package; Sample before;
            Bracket(Recorder &r, bool pkg) : rec(r), package(pkg), before(r.enabled() ? take() : Sample{}) {}
            ~Bracket() { if (rec.enabled()) rec.record(package, before, take()); }
        };
        Bracket bracket(bool package) { return Bracket(*this, package); }
        ~Recorder() { write(); }

    private:
        Recorder() {
            if (const char *p = std::getenv("HYPRIMATE_SMOKE_FOOTPRINT")) path_ = p;
        }
        void record(bool package, const Sample &before, const Sample &after) {
            if (current_.empty()) return;
            auto &r = package ? cases_[current_].package : cases_[current_].native;
            ++r.samples;
            r.heap_net += after.heap_bytes - before.heap_bytes;
            r.heap_peak = std::max(r.heap_peak, r.heap_net);
            r.max_bracket_heap = std::max(r.max_bracket_heap, after.heap_bytes - before.heap_bytes);
            r.rss_net_kb += after.rss_kb - before.rss_kb;
            r.rss_peak_kb = std::max(r.rss_peak_kb, r.rss_net_kb);
            if (before.vram_kb >= 0 && after.vram_kb >= 0) {
                const long long grown = before.vram_kb - after.vram_kb;
                ++r.vram_samples;
                if (grown > 0) ++r.brackets_with_vram_growth;
                r.vram_net_kb += grown;
                r.vram_peak_kb = std::max(r.vram_peak_kb, r.vram_net_kb);
                r.max_bracket_vram_kb = std::max(r.max_bracket_vram_kb, grown);
            }
        }
        static void route_json(std::ostream &o, const Route &r) {
            const bool v = r.vram_samples > 0;  // unmeasured is null, never zero
            const auto num = [&](long long x) { return v ? std::to_string(x) : std::string("null"); };
            o << "{\"brackets\":" << r.samples << ",\"vram_counter_brackets\":" << r.vram_samples
              << ",\"vram_net_kib\":" << num(r.vram_net_kb) << ",\"vram_peak_kib\":" << num(r.vram_peak_kb)
              << ",\"vram_growth_brackets\":" << num(r.brackets_with_vram_growth)
              << ",\"max_bracket_vram_kib\":" << num(r.max_bracket_vram_kb)
              << ",\"heap_net_bytes\":" << r.heap_net << ",\"heap_peak_bytes\":" << r.heap_peak
              << ",\"max_bracket_heap_bytes\":" << r.max_bracket_heap
              << ",\"rss_net_kib_crosscheck\":" << r.rss_net_kb << ",\"rss_peak_kib_crosscheck\":" << r.rss_peak_kb << "}";
        }
        void write() {
            if (!enabled() || written_) return;
            written_ = true;
            std::ofstream o(path_);
            o << "{\"scope\":\"bracketed per-route deltas; VRAM=NVML device-global free KiB (GL_NVX unavailable on GLES; per-process NVML empty in sandbox); heap=mallinfo2 process-wide bytes; RSS cross-check only\","
              << "\"vram_counter_available\":" << (has_nvx() ? "true" : "false")
              << ",\"idle_control\":{\"samples\":" << idle_samples_
              << ",\"min_delta_kib\":" << (idle_samples_ ? idle_min_ : 0) << ",\"max_delta_kib\":" << (idle_samples_ ? idle_max_ : 0)
              << "},\"cases\":[";
            bool first = true;
            for (const auto &name : order_) {
                const auto &c = cases_[name];
                if (!first) o << ',';
                first = false;
                o << "{\"case\":\"" << name << "\",\"device_total_kib\":" << c.total_kb
                  << ",\"start_available_kib\":" << c.start_kb << ",\"end_available_kib\":" << c.end_kb
                  << ",\"start_heap_bytes\":" << c.start_heap << ",\"end_heap_bytes\":" << c.end_heap
                  << ",\"package\":";
                route_json(o, c.package);
                o << ",\"native\":";
                route_json(o, c.native);
                o << '}';
            }
            o << "]}\n";
        }
        std::string path_, current_;
        std::map<std::string, CaseRecord> cases_;
        std::vector<std::string> order_;
        long long idle_min_ = 1LL << 40, idle_max_ = -(1LL << 40), idle_samples_ = 0;
        bool written_ = false;
    };
}
