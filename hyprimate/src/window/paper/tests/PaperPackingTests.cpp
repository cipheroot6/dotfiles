#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <stop_token>

#include "Check.hpp"
#include "window/paper/PaperCrumple.hpp"

namespace {
    using namespace hyprimate;
    constexpr Vec2 SIZE{1000, 700};
    constexpr Vec2 CURSOR{0.17, 0.81};
    constexpr std::uint64_t SEED = 42;

    PaperSurface frame(const PaperCrumple &model) {
        PaperSurface result;
        model.frame(result);
        return result;
    }

    void same_surface(const PaperSurface &a, const PaperSurface &b) {
        CHECK(a.size.x == b.size.x && a.size.y == b.size.y);
        CHECK(a.thickness == b.thickness);
        CHECK(a.opacity == b.opacity);
        CHECK(a.shading == b.shading);
        CHECK(a.shadow_strength == b.shadow_strength);
        CHECK(a.interaction_mesh == b.interaction_mesh);
        CHECK(a.points.size() == b.points.size());
        CHECK(a.faces.size() == b.faces.size());
        for (std::size_t i = 0; i < std::min(a.points.size(), b.points.size()); ++i) {
            const auto &x = a.points[i], &y = b.points[i];
            CHECK(x.position.x == y.position.x && x.position.y == y.position.y &&
                  x.position.z == y.position.z);
            CHECK(x.uv.x == y.uv.x && x.uv.y == y.uv.y);
            CHECK(x.contact == y.contact);
        }
        for (std::size_t i = 0; i < std::min(a.faces.size(), b.faces.size()); ++i) {
            CHECK(a.faces[i].vertex == b.faces[i].vertex);
            CHECK(a.faces[i].crease == b.faces[i].crease);
        }
    }

    void hidden(const PaperCrumple &model, PaperSurface &reused) {
        CHECK(model.pending_open_steps().has_value());
        CHECK(!model.active() && !model.closed());
        model.frame(reused);
        CHECK(reused.points.empty() && reused.faces.empty());
        CHECK(reused.opacity == 0 && reused.shadow_strength == 0);
    }

    void same_model(const PaperCrumple &a, const PaperCrumple &b) {
        CHECK(a.active() == b.active());
        CHECK(a.closed() == b.closed());
        same_surface(frame(a), frame(b));
    }

    void run_chunks(PaperCrumple &model, const std::array<unsigned, 5> &chunks,
        PaperSurface &reused) {
        unsigned index = 0;
        while (model.pending_open_steps().value_or(0) != 0) {
            const unsigned before = *model.pending_open_steps();
            const unsigned chunk = chunks[index++ % chunks.size()];
            model.resume_open(chunk);
            CHECK(model.pending_open_steps().has_value());
            if (!model.pending_open_steps()) return;
            CHECK(*model.pending_open_steps() == before - std::min(before, chunk));
            hidden(model, reused);
        }
    }

    void test_chunked_open() {
        PaperParams params;
        params.duration = 0.1;
        params.simulation_quality = PaperQuality::Low;
        params.crumple_origin = PaperOrigin::Cursor;
        params.force_direction = PaperForce::Rotational;
        PaperCrumple native;
        native.begin(Transition::Open, params, SEED, SIZE, CURSOR);
        CHECK(native.active());
        const PaperSurface packed = frame(native);
        CHECK(!packed.points.empty() && !packed.faces.empty() && packed.opacity == 0);

        for (const auto chunks : {std::array<unsigned, 5>{1, 1, 1, 1, 1},
                 std::array<unsigned, 5>{7, 2, 19, 3, 11},
                 std::array<unsigned, 5>{55, 1, 56, 2, 4},
                 std::array<unsigned, 5>{100, 1, 1, 1, 1}}) {
            PaperCrumple chunked;
            PaperSurface reused = packed;
            CHECK(chunked.setup_open(params, SEED, SIZE, CURSOR));
            CHECK(chunked.pending_open_steps() == 56);
            hidden(chunked, reused);
            CHECK(!chunked.advance(0.01));
            CHECK(!chunked.finalize_open());
            chunked.resume_open(0);
            CHECK(chunked.pending_open_steps() == 56);
            run_chunks(chunked, chunks, reused);
            CHECK(chunked.pending_open_steps() == 0);
            hidden(chunked, reused); // Even the fully packed state is not yet published.
            CHECK(chunked.finalize_open());
            CHECK(!chunked.pending_open_steps());
            CHECK(!chunked.finalize_open());
            same_surface(packed, frame(chunked));

            PaperCrumple reference;
            reference.begin(Transition::Open, params, SEED, SIZE, CURSOR);
            for (unsigned i = 0; i < 24; ++i) {
                const double dt = i % 2 ? 0.005 : 0.002;
                CHECK(reference.advance(dt) == chunked.advance(dt));
                same_model(reference, chunked);
            }
            // Compare a reversal too: it consumes released state and crease history.
            reference.begin(Transition::Close, params, 91, SIZE);
            chunked.begin(Transition::Close, params, 91, SIZE);
            same_model(reference, chunked);
            for (unsigned i = 0; i < 8; ++i) {
                CHECK(reference.advance(0.005) == chunked.advance(0.005));
                same_model(reference, chunked);
            }
            CHECK(!chunked.setup_open(params, SEED, SIZE, CURSOR));
            same_model(reference, chunked);
            reference.begin(Transition::Open, params, 73, SIZE);
            chunked.begin(Transition::Open, params, 73, SIZE);
            same_model(reference, chunked);
            for (unsigned i = 0; i < 80 && reference.active(); ++i) {
                CHECK(reference.advance(0.01) == chunked.advance(0.01));
                same_model(reference, chunked);
            }
        }
    }

    void test_cancel_restart_reuse() {
        PaperParams params;
        params.duration = 0.1;
        params.simulation_quality = PaperQuality::Low;
        params.crumple_origin = PaperOrigin::Cursor;
        PaperCrumple reference, model;
        reference.begin(Transition::Open, params, SEED, SIZE, CURSOR);
        PaperSurface reused = frame(reference);

        CHECK(model.setup_open(params, SEED, SIZE, CURSOR));
        model.resume_open(13);
        hidden(model, reused);
        std::stop_source cancelled;
        cancelled.request_stop();
        const PaperCancellation stop{&cancelled, [](const void *context) {
            return static_cast<const std::stop_source *>(context)->stop_requested();
        }};
        model.resume_open(1, stop);
        CHECK(!model.pending_open_steps() && !model.active() && !model.closed());
        const auto cancelled_frame = frame(model);
        CHECK(cancelled_frame.opacity == 1);
        for (const auto &p : cancelled_frame.points) CHECK(p.position.z == 0);

        CHECK(model.setup_open(params, SEED, SIZE, CURSOR));
        model.resume_open(27);
        CHECK(model.setup_open(params, SEED, SIZE, CURSOR)); // Restart pending work.
        CHECK(model.pending_open_steps() == 56);
        run_chunks(model, {3, 9, 1, 16, 8}, reused);
        CHECK(!model.finalize_open(stop));
        CHECK(!model.pending_open_steps() && !model.active());

        CHECK(!model.setup_open(params, SEED, SIZE, CURSOR, stop));
        struct CancelDuringPacking { mutable unsigned checks = 0; } during;
        const PaperCancellation intermittent{&during, [](const void *context) {
            return ++static_cast<const CancelDuringPacking *>(context)->checks >= 4;
        }};
        CHECK(model.setup_open(params, SEED, SIZE, CURSOR));
        model.resume_open(56, intermittent);
        CHECK(during.checks >= 4);
        CHECK(!model.pending_open_steps() && !model.active() && !model.closed());
        CHECK(frame(model).opacity == 1);

        PaperParams invalid = params;
        invalid.duration = std::numeric_limits<double>::infinity();
        CHECK(!model.setup_open(invalid, SEED, SIZE, CURSOR));
        CHECK(!model.pending_open_steps());
        CHECK(model.setup_open(params, SEED, SIZE, CURSOR));
        run_chunks(model, {8, 8, 8, 8, 8}, reused);
        CHECK(model.finalize_open());
        same_model(reference, model);

        model.reset();
        CHECK(model.setup_open(params, SEED, SIZE, CURSOR));
        model.resume_open(5);
        // The original synchronous entry must discard incomplete preparation too.
        model.begin(Transition::Open, params, SEED, SIZE, CURSOR);
        same_model(reference, model);
    }
} // namespace

int main() {
    test_chunked_open();
    test_cancel_restart_reuse();
    return g_failures == 0 ? 0 : 1;
}
