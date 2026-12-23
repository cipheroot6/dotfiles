#include "wasm/WasmRuntime.hpp"
#include "window/paper/PaperInteractionHandoff.hpp"
#include "hyprimate_wasm_v1.h"
#include "hyprimate_window_v1.h"

#include <wasmtime.h>

#include <cstring>
#include <bit>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <fstream>
#include <iostream>
#include <memory>
#include <limits>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <tuple>

using namespace hyprimate::wasm;

namespace {
    constexpr std::array<std::string_view, 15> GuestExports{
        "counter", "bad_range", "bad_alignment", "trap", "fuel", "grow_memory",
        "call_budget", "healthy", "transfer_budget",
        "index_upload", "index_unaligned", "index_odd",
        "parameter_batch", "parameter_batch_bad_range", "parameter_batch_overflow",
    };

    struct HostState {
        std::size_t calls = 0;
        std::size_t set_parameter_calls = 0;
        std::uint32_t last_word = 0;
        std::uint32_t index_slot = 0;
        std::size_t index_payload_bytes = 0, empty_publications = 0;
        std::array<std::uint16_t, 3> indices{};
    };

    int32_t host_callback(void *opaque, Operation operation, std::uint32_t slot, std::span<std::byte> data) {
        auto &state = *static_cast<HostState *>(opaque);
        ++state.calls;
        if (operation == Operation::SetParameter) {
            if (data.size() != sizeof(HyprimateParameterV1)) return -1;
            ++state.set_parameter_calls;
            std::memcpy(&state.last_word, data.data() + offsetof(HyprimateParameterV1, words),
                sizeof(state.last_word));
        }
        if (operation == Operation::UploadIndices) {
            state.index_slot = slot;
            if (data.empty()) {
                ++state.empty_publications;
            } else {
                state.index_payload_bytes = data.size();
                if (data.size() == sizeof(state.indices))
                    std::memcpy(state.indices.data(), data.data(), data.size());
            }
        }
        return 0;
    }

    int failures = 0;

    void expect(bool condition, std::string_view message) {
        if (!condition) {
            std::cerr << "FAIL: " << message << '\n';
            ++failures;
        }
    }

    std::vector<std::byte> load_guest(const char *path) {
        std::ifstream file(path, std::ios::binary);
        if (!file) return {};
        std::vector<char> raw{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
        std::vector<std::byte> bytes(raw.size());
        if (!raw.empty()) std::memcpy(bytes.data(), raw.data(), raw.size());
        return bytes;
    }

    bool begin_tick(Instance &instance, std::string_view label) {
        const auto result = instance.begin_tick();
        expect(result.has_value(), std::string(label) + ": begin_tick failed");
        return result.has_value();
    }

    bool run(Instance &instance, std::size_t index, HostState &host, std::string_view label) {
        const auto result = instance.run(index, host_callback, &host);
        if (!result) std::cerr << "INFO: " << label << " rejected: " << result.error() << '\n';
        return result.has_value();
    }

    void preparation_rejects_bad_modules(std::span<const std::byte> bytes) {
        Module missing;
        constexpr std::array<std::string_view, 1> absent{"missing_export"};
        expect(!missing.prepare(bytes, absent), "preparation rejects missing export");

        Module corrupt;
        std::vector<std::byte> damaged(bytes.begin(), bytes.end());
        if (damaged.size() > 1) damaged[1] = std::byte{0};
        expect(!corrupt.prepare(damaged, absent), "preparation rejects corrupt module");

        Module signature;
        constexpr std::array<std::string_view, 1> mismatch{"wrong_signature"};
        expect(!signature.prepare(bytes, mismatch), "preparation rejects mismatched export signature");

        Module simd;
        constexpr std::array<std::string_view, 1> simd_result{"simd_signature"};
        expect(!simd.prepare(bytes, simd_result), "preparation rejects v128 entry-point signature");
    }

    void expanded_locals_are_bounded() {
        // Both variants declare one () -> i32 entry point and exported memory.
        // The sole local group declares 4,097 i32s in the rejected variant.
        auto bytes = std::to_array<std::uint8_t>({
            0, 97, 115, 109, 1, 0, 0, 0,       // module header
            1, 5, 1, 0x60, 0, 1, 0x7f,       // type
            3, 2, 1, 0,                      // function
            5, 3, 1, 0, 1,                   // memory
            7, 16, 2, 3, 'r', 'u', 'n', 0, 0, 6, 'm', 'e', 'm', 'o', 'r', 'y', 2, 0,
            10, 9, 1, 7, 1, 0x81, 0x20, 0x7f, 0x41, 0, 0x0b, // code
        });
        constexpr std::array<std::string_view, 1> exports{"run"};
        Module over_budget;
        expect(!over_budget.prepare(std::as_bytes(std::span(bytes)), exports),
            "preflight rejects expanded locals over the per-function limit");
        bytes[bytes.size() - 6] = 0x80;
        Module at_budget;
        expect(at_budget.prepare(std::as_bytes(std::span(bytes)), exports).has_value(),
            "valid module at the expanded local limit prepares");
    }
    using Bytes = std::vector<std::uint8_t>;
    void uleb(Bytes& out, std::uint32_t value) {
        do {
            auto byte = static_cast<std::uint8_t>(value & 0x7fU);
            value >>= 7;
            out.push_back(static_cast<std::uint8_t>(byte | (value ? 0x80U : 0U)));
        } while (value);
    }
    void literal(Bytes& out, std::int32_t value) {
        out.push_back(0x41); // i32.const, signed LEB128
        bool more;
        do {
            auto byte = static_cast<std::uint8_t>(value & 0x7f);
            value >>= 7;
            more = !((value == 0 && (byte & 0x40) == 0) || (value == -1 && (byte & 0x40) != 0));
            out.push_back(static_cast<std::uint8_t>(byte | (more ? 0x80 : 0)));
        } while (more);
    }
    void name(Bytes& out, std::string_view value) {
        uleb(out, static_cast<std::uint32_t>(value.size()));
        out.insert(out.end(), value.begin(), value.end());
    }
    void section(Bytes& out, std::uint8_t id, const Bytes& contents) {
        out.push_back(id);
        uleb(out, static_cast<std::uint32_t>(contents.size()));
        out.insert(out.end(), contents.begin(), contents.end());
    }
    struct FixtureImport {
        std::string_view module, field;
        std::uint32_t arity;
        // 0=i32, 1=f64, 2=first parameter i32, 3=wrong result, 4=last parameter i32, 5=batch.
        unsigned signature{};
    };
    Bytes fixture(std::span<const FixtureImport> imports, std::span<const Bytes> functions,
                  std::optional<std::uint32_t> maximum_pages = std::nullopt, bool hidden_memory = false) {
        Bytes out{0, 97, 115, 109, 1, 0, 0, 0};
        Bytes types;
        uleb(types, 17);
        for (std::uint32_t arity : {1U, 2U, 3U, 0U}) {
            types.push_back(0x60);
            uleb(types, arity);
            for (std::uint32_t i = 0; i < arity; ++i) types.push_back(0x7f);
            types.push_back(1); types.push_back(0x7f);
        }
        for (unsigned signature : {1U, 2U, 3U, 4U}) {
            for (std::uint32_t arity : {1U, 2U, 3U}) {
                types.push_back(0x60); uleb(types, arity);
                for (std::uint32_t i = 0; i < arity; ++i)
                    types.push_back((signature == 2 && i == 0) || (signature == 4 && i + 1 == arity) ? 0x7f : 0x7c);
                types.push_back(1); types.push_back(signature == 3 ? 0x7f : 0x7c);
            }
        }
        types.insert(types.end(), {0x60, 4, 0x7f, 0x7f, 0x7f, 0x7f, 0});
        section(out, 1, types);
        Bytes imported;
        uleb(imported, static_cast<std::uint32_t>(imports.size()));
        for (const auto& item : imports) {
            name(imported, item.module); name(imported, item.field);
            imported.push_back(0);
            uleb(imported, item.signature == 5 ? 16 : item.signature ? 4 + 3 * (item.signature - 1) + item.arity - 1 :
                 item.arity == 0 ? 3 : item.arity - 1);
        }
        section(out, 2, imported);
        Bytes declarations;
        uleb(declarations, static_cast<std::uint32_t>(functions.size()));
        for (std::size_t i = 0; i < functions.size(); ++i) uleb(declarations, 3);
        section(out, 3, declarations);
        Bytes memory{static_cast<std::uint8_t>(hidden_memory ? 2 : 1),
                     static_cast<std::uint8_t>(maximum_pages ? 1 : 0), 1};
        if (maximum_pages) uleb(memory, *maximum_pages);
        if (hidden_memory) memory.insert(memory.end(), {0, 1});
        section(out, 5, memory);
        Bytes exports;
        uleb(exports, static_cast<std::uint32_t>(functions.size() + 1));
        name(exports, "memory"); exports.push_back(2); exports.push_back(0);
        for (std::size_t i = 0; i < functions.size(); ++i) {
            name(exports, std::string("f") + std::to_string(i));
            exports.push_back(0); uleb(exports, static_cast<std::uint32_t>(imports.size() + i));
        }
        section(out, 7, exports);
        Bytes code;
        uleb(code, static_cast<std::uint32_t>(functions.size()));
        for (const auto& instructions : functions) {
            Bytes body{0}; // no locals
            body.insert(body.end(), instructions.begin(), instructions.end());
            body.push_back(0x0b);
            uleb(code, static_cast<std::uint32_t>(body.size()));
            code.insert(code.end(), body.begin(), body.end());
        }
        section(out, 10, code);
        return out;
    }
    void declared_memory_maximum_metadata() {
        constexpr std::array<std::string_view, 1> exports{"f0"};
        const std::array<Bytes, 1> functions{Bytes{0x41, 0}};
        Module unprepared;
        expect(!unprepared.declared_max_memory_bytes(), "unprepared module has no declared memory maximum");
        for (const auto maximum : {std::optional<std::uint32_t>{}, std::optional<std::uint32_t>{256},
                                   std::optional<std::uint32_t>{257}, std::optional<std::uint32_t>{512}}) {
            const auto bytes = fixture({}, functions, maximum);
            Module module;
            const auto prepared = module.prepare(std::as_bytes(std::span(bytes)), exports);
            expect(prepared.has_value(), "memory maximum fixture prepares");
            if (!prepared) continue;
            const auto expected = maximum ? std::optional<std::uint64_t>{std::uint64_t{*maximum} * 65536} : std::nullopt;
            expect(module.declared_max_memory_bytes() == expected, "declared memory maximum is reported exactly");
            expect(!module.prepare(std::as_bytes(std::span(bytes)), exports), "prepared module cannot be replaced");
            expect(module.declared_max_memory_bytes() == expected, "failed reprepare preserves memory metadata");
        }
        const auto hidden = fixture({}, functions, 256, true);
        Module multiple_memories;
        expect(!multiple_memories.prepare(std::as_bytes(std::span(hidden)), exports),
               "module with a hidden second memory is rejected");
        expect(!multiple_memories.declared_max_memory_bytes(),
               "rejected multiple-memory module exposes no maximum");
    }
    void call(Bytes& body, std::uint32_t function, std::initializer_list<std::int32_t> arguments) {
        for (auto value : arguments) literal(body, value);
        body.push_back(0x10); uleb(body, function); body.push_back(0x1a); // call, drop
    }
    void success(Bytes& body) { literal(body, 0); }
    void f64_literal(Bytes& out, double value) {
        out.push_back(0x44);
        const auto bits = std::bit_cast<std::uint64_t>(value);
        for (unsigned i = 0; i < 8; ++i) out.push_back(static_cast<std::uint8_t>(bits >> (8 * i)));
    }

    struct WindowTestHost {
        Instance* instance{};
        std::size_t calls{}, stages{};
        std::uint32_t offset{}, slot{}, edge_sides_value{};
        std::size_t edge_sides_calls = 0;
        bool reentry_rejected = true;
    };
    std::int32_t window_host(void* opaque, Operation operation, std::uint32_t slot,
                             std::uint32_t offset, std::span<std::byte> bytes) {
        auto& host = *static_cast<WindowTestHost*>(opaque);
        ++host.calls;
        if (operation == Operation::WindowEdgeSides) {
            if (!bytes.empty()) return -1;
            ++host.edge_sides_calls;
            return static_cast<std::int32_t>(host.edge_sides_value);
        }
        if ((operation == Operation::WindowObservation && bytes.size() != WindowObservationBytes) ||
            (operation == Operation::WindowStepResult && bytes.size() != WindowStepResultBytes) ||
            (operation == Operation::WindowPoseResult && bytes.size() != WindowPoseResultBytes) ||
            (operation == Operation::WindowLastPromotedTick && bytes.size() != WindowLastPromotedTickBytes)) return -1;
        if (operation == Operation::WindowStageOutput) {
            ++host.stages; host.slot = slot; host.offset = offset;
            if (host.instance)
                host.reentry_rejected &= !host.instance->begin_tick().has_value() &&
                    !host.instance->run_window(0, window_host, &host).has_value();
        }
        return 0;
    }
    struct ReadState { Instance* instance{}; std::uint8_t first{}; bool reentry_rejected{}; };
    std::expected<void, std::string> read_window(void* opaque, std::span<const std::byte> bytes) {
        auto& state = *static_cast<ReadState*>(opaque);
        if (!bytes.empty()) state.first = std::to_integer<std::uint8_t>(bytes.front());
        if (state.instance) {
            WindowTestHost host;
            state.reentry_rejected = !state.instance->begin_tick().has_value() &&
                !state.instance->run_window(0, window_host, &host).has_value() &&
                !state.instance->with_read_range(0, 0, read_window, opaque).has_value();
        }
        return {};
    }
    struct ContinuationTestHost {
        std::array<std::byte, 8> staged{};
        std::size_t stages = 0, reads = 0, queries = 0, metadata = 0, geometry = 0, notices = 0;
    };
    std::int32_t continuation_host(void *opaque, Operation op, std::uint32_t slot,
        std::uint32_t, std::span<std::byte> bytes) {
        auto &host = *static_cast<ContinuationTestHost *>(opaque);
        if (op == Operation::ContinuationStageRecords) {
            if (slot || bytes.size() != host.staged.size()) return -1;
            std::ranges::copy(bytes, host.staged.begin()); ++host.stages; return 0;
        }
        if (op == Operation::ContinuationCanStage) { ++host.queries; return slot == 0 ? 1 : 0; }
        if (op == Operation::ContinuationRecordInfo) {
            if (slot || bytes.size() != 48) return -1;
            ++host.metadata; std::ranges::fill(bytes, std::byte{}); return 0;
        }
        if (op == Operation::ContinuationRecordCount) return 2;
        if (op == Operation::ContinuationReadRecords) {
            if (slot || bytes.size() != host.staged.size()) return -1;
            std::ranges::copy(host.staged, bytes.begin()); ++host.reads; return 0;
        }
        if (op == Operation::ContinuationObserveGeometry) {
            if (bytes.size() != 120) return -1;
            ++host.geometry; std::ranges::fill(bytes, std::byte{}); return 0;
        }
        if (op == Operation::ContinuationNoticeCount) return 1;
        if (op == Operation::ContinuationReadNotices) {
            if (slot || bytes.size() != 40) return -1;
            ++host.notices; std::ranges::fill(bytes, std::byte{}); return 0;
        }
        if (op == Operation::ContinuationFrameResult) return bytes.size() == 32 ? 0 : -1;
        return -1;
    }
    void continuation_import_contract() {
        constexpr std::array imports{
            FixtureImport{"hyprimate_continuation_v1", "stage_records", 3},
            FixtureImport{"hyprimate_continuation_v1", "record_count", 0},
            FixtureImport{"hyprimate_continuation_v1", "read_records", 3},
            FixtureImport{"hyprimate_continuation_v1", "frame_result", 1},
            FixtureImport{"hyprimate_continuation_v1", "can_stage", 1},
            FixtureImport{"hyprimate_continuation_v1", "record_info", 3},
            FixtureImport{"hyprimate_continuation_v1", "observe_geometry", 1},
            FixtureImport{"hyprimate_continuation_v1", "notice_count", 0},
            FixtureImport{"hyprimate_continuation_v1", "read_notices", 3},
        };
        std::array<Bytes, 11> bodies;
        literal(bodies[0], 128); literal(bodies[0], 42);
        bodies[0].insert(bodies[0].end(), {0x3a, 0, 0});
        call(bodies[0], 0, {0, 128, 2});
        literal(bodies[0], 128); literal(bodies[0], 99);
        bodies[0].insert(bodies[0].end(), {0x3a, 0, 0}); success(bodies[0]);
        call(bodies[1], 1, {}); call(bodies[1], 2, {0, 256, 2});
        call(bodies[1], 3, {512}); call(bodies[1], 5, {0, 1024, 2}); success(bodies[1]);
        call(bodies[2], 0, {1, 128, 1}); success(bodies[2]);
        call(bodies[3], 0, {0, 65532, 2}); success(bodies[3]);
        call(bodies[4], 0, {0, 128, 257}); success(bodies[4]);
        literal(bodies[5], 0); bodies[5].push_back(0x10); uleb(bodies[5], 4);
        literal(bodies[6], 0); bodies[6].push_back(0x10); uleb(bodies[6], 4); bodies[6].push_back(0x45);
        call(bodies[7], 6, {2048}); success(bodies[7]);
        call(bodies[8], 7, {}); call(bodies[8], 8, {0, 2048, 1}); success(bodies[8]);
        call(bodies[9], 8, {0, 65520, 1}); success(bodies[9]);
        call(bodies[10], 8, {0, 2048, 769}); success(bodies[10]);
        const auto bytes = fixture(imports, bodies);
        constexpr std::array<std::string_view, 11> exports{"f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10"};
        Module denied;
        expect(!denied.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowLifecycleV1),
            "continuation imports require explicit capability");
        Module module;
        if (!module.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowLifecycleV1, true)) {
            expect(false, "continuation imports prepare when declared"); return;
        }
        Instance instance;
        if (!instance.initialize(module)) { expect(false, "continuation instance initializes"); return; }
        Instance detached;
        if (!detached.initialize_continuation(module)) { expect(false, "fresh consumer Store initializes"); return; }
        ContinuationTestHost host;
        const std::array<std::uint16_t, 1> strides{4};
        const ContinuationInvocation producer{ContinuationPhase::ProducerProject, strides};
        const ContinuationInvocation consumer{ContinuationPhase::ConsumerUpdate, strides, 4};
        const ContinuationInvocation observe{ContinuationPhase::ProducerObserve, strides};
        begin_tick(instance, "continuation");
        begin_tick(detached, "continuation consumer");
        expect(instance.run_window(5, continuation_host, &host).has_value() && host.queries == 0,
            "ordinary lifecycle sees unavailable staging without trapping");
        expect(instance.run_continuation(6, continuation_host, &host, producer).has_value() && host.queries == 1,
            "declared producer sees available staging");
        expect(instance.run_continuation(0, continuation_host, &host, producer).has_value(),
            "producer stages declared records");
        expect(host.stages == 1 && host.staged[0] == std::byte{42},
            "staging copies during the import before guest mutation");
        expect(!detached.run_continuation(0, continuation_host, &host, consumer),
            "consumer cannot stage producer records");
        expect(!instance.run_continuation(1, continuation_host, &host, producer),
            "producer cannot read consumer records");
        expect(detached.run_continuation(1, continuation_host, &host, consumer).has_value() &&
            host.reads == 1 && host.metadata == 1,
            "consumer record imports are available only during update");
        expect(instance.run_continuation(7, continuation_host, &host, observe).has_value() && host.geometry == 1,
            "translated geometry is available in producer Observe");
        expect(instance.run_continuation(7, continuation_host, &host, producer).has_value() && host.geometry == 2,
            "translated geometry is available in producer Project");
        expect(!detached.run_continuation(7, continuation_host, &host, consumer) && host.geometry == 2,
            "consumer cannot read producer geometry");
        expect(detached.run_continuation(8, continuation_host, &host, consumer).has_value() && host.notices == 1,
            "bounded notices are available during consumer Update");
        expect(!instance.run_continuation(8, continuation_host, &host, observe),
            "producer Observe cannot read consumer notices");
        expect(!detached.run_continuation(9, continuation_host, &host, consumer) &&
            !detached.run_continuation(10, continuation_host, &host, consumer) && host.notices == 1,
            "notice range overflow and excessive count never reach host");
        for (unsigned i = 2; i != 5; ++i)
            expect(!instance.run_continuation(i, continuation_host, &host, producer),
                "unknown declaration, invalid pointer and oversized count trap");
        expect(host.stages == 1, "invalid ranges never reach the host");
    }
    void lifecycle_fuel_quantum() {
        Bytes loop;
        literal(loop, 0); literal(loop, 5'000'000);
        loop.insert(loop.end(), {0x36, 2, 0, 0x02, 0x40, 0x03, 0x40});
        literal(loop, 0); literal(loop, 0);
        loop.insert(loop.end(), {0x28, 2, 0});
        literal(loop, 1);
        loop.insert(loop.end(), {0x6b, 0x36, 2, 0});
        literal(loop, 0);
        loop.insert(loop.end(), {0x28, 2, 0, 0x0d, 0, 0x0b, 0x0b});
        success(loop);
        const std::array<Bytes, 1> bodies{loop};
        const auto bytes = fixture({}, bodies);
        constexpr std::array<std::string_view, 1> exports{"f0"};
        Module module;
        if (!module.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowLifecycleV1)) {
            expect(false, "fuel fixture prepares"); return;
        }
        Instance standard, extended;
        if (!standard.initialize(module) || !extended.initialize(module)) {
            expect(false, "fuel fixture stores initialize"); return;
        }
        WindowTestHost host;
        expect(!standard.begin_tick(0) && !standard.begin_tick(128'000'001),
            "lifecycle fuel rejects out-of-range budgets");
        expect(standard.begin_tick().has_value(), "default fuel begins");
        expect(!standard.run_window(0, window_host, &host), "default fuel traps expensive lifecycle work");
        expect(extended.begin_tick(128'000'000).has_value(), "declared maximum lifecycle fuel begins");
        expect(extended.run_window(0, window_host, &host).has_value(),
            "declared lifecycle fuel executes work exceeding default");
        bool exhausted = false;
        for (unsigned i = 0; i < 4 && !exhausted; ++i)
            exhausted = !extended.run_window(0, window_host, &host);
        expect(exhausted, "multiple lifecycle exports share one quantum");
    }

    void lifecycle_math_is_bounded_per_tick() {
        constexpr std::array imports{
            FixtureImport{"hyprimate_math_v1", "sin", 1, 1},
            FixtureImport{"hyprimate_math_v1", "exp", 1, 1},
            FixtureImport{"hyprimate_math_v1", "batch", 4, 5},
        };
        Bytes half;
        literal(half, 0); literal(half, 0);
        half.insert(half.end(), {0x36, 2, 0, 0x03, 0x40}); // counter; loop
        f64_literal(half, 0); half.push_back(0x10); uleb(half, 0);
        half.push_back(0x1a); // drop result
        literal(half, 0); literal(half, 0);
        half.insert(half.end(), {0x28, 2, 0});
        literal(half, 1); half.push_back(0x6a); half.insert(half.end(), {0x36, 2, 0});
        literal(half, 0); half.insert(half.end(), {0x28, 2, 0});
        literal(half, static_cast<std::int32_t>(LifecycleMathCallsPerTick / 2));
        half.insert(half.end(), {0x49, 0x0d, 0, 0x0b});
        success(half);
        const auto scalar = [](std::uint32_t index, double value) {
            Bytes body;
            f64_literal(body, value); body.push_back(0x10); uleb(body, index);
            body.push_back(0x1a); success(body);
            return body;
        };
        Bytes batch;
        for (int v : {1, 1024, 8192, 512}) literal(batch, v);
        batch.push_back(0x10); uleb(batch, 2); success(batch);
        const std::array bodies{half, scalar(0, 0), scalar(0, std::numeric_limits<double>::infinity()),
                                scalar(1, 1000), batch};
        const auto bytes = fixture(imports, bodies);
        constexpr std::array<std::string_view, 5> exports{"f0", "f1", "f2", "f3", "f4"};
        for (const auto profile : {ImportProfile::WindowLifecycleV1, ImportProfile::WindowLifecycleEdgeSidesV1,
                                   ImportProfile::WindowLifecycleHandoffV1,
                                   ImportProfile::WindowLifecycleHandoffEdgeSidesV1}) {
            Module module;
            if (!module.prepare(std::as_bytes(std::span(bytes)), exports, profile)) {
                expect(false, "lifecycle math fixture prepares"); continue;
            }
            Instance first, second;
            if (!first.initialize(module) || !second.initialize(module)) {
                expect(false, "lifecycle math stores initialize"); continue;
            }
            WindowTestHost host;
            ExecutionStatistics stats{};
            expect(!first.run_window(1, window_host, &host), "lifecycle math requires a tick");
            expect(first.begin_tick(MaxWorkerFuelPerQuantum).has_value(), "lifecycle math tick begins");
            if (!begin_tick(second, "isolated lifecycle math")) continue;
            expect(first.run_window(0, window_host, &host, &stats).has_value(), "observe math executes");
            expect(first.run_window(0, window_host, &host, &stats).has_value(), "project shares math budget");
            expect(stats.math_calls == LifecycleMathCallsPerTick && stats.host_calls == 0,
                   "lifecycle math statistics count calls separately");
            const auto exceeded = first.run_window(1, window_host, &host, &stats);
            expect(!exceeded && exceeded.error().find("Math call budget exceeded") != std::string::npos,
                   "lifecycle math traps beyond the shared tick budget");
            expect(!first.run_window(4, window_host, &host), "batch shares exhausted scalar quota");
            expect(second.run_window(1, window_host, &host).has_value(), "math quota is isolated per store");
            if (begin_tick(first, "reset lifecycle math")) {
                expect(first.run_window(1, window_host, &host).has_value(), "begin_tick resets math quota");
                expect(first.run_window(4, window_host, &host).has_value(), "batch uses reset quota");
                expect(!first.run_window(2, window_host, &host), "lifecycle math rejects non-finite input");
                expect(!first.run_window(3, window_host, &host), "lifecycle math rejects non-finite result");
            }
        }
    }
    void empty_math_batches_are_bounded() {
        constexpr std::array imports{
            FixtureImport{"hyprimate_math_v1", "batch", 4, 5},
            FixtureImport{"hyprimate_math_v1", "sin", 1, 1},
        };
        const auto empty = [](Bytes& body) {
            for (int value : {1, 8, 8, 0}) literal(body, value);
            body.push_back(0x10); uleb(body, 0);
        };
        Bytes half;
        literal(half, 0); literal(half, 0); half.insert(half.end(), {0x36, 2, 0, 0x03, 0x40});
        empty(half);
        literal(half, 0); literal(half, 0); half.insert(half.end(), {0x28, 2, 0});
        literal(half, 1); half.push_back(0x6a); half.insert(half.end(), {0x36, 2, 0});
        literal(half, 0); half.insert(half.end(), {0x28, 2, 0});
        literal(half, static_cast<std::int32_t>(LifecycleMathCallsPerTick / 2));
        half.insert(half.end(), {0x49, 0x0d, 0, 0x0b}); success(half);
        Bytes once; empty(once); success(once);
        Bytes scalar; f64_literal(scalar, 0); scalar.push_back(0x10); uleb(scalar, 1);
        scalar.push_back(0x1a); success(scalar);
        const std::array functions{half, once, scalar};
        const auto bytes = fixture(imports, functions);
        constexpr std::array<std::string_view, 3> exports{"f0", "f1", "f2"};
        Module module;
        if (!module.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowLifecycleV1)) {
            expect(false, "empty batch boundary fixture prepares"); return;
        }
        Instance first, sibling;
        if (!first.initialize(module) || !sibling.initialize(module)) {
            expect(false, "empty batch boundary stores initialize"); return;
        }
        WindowTestHost host;
        ExecutionStatistics stats{};
        expect(first.begin_tick(MaxWorkerFuelPerQuantum).has_value(), "empty batch boundary tick begins");
        if (!begin_tick(sibling, "empty batch sibling")) return;
        expect(first.run_window(0, window_host, &host, &stats).has_value(), "first half empty crossings succeeds");
        expect(first.run_window(0, window_host, &host, &stats).has_value(), "second half empty crossings succeeds");
        expect(stats.math_calls == 0 && stats.math_host_calls == LifecycleMathCallsPerTick,
               "empty batches consume crossings, not math operations");
        expect(!first.run_window(1, window_host, &host), "empty batch traps at crossing limit");
        expect(!first.run_window(2, window_host, &host), "scalar shares empty batch crossing limit");
        expect(sibling.run_window(1, window_host, &host).has_value(), "empty batch crossing limit is store-local");
        if (begin_tick(first, "empty batch reset"))
            expect(first.run_window(1, window_host, &host).has_value(), "tick resets empty batch crossing limit");
    }

    void math_batch_contract() {
        constexpr std::array imports{
            FixtureImport{"hyprimate_math_v1", "batch", 4, 5},
            FixtureImport{"hyprimate_math_v1", "sin", 1, 1},
            FixtureImport{"hyprimate_math_v1", "cos", 1, 1},
            FixtureImport{"hyprimate_math_v1", "exp", 1, 1},
            FixtureImport{"hyprimate_math_v1", "expm1", 1, 1},
            FixtureImport{"hyprimate_math_v1", "atan2", 2, 1},
            FixtureImport{"hyprimate_math_v1", "hypot", 2, 1},
            FixtureImport{"hyprimate_math_v1", "hypot3", 3, 1},
            FixtureImport{"hyprimate_math_v1", "pow", 2, 1},
        };
        const auto batch = [](Bytes& b, int op, int input, int output, int count) {
            for (int v : {op, input, output, count}) literal(b, v);
            b.push_back(0x10); uleb(b, 0);
        };
        const auto store = [](Bytes& b, int offset, double value) {
            literal(b, offset); f64_literal(b, value);
            b.insert(b.end(), {0x39, 0, 0}); // unaligned f64.store
        };
        std::vector<Bytes> bodies;
        const auto smallest = std::numeric_limits<double>::denorm_min();
        const auto largest = std::numeric_limits<double>::max();
        for (int op = 1; op <= 8; ++op) {
            const int arity = op <= 4 ? 1 : op == 7 ? 3 : 2;
            for (double x : {0.0, -0.0, smallest, -smallest, 1.0,
                             op == 3 || op == 4 || op == 8 ? 2.0 : largest}) {
                Bytes b;
                const double values[]{x, op == 8 ? 1.0 : 0.0, 0.0};
                for (int j = 0; j < arity; ++j) store(b, 1 + j * 8, values[j]);
                batch(b, op, 1, 101, 1);
                literal(b, 201);
                for (int j = 0; j < arity; ++j) f64_literal(b, values[j]);
                b.push_back(0x10); uleb(b, op);
                b.insert(b.end(), {0x39, 0, 0});
                literal(b, 101); b.insert(b.end(), {0x29, 0, 0});
                literal(b, 201); b.insert(b.end(), {0x29, 0, 0, 0x52}); // i64.ne
                bodies.push_back(std::move(b));
            }
        }
        const std::size_t valid_count = bodies.size();
        for (const auto& args : std::array{
                 std::array{0, 0, 32, 1}, std::array{9, 0, 32, 1},
                 std::array{1, 0, 8192, 513}, std::array{1, -1, 32, 1},
                 std::array{1, 65535, 32, 1}, std::array{1, 0, 65535, 1},
                 std::array{1, 0, 4, 1}, std::array{1, 65537, 0, 0}}) {
            Bytes b; batch(b, args[0], args[1], args[2], args[3]); success(b);
            bodies.push_back(std::move(b));
        }
        const auto invalid_end = bodies.size();
        for (const auto& [op, value] : std::array{
                 std::pair{1, std::numeric_limits<double>::infinity()},
                 std::pair{3, 1000.0}, std::pair{8, -1.0}}) {
            Bytes b; store(b, 1, value);
            if (op == 8) store(b, 9, 0.5);
            batch(b, op, 1, 101, 1); success(b); bodies.push_back(std::move(b));
        }
        Bytes zero; batch(zero, 1, 65536, 65536, 0); success(zero); bodies.push_back(std::move(zero));
        const auto bytes = fixture(imports, bodies);
        std::vector<std::string> names;
        std::vector<std::string_view> exports;
        names.reserve(bodies.size()); exports.reserve(bodies.size());
        for (std::size_t i = 0; i < bodies.size(); ++i) names.push_back("f" + std::to_string(i));
        for (const auto& n : names) exports.push_back(n);
        Module legacy;
        expect(!legacy.prepare(std::as_bytes(std::span(bytes)), exports), "legacy rejects math batch");
        constexpr std::array wrong_import{FixtureImport{"hyprimate_math_v1", "batch", 3, 0}};
        Bytes wrong_body; success(wrong_body);
        const std::array wrong_bodies{wrong_body};
        const auto wrong_bytes = fixture(wrong_import, wrong_bodies);
        constexpr std::array<std::string_view, 1> one_export{"f0"};
        Module wrong;
        expect(!wrong.prepare(std::as_bytes(std::span(wrong_bytes)), one_export, ImportProfile::WindowLifecycleV1),
               "batch rejects incorrect import signature");
        Module worker;
        const auto worker_prepared = worker.prepare(std::as_bytes(std::span(bytes)), one_export,
                                                    ImportProfile::WindowWorkerV1);
        if (!worker_prepared) std::cerr << "INFO: worker batch admission: " << worker_prepared.error() << '\n';
        expect(worker_prepared.has_value(), "worker profile admits batch");
        Module module;
        if (!module.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowLifecycleV1)) {
            expect(false, "math batch fixture prepares"); return;
        }
        Instance instance, sibling;
        if (!instance.initialize(module) || !sibling.initialize(module)) {
            expect(false, "math batch stores initialize"); return;
        }
        WindowTestHost host;
        ExecutionStatistics stats{};
        if (!begin_tick(instance, "batch") || !begin_tick(sibling, "batch sibling")) return;
        for (std::size_t i = 0; i < valid_count; ++i)
            expect(instance.run_window(i, window_host, &host, &stats).has_value(),
                   "batch matches scalar bitwise");
        expect(stats.math_calls == 2 * valid_count && stats.math_host_calls == 2 * valid_count &&
               stats.host_calls == 0, "batch and scalar measurements count operations and crossings");
        for (std::size_t i = valid_count; i < invalid_end; ++i)
            expect(!instance.run_window(i, window_host, &host), "malformed batch traps");
        for (std::size_t i = invalid_end; i + 1 < bodies.size(); ++i)
            expect(!instance.run_window(i, window_host, &host), "nonfinite batch traps");
        expect(instance.run_window(bodies.size() - 1, window_host, &host).has_value(), "empty batch accepts end offsets");
        expect(sibling.run_window(0, window_host, &host).has_value(), "batch traps isolate sibling store");
        if (begin_tick(instance, "batch reset"))
            expect(instance.run_window(0, window_host, &host).has_value(), "batch works after tick reset");
    }


    void window_profile_and_leases() {
        constexpr std::array<std::string_view, 1> one_export{"f0"};
        const std::array<Bytes, 1> noop{Bytes{0x41, 0}};
        auto admission = [&](std::string_view module, std::string_view field, std::uint32_t arity,
                             ImportProfile profile, bool accepted, std::string_view label) {
            const std::array imports{FixtureImport{module, field, arity}};
            const auto bytes = fixture(imports, noop);
            Module candidate;
            expect(candidate.prepare(std::as_bytes(std::span(bytes)), one_export, profile).has_value() == accepted, label);
        };
        for (const auto field : {"observation", "step_result", "pose_result"}) {
            admission("hyprimate_window_v1", field, 1, ImportProfile::WindowLifecycleV1, true, "window record import admitted");
            admission("hyprimate_window_v1", field, 1, ImportProfile::Legacy, false, "window record import rejected by legacy");
            admission("hyprimate_window_v1", field, 2, ImportProfile::WindowLifecycleV1, false, "bad window signature rejected");
        }
        admission("hyprimate_window_v1", "output_layout", 1, ImportProfile::WindowLifecycleV1,
                  true, "output layout import admitted for synchronous lifecycle");
        admission("hyprimate_window_v1", "output_layout", 2, ImportProfile::WindowLifecycleV1,
                  false, "output layout rejects incorrect signature");
        admission("hyprimate_window_v1", "output_layout", 1, ImportProfile::Legacy,
                  false, "legacy rejects output layout import");
        admission("hyprimate_window_v1", "output_layout", 1, ImportProfile::WindowWorkerV3,
                  false, "worker rejects output layout import");
        admission("hyprimate_window_v1", "stage_output", 3, ImportProfile::WindowLifecycleV1, true, "stage import admitted");
        admission("hyprimate_window_v1", "stage_output", 2, ImportProfile::WindowLifecycleV1, false, "bad stage signature rejected");
        admission("hyprimate_window_v1", "last_promoted_tick", 1, ImportProfile::WindowLifecycleV1,
                  true, "receipt import admitted");
        admission("hyprimate_window_v1", "last_promoted_tick", 2, ImportProfile::WindowLifecycleV1,
                  false, "malformed receipt signature rejected");
        admission("hyprimate_window_v1", "last_promoted_tick", 1, ImportProfile::Legacy,
                  false, "legacy profile rejects receipt import");
        admission("hyprimate_window_v1", "stage_output", 3, ImportProfile::Legacy, false, "legacy cannot stage");
        admission("hyprimate_window_v1", "edge_sides", 0, ImportProfile::WindowLifecycleEdgeSidesV1,
                  true, "edge sides import admitted for opted-in lifecycle");
        admission("hyprimate_window_v1", "edge_sides", 1, ImportProfile::WindowLifecycleEdgeSidesV1,
                  false, "edge sides rejects arguments");
        admission("hyprimate_window_v1", "edge_sides", 0, ImportProfile::WindowLifecycleV1,
                  false, "edge sides unavailable without opt-in");
        admission("hyprimate_window_v1", "edge_sides", 0, ImportProfile::Legacy,
                  false, "edge sides unavailable to legacy");
        for (const auto field : {"frame", "upload", "upload_indices"})
            admission("hyprimate_v1", field, field == std::string_view("frame") ? 1 : 3,
                      ImportProfile::WindowLifecycleV1, false, "legacy-only import rejected by window profile");
        for (const auto field : {"parameter", "set_parameter", "output_info"})
            admission("hyprimate_v1", field, 2, ImportProfile::WindowLifecycleV1, true, "shared import admitted");
        admission("other", "observation", 1, ImportProfile::WindowLifecycleV1, false, "foreign import module rejected");

        constexpr std::array imports{
            FixtureImport{"hyprimate_window_v1", "observation", 1},
            FixtureImport{"hyprimate_window_v1", "stage_output", 3},
            FixtureImport{"hyprimate_window_v1", "step_result", 1},
            FixtureImport{"hyprimate_window_v1", "pose_result", 1},
        };
        std::array<Bytes, 15> functions;
        call(functions[0], 0, {8});
        call(functions[0], 1, {7, 1024, 4});
        literal(functions[0], 1); functions[0].insert(functions[0].end(), {0x40, 0, 0x1a}); // memory.grow
        literal(functions[0], 1024); literal(functions[0], 42);
        functions[0].insert(functions[0].end(), {0x3a, 0, 0}); // i32.store8
        success(functions[0]);
        call(functions[1], 0, {4}); success(functions[1]);
        call(functions[2], 0, {131064}); success(functions[2]);
        call(functions[3], 1, {0, 4, 0}); success(functions[3]);
        call(functions[4], 1, {0, 0, 0}); success(functions[4]);
        call(functions[5], 1, {0, 1024, 4}); functions[5].push_back(0x00); success(functions[5]);
        call(functions[6], 1, {0, 1024, 4}); literal(functions[6], 1);
        call(functions[7], 1, {1, 65536, 4}); success(functions[7]);
        for (std::size_t i = 0; i < HostCallsPerTick; ++i) call(functions[8], 0, {8});
        success(functions[8]);
        literal(functions[9], 128); functions[9].insert(functions[9].end(), {0x40, 0, 0x1a});
        call(functions[9], 1, {0, 0, 8388608}); success(functions[9]);
        call(functions[10], 1, {0, 4, 4}); success(functions[10]);
        call(functions[11], 2, {8}); call(functions[11], 3, {56}); success(functions[11]);
        call(functions[12], 1, {0, 2, 4}); success(functions[12]);
        functions[13] = {0x03, 0x40, 0x0c, 0x00, 0x0b}; success(functions[13]); // infinite loop
        call(functions[14], 1, {0, -4, 8}); success(functions[14]);
        const auto bytes = fixture(imports, functions);
        constexpr std::array<std::string_view, 15> exports{
            "f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11", "f12", "f13", "f14"};
        Module module;
        if (!module.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowLifecycleV1)) {
            expect(false, "window fixture prepares"); return;
        }
        Instance instance;
        if (!instance.initialize(module)) { expect(false, "window fixture initializes"); return; }
        WindowTestHost host{&instance};
        ReadState read{&instance};
        expect(!instance.with_read_range(1024, 4, read_window, &read), "borrow before successful invocation rejected");
        begin_tick(instance, "window growth");
        expect(!instance.run(0, host_callback, nullptr), "legacy invocation rejects window module");
        ExecutionStatistics stats;
        expect(instance.run_window(0, window_host, &host, &stats).has_value(), "window invocation and growth succeed");
        expect(host.slot == 7 && host.offset == 1024 && host.reentry_rejected, "window host receives offset and rejects Store reentry");
        expect(stats.host_calls == 2 && stats.transfer_bytes == WindowObservationBytes + 4, "window transfers counted once");
        expect(instance.with_read_range(1024, 4, read_window, &read).has_value() && read.first == 42 && read.reentry_rejected,
               "borrow resolves final grown memory and rejects reentry");
        expect(instance.with_read_range(1024, 4, read_window, &read).has_value(), "reborrow succeeds without charging");
        expect(!instance.with_read_range(1028, 4, read_window, &read), "unstaged range rejected");
        expect(!instance.with_read_range(1025, 4, read_window, &read), "unaligned borrow rejected");
        expect(!instance.with_read_range(0xfffffffcu, 8, read_window, &read), "overflowing borrow rejected");
        const auto calls = host.calls;
        expect(!instance.run_window(1, window_host, &host), "misaligned record rejected");
        expect(!instance.run_window(2, window_host, &host), "out-of-bounds record rejected");
        expect(!instance.run_window(3, window_host, &host), "noncanonical empty stage rejected");
        expect(!instance.run_window(12, window_host, &host), "misaligned stage rejected");
        expect(!instance.run_window(14, window_host, &host), "overflowing stage rejected");
        expect(host.calls == calls, "invalid imports never reach host");
        expect(!instance.with_read_range(1024, 4, read_window, &read), "failed invocation invalidates prior stage");
        expect(instance.run_window(4, window_host, &host).has_value() &&
               instance.with_read_range(0, 0, read_window, &read).has_value(), "canonical empty stage is borrowable");
        expect(!instance.run_window(5, window_host, &host) &&
               !instance.with_read_range(1024, 4, read_window, &read), "trap after staging cannot publish a lease");
        expect(!instance.run_window(6, window_host, &host) &&
               !instance.with_read_range(1024, 4, read_window, &read), "nonzero return cannot publish a lease");
        expect(instance.run_window(7, window_host, &host).has_value() &&
               instance.with_read_range(65536, 4, read_window, &read).has_value(), "grown memory may be staged in a later export");
        expect(!instance.with_read_range(1024, 4, read_window, &read), "new export invalidates old staged range");
        begin_tick(instance, "window budget");
        expect(!instance.with_read_range(65536, 4, read_window, &read), "new tick invalidates old stage");
        expect(instance.run_window(8, window_host, &host).has_value(), "window uses the full host-call budget");
        expect(!instance.run_window(4, window_host, &host), "window phases share the host-call budget");
        begin_tick(instance, "window record sizes");
        expect(instance.run_window(11, window_host, &host).has_value(), "step and pose exact wire sizes reach host");
        begin_tick(instance, "window transfer budget");
        ExecutionStatistics transfer_stats;
        expect(instance.run_window(9, window_host, &host, &transfer_stats).has_value(), "window stages full transfer budget");
        expect(transfer_stats.transfer_bytes == TransferBytesPerTick, "stage charges its exact byte count");
        expect(!instance.run_window(10, window_host, &host), "window phases share transfer budget");
        begin_tick(instance, "window fuel budget");
        expect(!instance.run_window(13, window_host, &host), "window guest fuel exhaustion traps");
        expect(!instance.run_window(4, window_host, &host), "window phases share the fuel budget");
        begin_tick(instance, "window fuel reset");
        expect(instance.run_window(4, window_host, &host).has_value(), "window guest recovers on a new tick");
    }
    void edge_sides_import_returns_mask() {
        constexpr std::array imports{FixtureImport{"hyprimate_window_v1", "edge_sides", 0}};
        Bytes function;
        function.push_back(0x10); uleb(function, 0); // call edge_sides with no arguments
        literal(function, 0x21);
        function.push_back(0x46); // i32.eq
        function.push_back(0x45); // i32.eqz: expected mask produces successful status
        const std::array functions{function};
        const auto bytes = fixture(imports, functions);
        constexpr std::array<std::string_view, 1> exports{"f0"};
        Module module;
        expect(module.prepare(std::as_bytes(std::span(bytes)), exports,
            ImportProfile::WindowLifecycleEdgeSidesV1).has_value(), "edge sides dispatch fixture prepares");
        Instance instance;
        expect(instance.initialize(module).has_value(), "edge sides dispatch fixture initializes");
        WindowTestHost host{.edge_sides_value = 0x21};
        begin_tick(instance, "edge sides import");
        ExecutionStatistics stats;
        expect(instance.run_window(0, window_host, &host, &stats).has_value(),
            "zero-argument edge sides import returns the configured nonnegative mask");
        expect(host.edge_sides_calls == 1 && stats.host_calls == 1 && stats.transfer_bytes == 0,
            "edge sides import is host-call metered without memory transfer");
    }

    void receipt_import_is_bounded() {
        constexpr std::array imports{FixtureImport{"hyprimate_window_v1", "last_promoted_tick", 1}};
        std::array<Bytes, 3> functions;
        call(functions[0], 0, {8}); success(functions[0]);
        call(functions[1], 0, {4}); success(functions[1]);
        call(functions[2], 0, {65532}); success(functions[2]);
        const auto bytes = fixture(imports, functions);
        constexpr std::array<std::string_view, 3> exports{"f0", "f1", "f2"};
        Module module;
        expect(module.prepare(std::as_bytes(std::span(bytes)), exports,
                              ImportProfile::WindowLifecycleV1).has_value(),
               "receipt bounds fixture prepares");
        Instance instance;
        expect(instance.initialize(module).has_value(), "receipt bounds fixture initializes");
        WindowTestHost host{&instance};
        begin_tick(instance, "receipt import");
        ExecutionStatistics stats;
        expect(instance.run_window(0, window_host, &host, &stats).has_value(),
               "aligned eight-byte receipt import succeeds");
        expect(stats.host_calls == 1 && stats.transfer_bytes == sizeof(std::uint64_t),
               "receipt counts against host-call and transfer budgets");
        const auto calls = host.calls;
        expect(!instance.run_window(1, window_host, &host), "misaligned receipt pointer traps");
        expect(!instance.run_window(2, window_host, &host), "out-of-bounds receipt pointer traps");
        expect(host.calls == calls, "malformed receipt ranges never reach host");
    }

    void worker_profile_and_publication() {
        constexpr std::array<std::string_view, 1> exports{"f0"};
        const std::array<Bytes, 1> noop{Bytes{0x41, 0}};
        const auto admission_as = [&](FixtureImport import, ImportProfile profile, bool accepted) {
            const std::array imports{import};
            const auto bytes = fixture(imports, noop);
            Module module;
            expect(module.prepare(std::as_bytes(std::span(bytes)), exports, profile).has_value() == accepted,
                   "worker import allowlist");
        };
        const auto admission = [&](FixtureImport import, bool accepted) {
            admission_as(import, ImportProfile::WindowWorkerV1, accepted);
        };
        for (const auto field : {"job", "result"}) {
            admission({"hyprimate_window_worker_v1", field, 1}, true);
            admission({"hyprimate_window_worker_v1", field, 2}, false);
        }
        for (const auto field : {"pose_result", "observation", "step_result", "last_promoted_tick", "edge_sides"})
            admission({"hyprimate_window_v1", field, field == std::string_view("edge_sides") ? 0U : 1U},
                      field == std::string_view("pose_result"));
        admission({"hyprimate_window_v1", "stage_output", 3}, true);
        for (const auto field : {"parameter", "output_info", "set_parameter"})
            admission({"hyprimate_v1", field, 2}, field != std::string_view("set_parameter"));
        admission({"hyprimate_v1", "upload", 3}, false);
        admission({"hyprimate_v1", "upload_indices", 3}, false);
        admission({"wasi_snapshot_preview1", "proc_exit", 1}, false);
        for (const auto field : {"publication", "stage_handoff", "read_handoff"}) {
            const bool stage = field == std::string_view("stage_handoff");
            const auto arity = field == std::string_view("publication") ? 1U : 2U;
            admission_as({"hyprimate_window_worker_v3", field, arity}, ImportProfile::WindowWorkerV3, true);
            admission_as({"hyprimate_window_worker_v3", field, arity == 1 ? 2U : 1U},
                         ImportProfile::WindowWorkerV3, false);
            admission_as({"hyprimate_window_worker_v3", field, arity}, ImportProfile::WindowWorkerV1, false);
            admission_as({"hyprimate_window_worker_v3", field, arity}, ImportProfile::WindowWorkerResizeV2, false);
            admission_as({"hyprimate_window_worker_v3", field, arity},
                         ImportProfile::WindowLifecycleHandoffV1, stage);
            admission_as({"hyprimate_window_worker_v3", field, arity},
                         ImportProfile::WindowLifecycleHandoffEdgeSidesV1, stage);
        }
        admission_as({"hyprimate_window_worker_v3", "obstacles", 1}, ImportProfile::WindowWorkerV3, false);
        admission_as({"hyprimate_window_worker_v3", "obstacles", 1}, ImportProfile::WindowWorkerV3Obstacles, true);
        admission_as({"hyprimate_window_worker_v3", "obstacles", 2}, ImportProfile::WindowWorkerV3Obstacles, false);
        admission_as({"hyprimate_window_worker_v3", "obstacles", 1}, ImportProfile::WindowWorkerResizeV2, false);
        HyprimateWindowWorkerObstaclesV3 obstacles{};
        expect(valid_worker_obstacles(obstacles), "empty obstacle snapshot is valid");
        obstacles.count = 1;
        obstacles.boxes[0][2] = 1;
        obstacles.boxes[0][3] = 1;
        expect(valid_worker_obstacles(obstacles), "one obstacle is valid");
        obstacles.count = HYPRIMATE_WINDOW_WORKER_MAX_OBSTACLES;
        for (auto &box : obstacles.boxes) { box[2] = 1; box[3] = 1; }
        expect(valid_worker_obstacles(obstacles), "32 obstacles are valid");
        ++obstacles.count;
        expect(!valid_worker_obstacles(obstacles), "obstacle overflow is rejected");
        --obstacles.count;
        obstacles.boxes[3][0] = std::numeric_limits<double>::quiet_NaN();
        expect(!valid_worker_obstacles(obstacles), "nonfinite obstacle is rejected");
        obstacles.boxes[3][0] = 0;
        obstacles.boxes[3][2] = 0;
        expect(!valid_worker_obstacles(obstacles), "empty obstacle rectangle is rejected");
        obstacles.boxes[3][2] = 1;
        obstacles.reserved = 1;
        expect(!valid_worker_obstacles(obstacles), "reserved obstacle bits are rejected");
        obstacles = {};
        obstacles.boxes[31][0] = 1;
        expect(!valid_worker_obstacles(obstacles), "nonzero unused obstacle slots are rejected");
        for (const auto field : {"job", "result"}) {
            admission_as({"hyprimate_window_worker_v1", field, 1}, ImportProfile::WindowWorkerResizeV2, true);
            admission_as({"hyprimate_window_worker_v1", field, 1}, ImportProfile::WindowWorkerV3, true);
        }

        // Scalar math is available to lifecycle and worker profiles and the private Paper probe, with exact f64 signatures.
        for (const auto field : {"sin", "cos", "exp", "expm1", "atan2", "hypot", "hypot3", "pow"}) {
            const auto arity = field == std::string_view("hypot3") ? 3U :
                field == std::string_view("atan2") || field == std::string_view("hypot") ||
                field == std::string_view("pow") ? 2U : 1U;
            for (unsigned signature = 0; signature <= 4; ++signature) {
                const std::array math_import{FixtureImport{"hyprimate_math_v1", field, arity, signature}};
                const auto math_bytes = fixture(math_import, noop);
                for (auto profile : {ImportProfile::Legacy, ImportProfile::WindowLifecycleV1,
                                     ImportProfile::WindowLifecycleEdgeSidesV1, ImportProfile::WindowLifecycleHandoffV1,
                                     ImportProfile::WindowLifecycleHandoffEdgeSidesV1, ImportProfile::PaperOpenFiberProbe,
                                     ImportProfile::WindowWorkerV1, ImportProfile::WindowWorkerResizeV2,
                                     ImportProfile::WindowWorkerV3, ImportProfile::WindowWorkerV3Obstacles}) {
                    Module candidate;
                    const bool accepted = signature == 1 &&
                        (profile != ImportProfile::Legacy && profile != ImportProfile::PaperOpenFiberProbe
#ifdef WASMTIME_FEATURE_ASYNC
                         || profile == ImportProfile::PaperOpenFiberProbe
#endif
                        );
                    expect(candidate.prepare(std::as_bytes(std::span(math_bytes)), exports, profile).has_value() == accepted,
                           "math profile and exact signature");
                }
            }
            const std::array wrong_arity{FixtureImport{"hyprimate_math_v1", field, arity == 1 ? 2U : 1U, 1}};
            const auto math_bytes = fixture(wrong_arity, noop);
            for (const auto profile : {ImportProfile::WindowLifecycleV1, ImportProfile::WindowWorkerV1}) {
                Module candidate;
                expect(!candidate.prepare(std::as_bytes(std::span(math_bytes)), exports, profile),
                       "math wrong arity rejected");
            }
        }

        constexpr std::array imports{
            FixtureImport{"hyprimate_window_worker_v1", "job", 1},
            FixtureImport{"hyprimate_window_worker_v1", "result", 1},
            FixtureImport{"hyprimate_window_v1", "pose_result", 1},
            FixtureImport{"hyprimate_window_v1", "stage_output", 3},
        };
        auto store = [](Bytes& body, std::int32_t address, std::int32_t value) {
            literal(body, address); literal(body, value);
            body.insert(body.end(), {0x36, 2, 0}); // i32.store, aligned
        };
        const auto job = [] {
            HyprimateWindowWorkerJobV1 result{};
            result.op = HYPRIMATE_WINDOW_WORKER_BEGIN;
            result.serial = 1;
            auto& o = result.observation;
            o.tick = 1; o.event = HYPRIMATE_MOVE; o.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
            o.phase = HYPRIMATE_WINDOW_PROJECT; o.scale = 1;
            for (auto* box : {o.body, o.capture, o.goal_body, o.rest_capture, o.screen, o.work_area}) {
                box[2] = 100; box[3] = 100;
            }
            return result;
        }();
        {
            constexpr std::array math_imports{
                FixtureImport{"hyprimate_window_worker_v1", "job", 1},
                FixtureImport{"hyprimate_window_worker_v1", "result", 1},
                FixtureImport{"hyprimate_window_v1", "pose_result", 1},
                FixtureImport{"hyprimate_window_v1", "stage_output", 3},
                FixtureImport{"hyprimate_math_v1", "sin", 1, 1},
                FixtureImport{"hyprimate_math_v1", "cos", 1, 1},
                FixtureImport{"hyprimate_math_v1", "exp", 1, 1},
                FixtureImport{"hyprimate_math_v1", "atan2", 2, 1},
                FixtureImport{"hyprimate_math_v1", "hypot", 2, 1},
                FixtureImport{"hyprimate_math_v1", "hypot3", 3, 1},
                FixtureImport{"hyprimate_math_v1", "expm1", 1, 1},
                FixtureImport{"hyprimate_math_v1", "pow", 2, 1},
                FixtureImport{"hyprimate_math_v1", "batch", 4, 5},
            };
            for (int mode = 0; mode < 7; ++mode) {
                Bytes body;
                call(body, 0, {8});
                const auto math_call = [&](unsigned index, double a, double b, double expected, bool binary) {
                    f64_literal(body, a);
                    if (binary) f64_literal(body, b);
                    body.push_back(0x10); uleb(body, index);
                    f64_literal(body, expected);
                    body.insert(body.end(), {0x61, 0x45, 0x04, 0x40, 0x00, 0x0b}); // eq; if !eq trap
                };
                if (mode == 0) {
                    math_call(4, 0, 0, 0, false);
                    math_call(5, 0, 0, 1, false);
                    math_call(6, 0, 0, 1, false);
                    math_call(7, 0, 1, 0, true);
                    math_call(8, 3, 4, 5, true);
                    f64_literal(body, 3); f64_literal(body, 4); f64_literal(body, 12);
                    body.push_back(0x10); uleb(body, 9); f64_literal(body, 13);
                    body.insert(body.end(), {0x61, 0x45, 0x04, 0x40, 0x00, 0x0b});
                    math_call(10, 0, 0, 0, false);
                    math_call(11, 2, 3, 8, true);
                } else if (mode == 1) {
                    math_call(6, 1000, 0, 0, false); // exp overflows
                } else if (mode == 2) {
                    math_call(4, std::numeric_limits<double>::infinity(), 0, 0, false);
                } else if (mode == 5 || mode == 6) {
                    const auto do_batch = [&](int count) {
                        for (int v : {1, 2048, 8192, count}) literal(body, v);
                        body.push_back(0x10); uleb(body, 12);
                    };
                    if (mode == 6) {
                        store(body, 1024, 0);
                        body.insert(body.end(), {0x03, 0x40});
                        do_batch(512);
                        literal(body, 1024); literal(body, 1024);
                        body.insert(body.end(), {0x28, 2, 0});
                        literal(body, 1); body.push_back(0x6a); body.insert(body.end(), {0x36, 2, 0});
                        literal(body, 1024); body.insert(body.end(), {0x28, 2, 0});
#ifdef WASMTIME_FEATURE_ASYNC
                        literal(body, static_cast<std::int32_t>(WorkerMathCallsPerQuantum * MaxWorkerQuanta / 512 - 1));
#else
                        literal(body, static_cast<std::int32_t>(WorkerMathCallsPerQuantum / 512 - 1));
#endif
                        body.insert(body.end(), {0x49, 0x0d, 0, 0x0b});
                        do_batch(511);
                    }
                    do_batch(2);
                } else {
                    store(body, 1024, 0);
                    body.insert(body.end(), {0x03, 0x40}); // loop
                    f64_literal(body, 0); body.push_back(0x10); uleb(body, 4); body.push_back(0x1a);
                    literal(body, 1024); literal(body, 1024);
                    body.insert(body.end(), {0x28, 2, 0}); // i32.load
                    literal(body, 1); body.push_back(0x6a); body.insert(body.end(), {0x36, 2, 0});
                    literal(body, 1024); body.insert(body.end(), {0x28, 2, 0});
                    literal(body, static_cast<std::int32_t>(WorkerMathCallsPerQuantum * MaxWorkerQuanta + (mode == 3)));
                    body.insert(body.end(), {0x49, 0x0d, 0, 0x0b}); // lt_u; br_if loop; end
                }
                store(body, 620, 0x3ff00000); store(body, 628, 0x3ff00000);
                call(body, 2, {600}); call(body, 3, {0, 712, 4});
                store(body, 704, HYPRIMATE_WINDOW_WORKER_POSE); call(body, 1, {704}); success(body);
                const std::array functions{body};
                const auto bytes = fixture(math_imports, functions);
                Module module;
                if (!module.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowWorkerV1)) {
                    expect(false, "math worker prepares"); continue;
                }
                auto reservation = StoreReservation::try_acquire();
                Instance instance;
                if (!instance.initialize_worker(module, std::move(reservation))) {
                    expect(false, "math worker initializes"); continue;
                }
                constexpr std::array specs{WorkerOutputSpec{WorkerOutputFormat::F32, 4, 0}};
                WorkerPacket packet{};
                std::array<std::byte, 4> storage{};
                ExecutionStatistics stats{};
                auto result = instance.run_worker(job, {}, specs, packet, storage, &stats);
                // A long math loop yields at fuel quanta; poll the same invocation to its end.
                while (result && *result == WorkerStatus::Pending)
                    result = instance.run_worker(job, {}, specs, packet, storage, &stats);
                const bool accepted = mode == 0 || mode == 4 || mode == 5;
                expect(bool(result) == accepted, "math worker execution and finite budget");
                if (accepted && result) {
                    expect(stats.host_calls == 4, "math has a separate callback budget");
                    if (mode == 5)
                        expect(stats.math_calls == 2 && stats.math_host_calls == 1,
                               "worker batch counts operations separately from crossings");
                    auto advance = job; advance.op = HYPRIMATE_WINDOW_WORKER_ADVANCE; ++advance.serial;
                    expect(instance.run_worker(advance, {}, specs, packet, storage).has_value(),
                           "math budget resets each worker quantum");
                } else if (!accepted) {
                    if (mode == 6) {
#ifdef WASMTIME_FEATURE_ASYNC
                        constexpr auto limit = WorkerMathCallsPerQuantum * MaxWorkerQuanta;
#else
                        constexpr auto limit = WorkerMathCallsPerQuantum;
#endif
                        expect(stats.math_calls == limit - 1,
                               "worker rejects batch exceeding remaining quota before evaluation");
                    }
                    expect(packet.output_count == 0, "math failure publishes no output");
                    auto advance = job; advance.op = HYPRIMATE_WINDOW_WORKER_ADVANCE; ++advance.serial;
                    expect(!instance.run_worker(advance, {}, specs, packet, storage), "math failure retires worker");
                }
            }
        }
        // Each case owns a fresh store: any invalid invocation is terminal.
        const auto run_case = [&](int mode, bool accepted, WorkerStatus status = WorkerStatus::Pose) {
            Bytes body;
            call(body, 0, {8});
            if (mode == 5) call(body, 0, {8}); // duplicate job
            if (mode != 2) {
                store(body, 620, 0x3ff00000); store(body, 628, 0x3ff00000); // pose width and height = 1
                call(body, 2, {600});
                if (mode == 11) call(body, 3, {0, 0, 0});
                else if (mode == 12) call(body, 3, {0, 2, 4});
                else if (mode == 13) call(body, 3, {0, 65536, 4});
                else if (mode != 3) call(body, 3, {0, 712, 4});
                if (mode == 4) call(body, 3, {0, 712, 4}); // duplicate output
                if (mode == 0) store(body, 712, 0x3f800000); // copied after return, not at stage call
                if (mode == 8) store(body, 712, 0x7f800000); // infinity after staging
            }
            store(body, 704, mode == 2 ? HYPRIMATE_WINDOW_WORKER_COMPLETE : HYPRIMATE_WINDOW_WORKER_POSE);
            if (mode == 6) store(body, 708, 1); // reserved result word
            if (mode != 7) call(body, 1, {704});
            if (mode == 9) call(body, 1, {704});
            if (mode == 10) body.push_back(0x00); // trap after staging
            success(body);
            const std::array functions{body};
            const auto bytes = fixture(imports, functions);
            Module module;
            if (!module.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowWorkerV1)) {
                expect(false, "worker fixture prepares"); return;
            }
            auto reservation = StoreReservation::try_acquire();
            Instance instance;
            if (!instance.initialize_worker(module, std::move(reservation))) {
                expect(false, "worker fixture initializes"); return;
            }
            expect(!reservation, "worker takes reservation");
            WorkerPacket packet{};
            std::array<std::byte, 8> storage{};
            constexpr std::array capacities{WorkerOutputSpec{WorkerOutputFormat::F32, 4, 0}};
            auto input = job;
            if (mode == 14) input.reserved = 1;
            if (mode == 15) input.op = HYPRIMATE_WINDOW_WORKER_ADVANCE;
            const auto result = instance.run_worker(input, {}, capacities, packet, storage);
            expect(result.has_value() == accepted, "worker invocation validity");
            if (accepted && result) {
                expect(*result == status, "worker result status");
                if (status == WorkerStatus::Pose) {
                    expect(packet.output_count == 1 && packet.outputs[0].end == (mode == 11 ? 0u : 4u) &&
                           packet.outputs[0].max_index == 0, "worker copied declared output");
                    if (mode == 0) {
                        float copied{};
                        std::memcpy(&copied, storage.data(), sizeof copied);
                        expect(copied == 1.0f, "worker copies final staged memory");
                    }
                    auto advance = job; advance.op = HYPRIMATE_WINDOW_WORKER_ADVANCE; ++advance.serial;
                    expect(instance.run_worker(advance, {}, capacities, packet, storage).has_value(),
                           "worker accepts ordered advance");
                } else {
                    auto advance = job; advance.op = HYPRIMATE_WINDOW_WORKER_ADVANCE; ++advance.serial;
                    expect(!instance.run_worker(advance, {}, capacities, packet, storage), "complete worker is terminal");
                }
            } else {
                expect(packet.output_count == 0, "failed worker has no packet");
                auto advance = job; advance.op = HYPRIMATE_WINDOW_WORKER_ADVANCE; ++advance.serial;
                expect(!instance.run_worker(advance, {}, capacities, packet, storage), "worker fault is terminal");
            }
        };
        run_case(0, true);
        run_case(2, true, WorkerStatus::Complete);
        run_case(11, true);
        for (int mode : {3, 4, 5, 6, 7, 8, 9, 10, 12, 13, 14, 15}) run_case(mode, false);

        // v2 retains the v1 import surface, but has a distinct Resize identity.
        for (int mode = 0; mode < 8; ++mode) {
            Bytes body;
            call(body, 0, {8});
            store(body, 620, 0x3ff00000); store(body, 628, 0x3ff00000);
            call(body, 2, {600}); call(body, 3, {0, 712, 4});
            store(body, 704, HYPRIMATE_WINDOW_WORKER_POSE); call(body, 1, {704}); success(body);
            const std::array functions{body};
            const auto bytes = fixture(imports, functions);
            Module module;
            if (!module.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowWorkerResizeV2)) {
                expect(false, "resize worker fixture prepares"); continue;
            }
            Instance instance; auto reservation = StoreReservation::try_acquire();
            if (!instance.initialize_worker(module, std::move(reservation))) {
                expect(false, "resize worker fixture initializes"); continue;
            }
            auto input = job;
            auto &observation = input.observation;
            observation.event = HYPRIMATE_RESIZE;
            observation.acquisition_seed = 4; observation.event_seed = 7;
            observation.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED |
                                       HYPRIMATE_WINDOW_RESIZED;
            for (auto *box : {observation.motion_from_body, observation.motion_from_capture,
                              observation.motion_body, observation.motion_capture}) {
                box[2] = 100; box[3] = 100;
            }
            if (mode == 1) observation.event = HYPRIMATE_MOVE;
            if (mode == 2) observation.motion_flags &= ~HYPRIMATE_WINDOW_TRANSLATED;
            if (mode == 3) observation.motion_capture[2] = 0;
            if (mode == 4) observation.flags |= HYPRIMATE_WINDOW_WORKSPACE_MOVING;
            WorkerPacket packet{}; std::array<std::byte, 4> storage{};
            constexpr std::array specs{WorkerOutputSpec{WorkerOutputFormat::F32, 4, 0}};
            ExecutionStatistics stats{};
            const auto begin = instance.run_worker(input, {}, specs, packet, storage, &stats);
            expect(bool(begin) == (mode == 0 || mode >= 5), "resize BEGIN boundary");
            if (!begin) continue;
            expect(stats.worker_fuel > 0, "worker fuel is measured");
            input.op = HYPRIMATE_WINDOW_WORKER_ADVANCE; ++input.serial; ++observation.tick;
            if (mode == 5) ++observation.event_seed;
            if (mode == 6) observation.screen[2] += 1;
            if (mode == 7) observation.flags |= HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
            const auto advance = instance.run_worker(input, {}, specs, packet, storage);
            expect(bool(advance) == (mode == 0), "resize identity and workspace boundary");
        }

        // Descriptors come from the declared specs; sealing reads final guest bytes.
        constexpr std::array typed_imports{
            FixtureImport{"hyprimate_window_worker_v1", "job", 1},
            FixtureImport{"hyprimate_window_worker_v1", "result", 1},
            FixtureImport{"hyprimate_window_v1", "pose_result", 1},
            FixtureImport{"hyprimate_window_v1", "stage_output", 3},
            FixtureImport{"hyprimate_v1", "output_info", 2},
        };
        for (int mode = 0; mode <= 22; ++mode) {
            Bytes body;
            call(body, 0, {8});
            const auto check_word = [&](int address, int expected) {
                literal(body, address);
                body.insert(body.end(), {0x28, 2, 0}); // i32.load
                literal(body, expected);
                body.insert(body.end(), {0x47, 0x04, 0x40, 0x00, 0x0b}); // ne; if unreachable
            };
            for (int slot = 0; slot < 3; ++slot) {
                call(body, 4, {slot, 900});
                check_word(900, slot == 1 ? HYPRIMATE_BUFFER : HYPRIMATE_INDEX_STREAM);
                check_word(904, slot == 0 ? 6 : 4);
                check_word(908, slot == 0 ? 3 : slot == 2 ? 65537 : 0);
                check_word(912, slot == 0 ? 3 : slot == 2 ? 1 : 0);
                check_word(916, 0);
                check_word(920, slot == 0 ? 2 : slot == 2 ? 4 : 0);
            }
            store(body, 620, 0x3ff00000); store(body, 628, 0x3ff00000);
            call(body, 2, {600});
            store(body, 800, 0x00010000); store(body, 804, 2);
            store(body, 808, 0x3f800000); store(body, 812, 65536);
            call(body, 3, {1, 808, mode == 20 ? 2 : 4}); // calls need not follow declaration order
            if (mode != 12) call(body, 3, {2, 812, mode == 21 ? 2 : 4});
            if (mode == 1) call(body, 3, {0, 0, 0});
            else if (mode == 2) call(body, 3, {0, 800, 5});
            else if (mode == 3) call(body, 3, {0, 802, 6});
            else if (mode == 4) call(body, 3, {0, 800, 8});
            else if (mode == 5) call(body, 3, {0, 800, 0});
            else if (mode == 6) call(body, 3, {-1, 800, 6});
            else if (mode == 22) call(body, 3, {3, 800, 6});
            else if (mode == 7) call(body, 3, {0, -4, 6});
            else if (mode == 8) call(body, 3, {0, 800, -2});
            else if (mode == 9) call(body, 3, {0, 65532, 6});
            else call(body, 3, {0, 800, 6});
            if (mode == 10) call(body, 3, {0, 800, 6});
            if (mode == 11) store(body, 804, 3); // exactly vertex count
            if (mode == 13) store(body, 804, 65535);
            if (mode == 14) store(body, 812, 65537);
            if (mode == 15) store(body, 812, -1);
            if (mode == 16) store(body, 808, 0x7f800000);
            if (mode == 17) store(body, 804, 1); // valid mutation after staging
            store(body, 704, mode == 18 ? HYPRIMATE_WINDOW_WORKER_COMPLETE : HYPRIMATE_WINDOW_WORKER_POSE);
            call(body, 1, {704});
            success(body);
            const std::array functions{body};
            const auto bytes = fixture(typed_imports, functions);
            Module module;
            if (!module.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowWorkerV1)) {
                expect(false, "typed worker fixture prepares"); continue;
            }
            auto reservation = StoreReservation::try_acquire();
            Instance instance;
            if (!instance.initialize_worker(module, std::move(reservation))) {
                expect(false, "typed worker fixture initializes"); continue;
            }
            std::array specs{
                WorkerOutputSpec{WorkerOutputFormat::U16, 6, 3},
                WorkerOutputSpec{WorkerOutputFormat::F32, 4, 0},
                WorkerOutputSpec{WorkerOutputFormat::U32, 4, 65537},
            };
            if (mode == 19) specs[0].vertices = 0;
            WorkerPacket packet{};
            std::array<std::byte, 14> storage{};
            ExecutionStatistics stats{};
            const auto result = instance.run_worker(job, {}, specs, packet, storage, &stats);
            const bool accepted = mode == 0 || mode == 1 || mode == 17;
            expect(result.has_value() == accepted, "typed worker validates final outputs");
            if (result) {
                if (mode == 0)
                    expect(stats.host_calls == 9 && stats.transfer_bytes ==
                           sizeof(HyprimateWindowWorkerJobV1) + sizeof(HyprimateWindowPoseResultV1) +
                           sizeof(HyprimateWindowWorkerResultV1) + 3 * OutputInfoBytes + 14,
                           "typed staging retains host-call and transfer accounting");
                const auto first_end = mode == 1 ? 0u : 6u;
                expect(packet.outputs[0].end == first_end && packet.outputs[1].end == first_end + 4 &&
                       packet.outputs[2].end == first_end + 8, "typed outputs pack without padding");
                expect(packet.outputs[0].max_index == (mode == 1 ? 0u : mode == 17 ? 1u : 2u) &&
                       packet.outputs[2].max_index == 65536, "typed maxima reflect final bytes");
                float copied{};
                std::memcpy(&copied, storage.data() + first_end, sizeof copied);
                expect(copied == 1.0f, "packed F32 output is copied");
            } else {
                expect(packet.output_count == 0, "rejected typed pose remains unsealed");
            }
        }
        {
            constexpr auto cap = static_cast<std::uint32_t>(WorkerMaxPayloadBytes);
            const std::array exact{WorkerOutputSpec{WorkerOutputFormat::F32, cap, 0}};
            const std::array over{WorkerOutputSpec{WorkerOutputFormat::F32, cap, 0},
                                  WorkerOutputSpec{WorkerOutputFormat::U16, 2, 1}};
            expect(valid_worker_output_specs(exact), "exact typed packet budget accepted");
            expect(!valid_worker_output_specs(over), "aggregate typed packet budget rejected");
            for (const auto spec : {
                     WorkerOutputSpec{WorkerOutputFormat::F32, 0, 0},
                     WorkerOutputSpec{WorkerOutputFormat::F32, 4, 1},
                     WorkerOutputSpec{WorkerOutputFormat::F32, 2, 0},
                     WorkerOutputSpec{WorkerOutputFormat::U16, 3, 3},
                     WorkerOutputSpec{WorkerOutputFormat::U16, 2, 65537},
                     WorkerOutputSpec{WorkerOutputFormat::U32, 4, 0},
                     WorkerOutputSpec{WorkerOutputFormat::U32, 2, 1},
                     WorkerOutputSpec{static_cast<WorkerOutputFormat>(-1), 4, 1}}) {
                expect(!valid_worker_output_specs(std::span(&spec, 1)), "malformed typed spec rejected");
            }
            std::array<WorkerOutputSpec, WorkerMaxOutputs + 1> too_many{};
            expect(!valid_worker_output_specs(too_many), "too many typed specs rejected");
        }

        const auto legacy_bytes = fixture({}, noop);
        Module legacy;
        expect(legacy.prepare(std::as_bytes(std::span(legacy_bytes)), exports).has_value(), "legacy budget fixture prepares");
        std::array<StoreReservation, 16> reservations;
        for (auto& reservation : reservations) {
            reservation = StoreReservation::try_acquire();
            expect(static_cast<bool>(reservation), "worker store slot reserved");
        }
        expect(!StoreReservation::try_acquire(), "worker and legacy store budget is bounded");
        Instance legacy_instance;
        expect(!legacy_instance.initialize(legacy), "worker reservations block legacy instance admission");
        reservations[15] = StoreReservation{};
        expect(legacy_instance.initialize(legacy).has_value(), "legacy instance uses a released worker slot");
        Instance uninitialized;
        Module unprepared;
        expect(!uninitialized.initialize_worker(unprepared, std::move(reservations[0])) &&
               static_cast<bool>(reservations[0]), "failed worker initialization preserves reservation");
    }
    void worker_v3_obstacle_snapshot() {
        constexpr std::array<std::string_view, 1> exports{"f0"};
        const std::array imports{
            FixtureImport{"hyprimate_window_worker_v1", "job", 1},
            FixtureImport{"hyprimate_window_worker_v3", "publication", 1},
            FixtureImport{"hyprimate_window_worker_v3", "obstacles", 1},
            FixtureImport{"hyprimate_window_v1", "pose_result", 1},
            FixtureImport{"hyprimate_window_worker_v1", "result", 1}};
        const auto make_module = [&](std::int32_t address, unsigned count) {
            Bytes body;
            call(body, 0, {8});
            call(body, 1, {600});
            call(body, 2, {address});
            const auto check_word = [&](std::int32_t at, std::int32_t expected) {
                literal(body, at);
                body.insert(body.end(), {0x28, 2, 0});
                literal(body, expected);
                body.insert(body.end(), {0x47, 0x04, 0x40, 0x00, 0x0b});
            };
            if (address == 1024) {
                check_word(address, static_cast<std::int32_t>(count));
                for (unsigned i = 0; i < count; ++i)
                    check_word(address + 8 + static_cast<std::int32_t>(i * 32) + 20, 0x3ff00000);
            }
            literal(body, 620); literal(body, 0x3ff00000); body.insert(body.end(), {0x36, 2, 0});
            literal(body, 628); literal(body, 0x3ff00000); body.insert(body.end(), {0x36, 2, 0});
            call(body, 3, {600});
            literal(body, 704); literal(body, HYPRIMATE_WINDOW_WORKER_POSE);
            body.insert(body.end(), {0x36, 2, 0});
            call(body, 4, {704});
            success(body);
            const std::array functions{body};
            return fixture(imports, functions);
        };
        const auto run = [&](std::int32_t address, HyprimateWindowWorkerObstaclesV3 obstacles) {
            const auto bytes = make_module(address, obstacles.count);
            Module module;
            if (!module.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowWorkerV3Obstacles))
                return false;
            auto reservation = StoreReservation::try_acquire();
            Instance instance;
            if (!instance.initialize_worker(module, std::move(reservation))) return false;
            HyprimateWindowWorkerJobV1 job{};
            job.op = HYPRIMATE_WINDOW_WORKER_BEGIN; job.serial = 1;
            auto &observation = job.observation;
            observation.tick = 1; observation.event = HYPRIMATE_OPEN;
            observation.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
            observation.phase = HYPRIMATE_WINDOW_PROJECT; observation.scale = 1;
            observation.flags = HYPRIMATE_WINDOW_OPEN_ENABLED;
            for (auto *box : {observation.body, observation.capture, observation.goal_body,
                              observation.rest_capture, observation.screen, observation.work_area}) {
                box[2] = 32; box[3] = 32;
            }
            WorkerExchange exchange{};
            exchange.obstacles = &obstacles;
            WorkerPacket packet{};
            std::array<std::byte, 1> storage{};
            return instance.run_worker(job, {}, {}, packet, storage, nullptr, FuelPerTick, &exchange).has_value();
        };
        for (unsigned count : {0U, 1U, 32U}) {
            HyprimateWindowWorkerObstaclesV3 obstacles{};
            obstacles.count = count;
            for (unsigned i = 0; i < count; ++i) {
                obstacles.boxes[i][0] = static_cast<double>(i);
                obstacles.boxes[i][2] = obstacles.boxes[i][3] = 1;
            }
            expect(run(1024, obstacles), "declared v3 worker receives complete obstacle snapshot");
        }
        HyprimateWindowWorkerObstaclesV3 empty{};
        expect(!run(1025, empty), "misaligned obstacle destination traps");
        expect(!run(65000, empty), "out-of-bounds obstacle destination traps");
        auto invalid = empty;
        invalid.count = 33;
        expect(!run(1024, invalid), "worker rejects obstacle count overflow");
        invalid = empty;
        invalid.count = 1;
        invalid.boxes[0][2] = std::numeric_limits<double>::infinity();
        invalid.boxes[0][3] = 1;
        expect(!run(1024, invalid), "worker rejects nonfinite obstacle geometry");
    }

    void worker_v3_handoff_is_exact_and_bounded() {
        constexpr std::size_t PayloadBytes = hyprimate::paper_interaction_handoff::V3Bytes;
        constexpr std::int32_t HandoffAddress = 1024;
        constexpr std::array<std::string_view, 1> exports{"f0"};
        const std::array<WorkerOutputSpec, 1> specs{WorkerOutputSpec{WorkerOutputFormat::F32, 4, 0}};
        const std::array<std::byte, 4> output{
            std::byte{0x00}, std::byte{0x00}, std::byte{0x80}, std::byte{0x3f}};
        std::vector<std::byte> payload(PayloadBytes);
        for (std::size_t i = 0; i < payload.size(); ++i)
            payload[i] = static_cast<std::byte>((i * 37 + 11) & 0xff);
        payload[0] = std::byte{'P'};
        payload[1] = std::byte{'I'};
        payload[2] = std::byte{'H'};
        payload[3] = std::byte{'1'};

        const auto make_job = [](std::uint32_t event) {
            HyprimateWindowWorkerJobV1 value{};
            value.op = HYPRIMATE_WINDOW_WORKER_BEGIN;
            value.serial = 1;
            auto &observation = value.observation;
            observation.tick = 1;
            observation.event = event;
            observation.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
            observation.phase = HYPRIMATE_WINDOW_PROJECT;
            observation.scale = 1;
            for (auto *box : {observation.body, observation.capture, observation.goal_body,
                              observation.rest_capture, observation.screen, observation.work_area}) {
                box[2] = 32;
                box[3] = 32;
            }
            return value;
        };
        const auto imports = [](bool reading) {
            if (reading) {
                return std::array{
                    FixtureImport{"hyprimate_window_worker_v1", "job", 1},
                    FixtureImport{"hyprimate_window_worker_v3", "publication", 1},
                    FixtureImport{"hyprimate_window_worker_v3", "read_handoff", 2},
                    FixtureImport{"hyprimate_window_v1", "pose_result", 1},
                    FixtureImport{"hyprimate_window_v1", "stage_output", 3},
                    FixtureImport{"hyprimate_window_worker_v1", "result", 1}};
            }
            return std::array{
                FixtureImport{"hyprimate_window_worker_v1", "job", 1},
                FixtureImport{"hyprimate_window_worker_v3", "publication", 1},
                FixtureImport{"hyprimate_window_worker_v3", "stage_handoff", 2},
                FixtureImport{"hyprimate_window_v1", "pose_result", 1},
                FixtureImport{"hyprimate_window_v1", "stage_output", 3},
                FixtureImport{"hyprimate_window_worker_v1", "result", 1}};
        };
        const auto check_publication_word = [](Bytes &body, std::int32_t address, std::int32_t expected) {
            literal(body, address);
            body.insert(body.end(), {0x28, 2, 0}); // i32.load
            literal(body, expected);
            body.insert(body.end(), {0x47, 0x04, 0x40, 0x00, 0x0b}); // unequal publication traps
        };
        const auto finish_pose = [](Bytes &body) {
            literal(body, 620); literal(body, 0x3ff00000); body.insert(body.end(), {0x36, 2, 0});
            literal(body, 628); literal(body, 0x3ff00000); body.insert(body.end(), {0x36, 2, 0});
            call(body, 3, {600});
            literal(body, 20000); literal(body, 0x3f800000);
            body.insert(body.end(), {0x36, 2, 0});
            call(body, 4, {0, 20000, 4});
            literal(body, 704); literal(body, HYPRIMATE_WINDOW_WORKER_POSE);
            body.insert(body.end(), {0x36, 2, 0});
            call(body, 5, {704});
            success(body);
        };
        const auto make_stage_module = [&](std::uint32_t address, std::uint32_t length, bool fill) {
            Bytes body;
            call(body, 0, {8});
            call(body, 1, {600});
            check_publication_word(body, 600, 1);
            check_publication_word(body, 604, 0);
            check_publication_word(body, 608, 41);
            if (fill) {
                for (std::size_t i = 0; i < payload.size(); i += 4) {
                    std::uint32_t word = 0;
                    for (unsigned byte = 0; byte < 4; ++byte)
                        word |= static_cast<std::uint32_t>(std::to_integer<unsigned>(payload[i + byte])) <<
                            (byte * 8);
                    literal(body, HandoffAddress + static_cast<std::int32_t>(i));
                    literal(body, static_cast<std::int32_t>(word));
                    body.insert(body.end(), {0x36, 2, 0});
                }
            }
            call(body, 2, {static_cast<std::int32_t>(address), static_cast<std::int32_t>(length)});
            finish_pose(body);
            const std::array functions{body};
            return fixture(imports(false), functions);
        };
        const auto run_stage = [&](std::uint32_t address, std::uint32_t length, bool fill) {
            const auto module_bytes = make_stage_module(address, length, fill);
            Module module;
            const bool prepared = module.prepare(std::as_bytes(std::span(module_bytes)), exports,
                ImportProfile::WindowWorkerV3).has_value();
            expect(prepared, "v3 stage handoff fixture prepares");
            if (!prepared)
                return std::tuple{false, WorkerPacket{}, std::array<std::byte, PayloadBytes + 4>{}};
            auto reservation = StoreReservation::try_acquire();
            Instance instance;
            if (!instance.initialize_worker(module, std::move(reservation))) {
                expect(false, "v3 stage handoff fixture initializes");
                return std::tuple{false, WorkerPacket{}, std::array<std::byte, PayloadBytes + 4>{}};
            }
            WorkerPacket packet{};
            std::array<std::byte, PayloadBytes + 4> storage{};
            WorkerExchange exchange{{}, PayloadBytes, 41, true, false};
            const auto result = instance.run_worker(make_job(HYPRIMATE_MOVE), {}, specs, packet,
                storage, nullptr, FuelPerTick, &exchange);
            return std::tuple{bool(result), packet, storage};
        };

        const auto staged = run_stage(HandoffAddress, PayloadBytes, true);
        expect(std::get<0>(staged), "exact PIH1-sized handoff stages");
        if (std::get<0>(staged)) {
            const auto &packet = std::get<1>(staged);
            const auto &storage = std::get<2>(staged);
            expect(packet.output_count == 1 && packet.handoff_end == PayloadBytes + output.size(),
                   "sealed packet contains the exact handoff extent");
            expect(std::equal(output.begin(), output.end(), storage.begin()) &&
                   std::equal(payload.begin(), payload.end(), storage.begin() + output.size()),
                   "worker seals every staged handoff byte after its regular output");
        }
        for (const auto [address, length, fill] : {
                 std::tuple{static_cast<std::uint32_t>(HandoffAddress),
                            static_cast<std::uint32_t>(PayloadBytes - 1), false},
                 std::tuple{static_cast<std::uint32_t>(HandoffAddress),
                            static_cast<std::uint32_t>(PayloadBytes + 1), false},
                 std::tuple{60000U, static_cast<std::uint32_t>(PayloadBytes), false}}) {
            const auto rejected = run_stage(address, length, fill);
            expect(!std::get<0>(rejected) && std::get<1>(rejected).handoff_end == 0,
                   "truncated, extra, or out-of-memory handoff is denied without a packet");
        }

        const auto make_read_module = [&](std::uint32_t address, bool verify_payload) {
            Bytes body;
            call(body, 0, {8});
            call(body, 1, {600});
            check_publication_word(body, 600, 1);
            check_publication_word(body, 604, 0);
            check_publication_word(body, 608, 41);
            call(body, 2, {static_cast<std::int32_t>(address), static_cast<std::int32_t>(PayloadBytes)});
            if (verify_payload) {
                for (std::size_t i = 0; i < payload.size(); i += 4) {
                    std::uint32_t word = 0;
                    for (unsigned byte = 0; byte < 4; ++byte)
                        word |= static_cast<std::uint32_t>(
                            std::to_integer<unsigned>(payload[i + byte])) << (byte * 8);
                    literal(body, HandoffAddress + static_cast<std::int32_t>(i));
                    body.insert(body.end(), {0x28, 2, 0}); // i32.load
                    literal(body, static_cast<std::int32_t>(word));
                    body.insert(body.end(), {0x47, 0x04, 0x40, 0x00, 0x0b}); // changed bytes trap
                }
                finish_pose(body);
            } else {
                success(body);
            }
            const std::array functions{body};
            return fixture(imports(true), functions);
        };
        const auto read_bytes = make_read_module(HandoffAddress, true);
        const auto oob_read_bytes = make_read_module(60000, false);
        Module read_module, oob_read_module;
        expect(read_module.prepare(std::as_bytes(std::span(read_bytes)), exports,
                   ImportProfile::WindowWorkerV3).has_value(),
               "v3 read handoff fixture prepares");
        expect(oob_read_module.prepare(std::as_bytes(std::span(oob_read_bytes)), exports,
                   ImportProfile::WindowWorkerV3).has_value(),
               "v3 out-of-bounds read fixture prepares");
        const auto run_read = [&](const Module &worker_module, std::span<const std::byte> handoff,
                                  std::uint32_t handoff_bytes, std::uint64_t producer_serial = 41) {
            auto reservation = StoreReservation::try_acquire();
            Instance instance;
            if (!instance.initialize_worker(worker_module, std::move(reservation))) {
                expect(false, "v3 read handoff fixture initializes");
                return false;
            }
            WorkerPacket packet{};
            std::array<std::byte, PayloadBytes + 4> storage{};
            WorkerExchange exchange{handoff, handoff_bytes, producer_serial, true, false};
            auto job = make_job(HYPRIMATE_CLOSE);
            job.observation.previous_event = HYPRIMATE_OPEN;
            job.observation.flags |= HYPRIMATE_WINDOW_DYING;
            const auto result = instance.run_worker(job, {}, specs, packet, storage, nullptr,
                FuelPerTick, &exchange);
            return result.has_value() && packet.handoff_end == output.size() &&
                std::equal(output.begin(), output.end(), storage.begin());
        };
        expect(run_read(read_module, payload, PayloadBytes),
               "fresh Close worker reads the complete opaque PIH1-sized transfer");
        expect(!run_read(read_module, payload, PayloadBytes, 42),
               "producer serial mismatch is denied before accepting the transfer");
        auto mutated = payload;
        mutated.back() ^= std::byte{1};
        expect(!run_read(read_module, mutated, PayloadBytes),
               "mutated transfer is rejected by the fresh Close consumer");
        expect(!run_read(read_module, std::span<const std::byte>(payload).first(PayloadBytes - 1),
                         PayloadBytes),
               "truncated incoming handoff is denied");
        expect(!run_read(read_module, payload, PayloadBytes + 1),
               "oversized incoming handoff is denied");
        expect(!run_read(oob_read_module, payload, PayloadBytes),
               "out-of-memory read_handoff is denied");
    }


    void per_instance_state_and_callback_bounds(const Module &module) {
        Instance first, second;
        expect(first.initialize(module).has_value(), "first instance initializes");
        expect(second.initialize(module).has_value(), "second instance initializes");
        HostState first_host, second_host;
        begin_tick(first, "first counter");
        begin_tick(second, "second counter");
        WindowTestHost window;
        expect(!first.run_window(0, window_host, &window), "window invocation rejects legacy module");
        ReadState read;
        expect(!first.with_read_range(0, 0, read_window, &read), "legacy module cannot lease guest memory");
        expect(run(first, 0, first_host, "first counter"), "first counter call succeeds");
        expect(run(second, 0, second_host, "second counter"), "second counter call succeeds");
        expect(first_host.last_word == 1 && second_host.last_word == 1, "instances maintain separate guest counters");

        HostState invalid_host;
        begin_tick(first, "invalid pointers");
        expect(!run(first, 1, invalid_host, "out-of-range pointer"), "out-of-range guest memory access is rejected");
        expect(!run(first, 2, invalid_host, "misaligned pointer"), "misaligned guest memory access is rejected");
        expect(invalid_host.calls == 0, "invalid pointers never invoke host callback");
    }

    void execution_statistics_are_deterministic(const Module& module) {
        Instance instance;
        expect(instance.initialize(module).has_value(), "profiled instance initializes");
        HostState host;
        ExecutionStatistics profile;
        expect(profile.entry_calls == 0 && profile.host_calls == 0 && profile.transfer_bytes == 0 &&
                   profile.inclusive_ns == 0 && profile.host_ns == 0,
            "execution statistics default to zero");

        begin_tick(instance, "profiled counter");
        const auto counter = instance.run(0, host_callback, &host, &profile);
        expect(counter.has_value(), "profiled counter succeeds");
        expect(profile.entry_calls == 1 && profile.host_calls == 1 && profile.transfer_bytes == ParameterBytes,
            "profiled counter accounts for one parameter callback and its validated payload");
        const auto counter_again = instance.run(0, host_callback, &host, &profile);
        expect(counter_again.has_value(), "second profiled counter succeeds");
        expect(profile.entry_calls == 2 && profile.host_calls == 2 &&
                   profile.transfer_bytes == 2 * ParameterBytes,
            "profile statistics accumulate deterministic event deltas across calls");

        ExecutionStatistics trapped_profile;
        const auto trap = instance.run(3, host_callback, &host, &trapped_profile);
        expect(!trap, "profiled trap preserves trap behavior");
        expect(trapped_profile.entry_calls == 1 && trapped_profile.host_calls == 0 &&
                   trapped_profile.transfer_bytes == 0,
            "profiled trap records entry call without nonexistent host work");

        const auto counters_before_unprofiled = profile;
        const auto healthy = instance.run(7, host_callback, &host);
        expect(healthy.has_value(), "unprofiled call succeeds after profiled trap");
        expect(profile.entry_calls == counters_before_unprofiled.entry_calls &&
                   profile.host_calls == counters_before_unprofiled.host_calls &&
                   profile.transfer_bytes == counters_before_unprofiled.transfer_bytes &&
                   profile.inclusive_ns == counters_before_unprofiled.inclusive_ns &&
                   profile.host_ns == counters_before_unprofiled.host_ns,
            "unprofiled call does not update prior statistics");
    }


    void compact_index_uploads_validate_memory(const Module &module) {
        Instance instance;
        if (!instance.initialize(module)) {
            expect(false, "index guest initializes");
            return;
        }
        HostState host;
        begin_tick(instance, "compact indices");
        expect(run(instance, 9, host, "index span"), "six-byte index and empty spans accepted");
        expect(host.indices == std::array<std::uint16_t, 3>{9, 127, 65535} &&
                   host.index_slot == 2 && host.empty_publications == 1,
            "host receives the requested unsigned index bytes and empty publication");
        const auto calls = host.calls;
        begin_tick(instance, "malformed indices");
        expect(!run(instance, 10, host, "misaligned index range"), "unaligned index pointer is rejected");
        expect(!run(instance, 11, host, "odd index range"), "odd index byte count is rejected");
        expect(host.calls == calls, "invalid index memory cannot reach the host");
    }

    void parameter_batches_preserve_callback_contract(const Module &module) {
        struct Capture {
            std::array<HyprimateParameterV1, 3> values{};
            std::array<std::uint32_t, 3> slots{};
            std::size_t count = 0;
            bool reject_second = false;
        } capture;
        const auto callback = [](void *opaque, Operation op, std::uint32_t slot,
                                 std::span<std::byte> data) -> std::int32_t {
            auto &c = *static_cast<Capture *>(opaque);
            if (op != Operation::SetParameter || data.size() != sizeof(HyprimateParameterV1) ||
                c.count >= c.values.size()) return -1;
            c.slots[c.count] = slot;
            std::memcpy(&c.values[c.count], data.data(), data.size());
            ++c.count;
            return c.reject_second && c.count == 2 ? -1 : 0;
        };
        Instance instance;
        expect(instance.initialize(module).has_value(), "batch instance initializes");
        begin_tick(instance, "parameter batch");
        ExecutionStatistics stats{};
        expect(instance.run(12, callback, &capture, &stats).has_value(), "parameter batch succeeds");
        expect(capture.count == 3 && capture.slots == std::array<std::uint32_t, 3>{3, 4, 5} &&
            capture.values[0].type == HYPRIMATE_VEC4 && capture.values[0].words[3] == 14 &&
            capture.values[1].type == HYPRIMATE_INT && capture.values[1].words[0] == 21 &&
            capture.values[2].type == HYPRIMATE_BOOL && capture.values[2].words[0] == 1 &&
            stats.host_calls == 1 && stats.transfer_bytes == 3 * ParameterBytes,
            "batch delivers ordered typed values in one crossing");
        capture = {};
        capture.reject_second = true;
        begin_tick(instance, "rejected batch");
        expect(!instance.run(12, callback, &capture).has_value() && capture.count == 2,
            "batch stops at the first rejected value");
        capture = {};
        begin_tick(instance, "invalid batches");
        expect(!instance.run(13, callback, &capture).has_value() &&
               !instance.run(14, callback, &capture).has_value() && capture.count == 0,
            "invalid batch memory and slot overflow do not reach the host");
    }

    void limits_traps_and_isolation(const Module &module) {
        Instance limited;
        expect(limited.initialize(module).has_value(), "limited instance initializes");
        HostState host;

        begin_tick(limited, "trap");
        expect(!run(limited, 3, host, "explicit trap"), "explicit guest trap is rejected");

        begin_tick(limited, "fuel");
        expect(!run(limited, 4, host, "fuel exhaustion"), "guest exceeding per-tick fuel is rejected");
        expect(!run(limited, 7, host, "run after fuel exhaustion"), "fuel is cumulative within the tick");

        begin_tick(limited, "memory growth");
        expect(run(limited, 5, host, "memory overgrowth"), "guest detects denied memory growth");

        begin_tick(limited, "host call budget");
        const auto callbacks_before = host.calls;
        expect(!run(limited, 6, host, "host-call budget exhaustion"), "unchecked host calls exceeding budget reject export");
        expect(host.calls - callbacks_before == HostCallsPerTick, "host callback stops at the configured call budget");

        begin_tick(limited, "host transfer budget");
        const auto transfers_before = host.calls;
        expect(!run(limited, 8, host, "host transfer budget exhaustion"),
               "cumulative bytes beyond the transfer budget reject the export");
        expect(host.calls - transfers_before == 1 && host.index_payload_bytes == TransferBytesPerTick,
            "index and ordinary uploads share the transfer budget");

        Instance healthy;
        expect(healthy.initialize(module).has_value(), "healthy instance initializes independently");
        HostState healthy_host;
        begin_tick(healthy, "healthy after trap");
        expect(run(healthy, 7, healthy_host, "healthy export after another instance traps"),
               "healthy instance runs after another instance traps");
        expect(healthy_host.set_parameter_calls == 1 && healthy_host.last_word == 0x51a7u,
               "healthy instance reaches its callback with expected payload");
    }

    Bytes compile_wat(std::string_view wat) {
        wasm_byte_vec_t binary{};
        if (auto* error = wasmtime_wat2wasm(wat.data(), wat.size(), &binary)) {
            wasmtime_error_delete(error);
            expect(false, "hostile WAT fixture compiles");
            return {};
        }
        Bytes bytes(binary.data, binary.data + binary.size);
        wasm_byte_vec_delete(&binary);
        return bytes;
    }

    void sandbox_admission_and_tables() {
        constexpr std::array<std::string_view, 1> exports{"run"};
        const auto prepare = [&](Module& module, std::string_view wat) {
            const auto bytes = compile_wat(wat);
            return module.prepare(std::as_bytes(std::span(bytes)), exports);
        };
        for (const auto wat : {
            R"((module (memory (export "memory") 513) (func (export "run") (result i32) i32.const 0)))",
            R"((module (import "wasi_snapshot_preview1" "fd_write" (func (param i32) (result i32)))
                (memory (export "memory") 1) (func (export "run") (result i32) i32.const 0)))",
            R"((module (import "hyprimate_v1" "frame" (func (param i64) (result i32)))
                (memory (export "memory") 1) (func (export "run") (result i32) i32.const 0)))",
            R"((module (memory (export "memory") 1) (func $start) (start $start)
                (func (export "run") (result i32) i32.const 0)))"}) {
            Module rejected;
            expect(!prepare(rejected, wat), "unsupported capability or initial memory rejects preparation");
        }
        for (const auto wat : {
            R"((module (memory (export "memory") 1) (table 4097 funcref)
                (func (export "run") (result i32) i32.const 0)))",
            R"((module (memory (export "memory") 1) (table 1 funcref) (table 1 funcref)
                (func (export "run") (result i32) i32.const 0)))"}) {
            Module rejected;
            if (!prepare(rejected, wat)) { expect(false, "table fixture prepares"); continue; }
            Instance instance;
            expect(!instance.initialize(rejected), "store rejects excess table size or count");
        }
        Module module;
        if (!prepare(module, R"((module (memory (export "memory") 1) (table 4096 funcref)
            (func (export "run") (result i32)
                ref.null func i32.const 1 table.grow 0 i32.const -1 i32.ne)))")) {
            expect(false, "table growth fixture prepares"); return;
        }
        Instance instance;
        HostState host;
        expect(instance.initialize(module).has_value(), "table at exact cap instantiates");
        if (begin_tick(instance, "table growth"))
            expect(run(instance, 0, host, "table growth"), "table growth above cap fails with minus one");
    }

    void stack_and_direct_memory_traps() {
        // Addition after the recursive call prevents tail-call elimination.
        const std::array bodies{Bytes{0x10, 0, 0x41, 1, 0x6a},
                                Bytes{0x41, 0, 0x28, 2, 0xff, 0xff, 0xff, 0xff, 0x0f, 0x1a, 0x41, 0},
                                Bytes{0x41, 0}};
        const auto bytes = fixture({}, bodies);
        constexpr std::array<std::string_view, 3> exports{"f0", "f1", "f2"};
        Module module;
        expect(module.prepare(std::as_bytes(std::span(bytes)), exports).has_value(), "recursive fixture prepares");
        Instance hostile, sibling;
        expect(hostile.initialize(module).has_value() && sibling.initialize(module).has_value(),
               "stack and memory isolation stores initialize");
        HostState host;
        for (std::size_t i = 0; i < 2; ++i) {
            if (!begin_tick(hostile, "stack or direct load")) continue;
            const auto trapped = hostile.run(i, host_callback, &host);
            expect(!trapped, "recursion and direct out-of-bounds load trap");
            if (!trapped) std::cerr << "INFO: hostile trap " << i << ": " << trapped.error() << '\n';
            if (begin_tick(sibling, "sibling after hostile trap"))
                expect(run(sibling, 2, host, "sibling"), "sibling remains callable after each trap");
        }
    }

    void compilation_and_live_caps() {
        constexpr std::array<std::string_view, 1> exports{"f0"};
        const std::array bodies{Bytes{0x41, 0}};
        const auto bytes = fixture({}, bodies);
        const auto reject_code = [&](const Bytes& code, std::string_view reason) {
            Bytes hostile{0, 97, 115, 109, 1, 0, 0, 0};
            section(hostile, 10, code);
            Module module;
            const auto result = module.prepare(std::as_bytes(std::span(hostile)), exports);
            expect(!result && result.error().find(reason) != std::string::npos,
                   "compile preflight rejects expansion before engine compilation");
        };
        Bytes code;
        uleb(code, 4097);
        reject_code(code, "4096 function bodies");
        code.clear(); uleb(code, 1); uleb(code, 128 * 1024 + 1);
        code.resize(code.size() + 128 * 1024 + 1);
        reject_code(code, "128 KiB");
        code.clear(); uleb(code, 17);
        for (unsigned i = 0; i < 17; ++i) {
            Bytes body{1}; uleb(body, 4096); body.insert(body.end(), {0x7f, 0x41, 0, 0x0b});
            uleb(code, static_cast<std::uint32_t>(body.size()));
            code.insert(code.end(), body.begin(), body.end());
        }
        reject_code(code, "65536 expanded locals");
        {
            auto exact = bytes;
            // Custom section header is a 1-byte ID plus a 3-byte length.
            section(exact, 0, Bytes(MaxModuleBytes - exact.size() - 4, 0));
            expect(exact.size() == MaxModuleBytes, "module fixture reaches exact byte limit");
            Module at_limit, over_limit;
            expect(at_limit.prepare(std::as_bytes(std::span(exact)), exports).has_value(),
                   "module at exact size cap prepares");
            exact.push_back(0);
            const auto rejected = over_limit.prepare(std::as_bytes(std::span(exact)), exports);
            expect(!rejected && rejected.error().find("512 KiB") != std::string::npos,
                   "module over size cap rejects before parsing");
        }
        std::array<std::unique_ptr<Module>, 16> modules;
        for (auto& module : modules) {
            module = std::make_unique<Module>();
            expect(module->prepare(std::as_bytes(std::span(bytes)), exports).has_value(), "admit module up to global cap");
        }
        Module extra;
        expect(!extra.prepare(std::as_bytes(std::span(bytes)), exports), "seventeenth module rejects");
        modules.back().reset();
        expect(extra.prepare(std::as_bytes(std::span(bytes)), exports).has_value(), "module destruction returns reservation");
        std::array<std::unique_ptr<Instance>, 16> instances;
        for (auto& instance : instances) {
            instance = std::make_unique<Instance>();
            expect(instance->initialize(*modules.front()).has_value(), "admit store up to global cap");
        }
        Instance overflow;
        expect(!overflow.initialize(*modules.front()), "seventeenth store rejects");
        instances.back().reset();
        expect(overflow.initialize(*modules.front()).has_value(), "store destruction returns reservation");
    }

}

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "usage: wasm-runtime-tests guest.wasm\n";
        return 2;
    }

    const auto bytes = load_guest(argv[1]);
    if (bytes.empty()) {
        std::cerr << "FAIL: could not read guest WASM module: " << argv[1] << '\n';
        return 2;
    }

    preparation_rejects_bad_modules(bytes);
    expanded_locals_are_bounded();
    declared_memory_maximum_metadata();
    continuation_import_contract();
    lifecycle_math_is_bounded_per_tick();
    empty_math_batches_are_bounded();
    math_batch_contract();
    lifecycle_fuel_quantum();
    window_profile_and_leases();
    edge_sides_import_returns_mask();
    receipt_import_is_bounded();
    worker_profile_and_publication();
    worker_v3_obstacle_snapshot();
    worker_v3_handoff_is_exact_and_bounded();
    sandbox_admission_and_tables();
    stack_and_direct_memory_traps();
    compilation_and_live_caps();
    Module module;
    const auto prepared = module.prepare(bytes, GuestExports);
    expect(prepared.has_value(), "valid guest module prepares");
    if (prepared) {
        per_instance_state_and_callback_bounds(module);
        limits_traps_and_isolation(module);
        execution_statistics_are_deterministic(module);
        compact_index_uploads_validate_memory(module);
        parameter_batches_preserve_callback_contract(module);
    }
    return failures == 0 ? 0 : 1;
}
