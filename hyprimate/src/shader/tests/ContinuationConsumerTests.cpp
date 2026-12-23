#include "shader/ContinuationConsumer.hpp"
#include "GlHarness.hpp"
#include "Check.hpp"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>

using namespace hyprimate;
using namespace hyprimate::shader;
using namespace hyprimate::animation;

namespace {
Pass cpu(const char *name, Phase phase) {
    Pass p; p.name = name; p.cpu = name; p.phase = phase; p.clear = false; return p;
}
Pass raster(const char *name) {
    Pass p; p.name = name; p.phase = Phase::Render; p.vertex = std::string(default_vertex());
    p.fragment = "layout(location=0) out vec4 color; void main(){color=vec4(1,0,0,1);}";
    p.outputs.push_back({ResourceKind::Output, 0, Side::Single}); return p;
}
Package package(std::string wasm) {
    Package p; p.version = 2; p.wasm = std::move(wasm); p.events = {Event::Open}; p.window_lifecycle.emplace();
    p.passes = {cpu("begin", Phase::Initialize), cpu("observe", Phase::Update), cpu("project", Phase::Update),
        raster("window_draw"), cpu("consumer_init", Phase::Initialize), cpu("consumer_update", Phase::Update),
        raster("screen_draw")};
    ContinuationDeclaration d; d.id = "marks"; d.begin = 4; d.end = 7; d.max_draws = 1;
    d.limits = {.stride = 4, .packet_records = 4, .tick_records = 16,
        .packet_bytes = 16, .tick_bytes = 64, .placements = 1ULL << 2};
    d.lanes.push_back({.offset = 0, .kind = RecordLaneKind::F32});
    d.slices.push_back({ContinuationPlacement::PostWindows, 6, 7});
    p.continuations.push_back(std::move(d)); return p;
}
Package wallpaper_package(std::string wasm) {
    auto p = package(std::move(wasm));
    p.environment.original = true;
    p.passes[6].fragment = "layout(location=0) out vec4 color; void main(){color=hypr_wallpaper_original_available?texture(hypr_wallpaper_original,vec2(0.25,0.25)):vec4(0.0,0.4,0.8,1.0);}";
    p.continuations[0].wallpaper = ContinuationWallpaper::Original;
    p.continuations[0].slices[0].placement = ContinuationPlacement::PostWallpaper;
    p.continuations[0].ingress = PublicationKind::ApprovedPrepaintObservation;
    p.continuations[0].observation_scope = ContinuationObservationScope::CurrentOutput;
    p.continuations[0].limits.placements = std::uint64_t{1} << static_cast<unsigned>(ContinuationPlacement::PostWallpaper);
    return p;
}
struct Image {
    GLuint texture = 0, framebuffer = 0;
    Image() {
        glGenTextures(1, &texture); glBindTexture(GL_TEXTURE_2D, texture);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 32, 32);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glGenFramebuffers(1, &framebuffer); glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    }
    ~Image() { glDeleteFramebuffers(1, &framebuffer); glDeleteTextures(1, &texture); }
    std::array<unsigned char, 4> pixel() const {
        std::array<unsigned char, 4> result{}; glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glReadPixels(16, 16, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, result.data()); return result;
    }
};

// A real broker controls intake and revision authority. The test host owns
// real GLES layers and blits them into a separate private output target.
struct Host final : ContinuationHost {
    ContinuationBroker broker;
    ScopedContinuation scope{{11, 0, {1, 1}}, {ScopeKind::Regular, 2}};
    ProducerKey producer{1, 11, 0, 1};
    ContinuationLimits limits{.stride = 4, .packet_records = 4, .tick_records = 16,
        .packet_bytes = 16, .tick_bytes = 64, .placements = 1ULL << 2};
    RecordLane lane{.offset = 0, .kind = RecordLaneKind::F32};
    std::map<std::uint64_t, std::unique_ptr<Image>> images;
    Image output;
    Image wallpaper;
    bool wallpaper_available = false, wallpaper_protected = false, capture_active = false, locked = false;
    bool wallpaper_mode = false;
    std::uint64_t wallpaper_identity = 1, wallpaper_owner = 2, wallpaper_revision = 3, wallpaper_privacy = 4;
    unsigned wallpaper_borrows = 0, wallpaper_validations = 0;
    unsigned wallpaper_identity_checks = 0;
    std::optional<OriginalWallpaperEvidence> last_wallpaper_evidence;
    std::uint64_t next = 1, last_painted = 0;
    unsigned updates = 0, composites = 0, promotions = 0;
    bool deny_after_paint = false, revoke_on_release = false;
    mutable bool revoke_on_token = false;
    mutable unsigned loans = 0;
    ContinuationConsumer *consumer_to_revoke = nullptr;
    bool deny_paint = false, deny_target = false, body_authorized = false;
    SubmissionWitness active{};

    SubmissionWitness witness(std::uint64_t serial) {
        SubmissionWitness w{};
        w.output = scope.key.output; w.serial = w.model_frame = serial; w.exclusion_epoch = 3;
        w.physical_output = 4; w.swapchain = 5; w.buffer = 6 + serial; w.renderbuffer = 7 + serial;
        w.regular_workspace = 2; w.scene_resources = 8; w.context = 9; w.backend = 10; w.egl_owner = 11;
        w.primary_pass = 12; w.main_fb = 13; w.main_color = 14; w.out_fb = 15;
        w.logical_width = w.logical_height = 32; w.scale = 1; w.width = w.height = 32;
        w.time = std::chrono::steady_clock::now() + std::chrono::milliseconds(serial);
        return w;
    }
    bool acquire(const SubmissionWitness &w) { active = w; return broker.acquire_submission(w, {true, false, true}); }
    bool close(const SubmissionWitness &w, std::uint64_t id, bool success = true) {
        return broker.seal_collection(w) && broker.composed({w, id, {}}) && broker.commit_result({w, id, success});
    }
    std::optional<ContinuationReservation> prepare_advance(Handle, const std::shared_ptr<WindowProgram> &,
        PublicationKind, std::uint64_t) noexcept override { return {}; }
    bool reserve_producer(Handle, ProducerKey, std::uint8_t) noexcept override { return false; }
    bool reserve_scope(const ScopedContinuation &s) noexcept override { return broker.reserve_scope(s, limits); }
    std::optional<StagedContinuation> stage_records(Handle, ProducerKey p, std::uint8_t d, OwnerRevision r,
        ProducerSample sample, std::uint16_t count, std::span<const std::byte> bytes, WindowId, float) noexcept override {
        return broker.stage_records(p, d, r, sample, count, bytes);
    }
    std::optional<StagedContinuation> adopt_staged(Handle, ProducerKey, std::uint8_t, OwnerRevision,
        ProducerSample, std::uint16_t, ReservedBlock &&, ReservedBlock &, WindowId, float, std::uint64_t) noexcept override { return {}; }
    bool discard_staged(const StagedContinuation &s) noexcept override { return broker.discard_staged(s); }
    bool publish_notice(const ProducerNotice &n) noexcept override { return broker.publish_notice(n); }
    bool seal_collection(const SubmissionWitness &w) noexcept override { return broker.seal_collection(w); }
    std::optional<ScreenTick> begin_output_tick(const ScopedContinuation &s, const SubmissionWitness &w,
        Clock::time_point now, bool visible) noexcept override { return broker.begin_output_tick(s, w, now, visible); }
    std::optional<std::uint64_t> resolve_producer_token(const ScopedContinuation &s, ProducerKey p) const noexcept override {
        if (revoke_on_token && consumer_to_revoke) {
            consumer_to_revoke->retire();
            const_cast<Host *>(this)->broker.revoke_producer(p);
        }
        return s == scope && p == producer ? std::optional<std::uint64_t>{7} : std::nullopt;
    }
    std::optional<std::size_t> resolve_body_tokens(const SubmissionWitness &w, WindowId,
        std::span<std::uint64_t> tokens) const noexcept override {
        if (!body_authorized || w != active || tokens.empty()) return std::nullopt;
        tokens[0] = 7; return 1;
    }
    std::optional<ContinuationOutputFacts> output_facts(const ScopedContinuation &s,
        const SubmissionWitness &w) const noexcept override {
        if (s != scope || w != active) return {};
        return ContinuationOutputFacts{{0, 0, 32, 32}, 1, 1, 0, wallpaper_mode ? 2u : 1u};
    }
    std::optional<ContinuationPacket> packet(const ScreenTick &t, std::size_t i) const noexcept override { return broker.packet(t, i); }
    std::optional<ProducerNotice> notice(const ScreenTick &t, std::size_t i) const noexcept override { return broker.notice(t, i); }
    bool with_packet_bytes(const ScreenTick &t, ContinuationPacketReader reader, void *data) const noexcept override {
        ++loans;
        return broker.with_packet_bytes(t, reader, data);
    }
    bool stage_screen(const ScreenTick &t, const ScreenMaterial &m) noexcept override { return broker.stage_screen(t, m); }
    bool account_placement(const ScreenTick &t, const SubmissionWitness &w, std::uint64_t p,
        PlacementResult r) noexcept override { return broker.account_placement(t, w, p, r); }
    bool accept_screen_draw(const ScreenTick &t, const SubmissionWitness &w) noexcept override { return broker.accept_screen_draw(t, w); }
    bool reject_screen(const ScreenTick &t, const SubmissionWitness &w) noexcept override { return broker.reject_screen(t, w); }
    std::optional<CommittedScreen> replay(const ScopedContinuation &s, const SubmissionWitness &w) const noexcept override {
        return broker.replay(s, w);
    }
    void retire_scope(const ScopedContinuation &s) noexcept override { broker.retire_scope(s); }
    bool with_post_wallpaper(const SubmissionWitness &, const PostWallpaperRequest &, PostWallpaperRender, void *) noexcept override { return false; }
    bool with_original_wallpaper(const SubmissionWitness &w, const OriginalWallpaperRequest &,
        OriginalWallpaperRender render, void *context) noexcept override {
        ++wallpaper_borrows;
        if (w != active || !wallpaper_available || wallpaper_protected || capture_active || locked || !render) return false;
        OriginalWallpaperEvidence evidence{}; evidence.witness=w; evidence.texture_identity=wallpaper_identity;
        evidence.owner_identity=wallpaper_owner; evidence.content_revision=wallpaper_revision;
        evidence.context_owner=w.context; evidence.egl_owner=w.egl_owner; evidence.privacy_epoch=wallpaper_privacy;
        evidence.uv={0,0,1,1}; evidence.width=evidence.height=32; evidence.source_public=true;
        last_wallpaper_evidence = evidence;
        return render(context,{evidence,wallpaper.texture});
    }
    bool validate_original_wallpaper(const SubmissionWitness &w, const OriginalWallpaperRequest &,
        const OriginalWallpaperEvidence &e) noexcept override {
        ++wallpaper_validations;
        return w == active && wallpaper_available && !wallpaper_protected && !capture_active && !locked &&
            e.witness == w && e.texture_identity == wallpaper_identity && e.owner_identity == wallpaper_owner &&
            e.content_revision == wallpaper_revision && e.context_owner == w.context && e.egl_owner == w.egl_owner &&
            e.privacy_epoch == wallpaper_privacy && e.uv == std::array<float,4>{0,0,1,1} &&
            e.width == 32 && e.height == 32 && e.source_public;
    }
    bool original_wallpaper_identity_still_authorized(const SubmissionWitness &w,
        const OriginalWallpaperRequest &request, const OriginalWallpaperEvidence &e) noexcept override {
        ++wallpaper_identity_checks;
        return w == active && w.output == e.witness.output && wallpaper_available &&
            !wallpaper_protected && !capture_active && !locked && e.source_public &&
            e.texture_identity == wallpaper_identity && e.owner_identity == wallpaper_owner &&
            e.content_revision == wallpaper_revision && e.context_owner == w.context &&
            e.egl_owner == w.egl_owner && e.privacy_epoch == wallpaper_privacy &&
            e.uv == std::array<float,4>{0,0,1,1} && e.width == 32 && e.height == 32 &&
            request.logical_crop.x == w.logical_x && request.logical_crop.y == w.logical_y &&
            request.logical_crop.w == w.logical_width && request.logical_crop.h == w.logical_height &&
            !request.max_bilinear_taps;
    }
    bool queue(const SubmissionWitness &w, ContinuationPlanStage stage, std::uint64_t token) noexcept override {
        return w == active && (stage == ContinuationPlanStage::PostWindows || stage == ContinuationPlanStage::PostWallpaper) && token == 42;
    }
    std::optional<ContinuationLayer> acquire_layer(const SubmissionWitness &w, const ScopedContinuation &s,
        ScreenRevision revision, std::uint64_t placement, std::uint32_t width, std::uint32_t height,
        const ContinuationGeometry &geometry) noexcept override {
        if (w != active || s != scope || width != 32 || height != 32) return {};
        const auto id = next++;
        try { images.emplace(id, std::make_unique<Image>()); } catch (...) { return {}; }
        return ContinuationLayer{id, s.key.prepared_generation, w.context, width, height, revision, placement, geometry,
            ContinuationLayerState::Candidate};
    }
    bool with_layer_target(const SubmissionWitness &w, const ContinuationLayer &layer,
        ContinuationRender render, void *context) noexcept override {
        const auto it = images.find(layer.lease);
        if (w != active || it == images.end() || deny_target) return false;
        ++updates;
        return render(context, {it->second->framebuffer, it->second->texture, layer.width, layer.height});
    }
    bool promote_layer(const SubmissionWitness &w, const ContinuationLayer &layer) noexcept override {
        if (w != active || !images.contains(layer.lease)) return false;
        ++promotions; return true;
    }
    void release_layer(const ContinuationLayer &layer) noexcept override {
        images.erase(layer.lease);
        if (revoke_on_release && consumer_to_revoke) {
            revoke_on_release = false;
            consumer_to_revoke->retire();
        }
    }
    bool begin_paint(const SubmissionWitness &w, std::uint64_t token, const ContinuationLayer &layer) noexcept override {
        const auto it = images.find(layer.lease);
        if (w != active || token != 42 || deny_paint || it == images.end()) return false;
        if (layer.state == ContinuationLayerState::Candidate && !broker.note_screen_paint(scope, layer.revision, w))
            return false;
        glBindFramebuffer(GL_READ_FRAMEBUFFER, it->second->framebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, output.framebuffer);
        const auto &clip = layer.geometry.clip;
        glBlitFramebuffer(clip.x, clip.y, clip.x + clip.width, clip.y + clip.height,
            clip.x, clip.y, clip.x + clip.width, clip.y + clip.height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        if (glGetError() != GL_NO_ERROR) return false;
        last_painted = layer.lease; ++composites; return !deny_after_paint;
    }
    bool accept_body(const SubmissionWitness &w, WindowId) noexcept override { return w == active && body_authorized; }
};

void run(std::string wasm) {
    auto spec = package(std::move(wasm));
    CHECK(bool(validate_package(spec)));
    auto values = parameter_values(spec); Program program; std::string error;
    if (!values || !program.initialize_window(std::move(spec), *values, error, eglGetProcAddress)) {
        std::fprintf(stderr, "program: %s\n", error.c_str()); ++g_failures; return;
    }
    Host h;
    const auto first = h.witness(1); CHECK(h.acquire(first)); CHECK(h.reserve_scope(h.scope));
    CHECK(h.broker.reserve_producer(h.producer, 0, PublicationKind::AcceptedOwnerDraw, h.limits, std::span(&h.lane, 1)));
    const float record = 1;
    auto staged = h.broker.stage_records(h.producer, 0, {1}, {first.model_frame, 0}, 1,
        std::as_bytes(std::span(&record, 1)));
    CHECK(staged.has_value());
    if (!staged) return;
    CHECK(h.broker.accept_owner({*staged, first, h.scope.scope, OwnerDrawProof::FinalMappedBody, .5F, 9, true}));
    CHECK(h.broker.publish_notice({h.producer, 0, {1}, ProducerNoticeKind::Interrupted, .5F, 9, {}}));
    CHECK(h.close(first, 101));
    const auto second = h.witness(2); CHECK(h.acquire(second));
    ContinuationConsumer consumer(h, h.scope);
    CHECK(consumer.begin(program, second, true, error));
    auto stale = second; ++stale.buffer;
    CHECK(!consumer.draw(ContinuationConsumer::Paint::Candidate, stale, ContinuationPlacement::PostWindows, 42));
    CHECK(!consumer.retired());
    CHECK(!consumer.body(ContinuationConsumer::Paint::Candidate, second, 1, 42));
    CHECK(consumer.plan(ContinuationConsumer::Paint::Candidate, second, ContinuationPlacement::PostWindows, 42));
    CHECK(consumer.draw(ContinuationConsumer::Paint::Candidate, second, ContinuationPlacement::PostWindows, 42));
    CHECK(!consumer.draw(ContinuationConsumer::Paint::Candidate, second, ContinuationPlacement::PostWindows, 42));
    CHECK(h.last_painted && h.images.at(h.last_painted)->pixel()[0] == 255);
    CHECK(h.output.pixel()[0] == 255);
    const auto lease = h.last_painted;
    CHECK(h.broker.seal_collection(second));
    CHECK(h.broker.composed({second, 102, {}}));
    CHECK(consumer.composed({second, 102, {}}));
    CHECK(!consumer.result({second, 999, true}, ScreenRevision{1}));
    CHECK(h.promotions == 0);
    CHECK(h.broker.commit_result({second, 102, true}));
    const CommitReceipt accepted{second, 102, true};
    const auto revision = h.broker.committed_revision(h.scope, accepted);
    CHECK(revision.has_value() && revision->value == 1);
    CHECK(!h.broker.committed_revision(h.scope, {second, 999, true}));
    CHECK(consumer.result(accepted, revision));
    CHECK(h.promotions == 1);
    const auto before = consumer.statistics(); const auto calls = h.updates;
    const auto third = h.witness(3); CHECK(h.acquire(third));
    glBindFramebuffer(GL_FRAMEBUFFER, h.output.framebuffer);
    const GLfloat clear[4] = {};
    glClearBufferfv(GL_COLOR, 0, clear);
    CHECK(h.output.pixel()[0] == 0);
    CHECK(consumer.plan(ContinuationConsumer::Paint::Replay, third, ContinuationPlacement::PostWindows, 42));
    CHECK(consumer.draw(ContinuationConsumer::Paint::Replay, third, ContinuationPlacement::PostWindows, 42));
    CHECK(!consumer.draw(ContinuationConsumer::Paint::Replay, third, ContinuationPlacement::PostWindows, 42));
    CHECK(h.last_painted == lease && h.images.at(lease)->pixel()[0] == 255);
    CHECK(h.output.pixel()[0] == 255);
    CHECK(h.updates == calls && consumer.statistics().draws == before.draws &&
        consumer.statistics().update_passes == before.update_passes);
    CHECK(h.close(third, 103));
    const auto fourth = h.witness(4); CHECK(h.acquire(fourth));
    CHECK(consumer.begin(program, fourth, true, error));
    h.deny_paint = true;
    CHECK(!consumer.draw(ContinuationConsumer::Paint::Candidate, fourth, ContinuationPlacement::PostWindows, 42));
    CHECK(consumer.retired());
    CHECK(!h.broker.replay(h.scope, fourth));
    CHECK(h.images.empty());
    // The exact receipt and the broker's resulting revision are independently
    // necessary: neither a failed native result nor an old revision promotes.
    for (bool native_success : {false, true}) {
        Host denied;
        const auto w = denied.witness(1);
        CHECK(denied.acquire(w));
        CHECK(denied.reserve_scope(denied.scope));
        ContinuationConsumer candidate(denied, denied.scope);
        CHECK(candidate.begin(program, w, true, error));
        CHECK(candidate.draw(ContinuationConsumer::Paint::Candidate, w, ContinuationPlacement::PostWindows, 42));
        CHECK(denied.broker.seal_collection(w));
        CHECK(denied.broker.composed({w, 201, {}}));
        CHECK(candidate.composed({w, 201, {}}));
        auto wrong = w; ++wrong.buffer;
        CHECK(!candidate.result({wrong, 201, true}, ScreenRevision{1}));
        CHECK(denied.broker.commit_result({w, 201, native_success}));
        CHECK(!candidate.result({w, 201, native_success},
            native_success ? std::optional{ScreenRevision{2}} : std::nullopt));
        CHECK(candidate.retired() && denied.promotions == 0 && denied.images.empty());
    }
    // A pending ID is not synchronous zero; zero is valid only when bound at composition.
    for (bool pending : {false, true}) {
        Host host;
        const auto w = host.witness(1);
        CHECK(host.acquire(w)); CHECK(host.reserve_scope(host.scope));
        ContinuationConsumer candidate(host, host.scope);
        CHECK(candidate.begin(program, w, true, error));
        CHECK(candidate.draw(ContinuationConsumer::Paint::Candidate, w, ContinuationPlacement::PostWindows, 42));
        CHECK(host.broker.seal_collection(w));
        const std::optional<std::uint64_t> id = pending ? std::nullopt : std::optional<std::uint64_t>{0};
        CHECK(host.broker.composed({w, id, {}}));
        CHECK(candidate.composed({w, id, {}}));
        if (pending) {
            CHECK(!candidate.result({w, 0, true}, ScreenRevision{1}));
            CHECK(!host.broker.commit_result({w, 0, true}));
            CHECK(host.broker.commit_queued(w, 77));
            CHECK(candidate.commit_queued(w, 77));
        }
        const CommitReceipt receipt{w, pending ? 77u : 0u, true};
        CHECK(host.broker.commit_result(receipt));
        CHECK(candidate.result(receipt, host.broker.committed_revision(host.scope, receipt)));
        CHECK(host.promotions == 1);
    }
    // Revocation during retirement of the old committed layer must stop the
    // current result from publishing the newly promoted candidate.
    {
        Host host;
        auto w = host.witness(1);
        CHECK(host.acquire(w)); CHECK(host.reserve_scope(host.scope));
        ContinuationConsumer candidate(host, host.scope);
        for (std::uint64_t serial = 1; serial <= 2; ++serial) {
            if (serial == 2) { w = host.witness(2); CHECK(host.acquire(w)); }
            CHECK(candidate.begin(program, w, true, error));
            CHECK(candidate.draw(ContinuationConsumer::Paint::Candidate, w, ContinuationPlacement::PostWindows, 42));
            CHECK(host.broker.seal_collection(w));
            const CommitReceipt receipt{w, serial, true};
            CHECK(host.broker.composed({w, serial, {}}));
            CHECK(candidate.composed({w, serial, {}}));
            CHECK(host.broker.commit_result(receipt));
            if (serial == 2) {
                host.consumer_to_revoke = &candidate;
                host.revoke_on_release = true;
                CHECK(!candidate.result(receipt, host.broker.committed_revision(host.scope, receipt)));
                CHECK(candidate.retired() && host.images.empty());
            } else CHECK(candidate.result(receipt, host.broker.committed_revision(host.scope, receipt)));
        }
    }
    // A failed native paint may already have modified the output; the real
    // broker must retain erase debt even though the placement never accounted.
    {
        Host host;
        const auto w = host.witness(1);
        CHECK(host.acquire(w)); CHECK(host.reserve_scope(host.scope));
        ContinuationConsumer candidate(host, host.scope);
        CHECK(candidate.begin(program, w, true, error));
        host.deny_after_paint = true;
        CHECK(!candidate.draw(ContinuationConsumer::Paint::Candidate, w, ContinuationPlacement::PostWindows, 42));
        CHECK(host.output.pixel()[0] == 255 && host.broker.erase_debt(w.output).has_value());
        CHECK(candidate.retired());
    }
    // Reentrant producer revocation invalidates the broker bank during token
    // lookup. No packet loan or guest update may happen afterward.
    {
        Host host;
        const auto w1 = host.witness(1);
        CHECK(host.acquire(w1)); CHECK(host.reserve_scope(host.scope));
        CHECK(host.broker.reserve_producer(host.producer, 0, PublicationKind::AcceptedOwnerDraw,
            host.limits, std::span(&host.lane, 1)));
        const auto packet = host.broker.stage_records(host.producer, 0, {1}, {w1.model_frame, 0}, 1,
            std::as_bytes(std::span(&record, 1)));
        CHECK(packet.has_value());
        if (packet) CHECK(host.broker.accept_owner({*packet, w1, host.scope.scope,
            OwnerDrawProof::FinalMappedBody, .5F, 9, true}));
        CHECK(host.close(w1, 111));
        const auto w2 = host.witness(2); CHECK(host.acquire(w2));
        ContinuationConsumer candidate(host, host.scope);
        host.consumer_to_revoke = &candidate;
        host.revoke_on_token = true;
        CHECK(!candidate.begin(program, w2, true, error));
        CHECK(candidate.retired() && host.loans == 0 && host.images.empty());
    }
}

void instance_prefix(std::string wasm) {
    auto spec = package(std::move(wasm));
    spec.parameters.push_back({.name = "instance_count",
        .initial = Value{.type = ValueType::Int}, .minimum = 0, .maximum = 4});
    spec.buffers.push_back({.name = "instances", .bytes = 4 * sizeof(float)});
    spec.meshes.push_back({.name = "instanced", .count = 3, .instances = 4,
        .drawInstancesParameter = 0,
        .attributes = {{.location = 0, .components = 1, .stride = sizeof(float), .divisor = 1,
            .buffer = {ResourceKind::Buffer, 0, Side::Single}}}});
    spec.passes[5].cpu = "instance_update";
    spec.passes[5].cpu_parameters = {0};
    spec.passes[5].outputs = {{ResourceKind::Buffer, 0, Side::Single}};
    spec.passes[6].mesh = 0;
    spec.passes[6].vertex = R"(
layout(location=0) in float instance_value;
out vec2 hypr_uv;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    hypr_uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, instance_value);
})";
    CHECK(bool(validate_package(spec)));
    auto values = parameter_values(spec); Program program; std::string error;
    if (!values || !program.initialize_window(std::move(spec), *values, error, eglGetProcAddress)) {
        std::fprintf(stderr, "instance prefix program: %s\n", error.c_str()); ++g_failures; return;
    }
    // The first update primes the instance through the ordinary scratch path.
    // Subsequent buffer-only updates must not depend on a bound draw target.
    {
        Instance instance;
        CHECK(!instance.can_update_continuation_buffers());
        CHECK(instance.initialize_continuation(program, 0, 32, 32, error));
        CHECK(!instance.can_update_continuation_buffers());
        Image scratch, first_target, replacement;
        HyprimateContinuationScreenV1 screen{};
        screen.width = screen.height = 32;
        HyprimateContinuationOutputV1 output{};
        output.logical[2] = output.logical[3] = 32;
        output.scale = 1; output.regular_scope = 2; output.stream_seed = 1;
        HyprimateContinuationFrameResultV1 result{};
        std::array<HyprimateContinuationDrawV1, 1> draws{};
        screen.tick = 1;
        CHECK(instance.update_continuation(screen, output, {},
            {scratch.framebuffer, scratch.texture, 32, 32}, result, draws, error));
        CHECK(instance.render_continuation(0, {first_target.framebuffer, first_target.texture, 32, 32}, error));
        CHECK(first_target.pixel()[0] == 255);
        CHECK(instance.accept_continuation(screen.tick));
        CHECK(instance.can_update_continuation_buffers());
        for (screen.tick = 2; screen.tick <= 4; ++screen.tick) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(1, 2, 17, 19);
            if (screen.tick == 2) {
                auto invalid_output = output;
                invalid_output.scale = 0;
                CHECK(!instance.update_continuation_buffers(screen, invalid_output, {}, result, draws, error));
            }
            const auto before = instance.statistics();
            CHECK(instance.update_continuation_buffers(screen, output, {}, result, draws, error));
            GLint framebuffer = -1, viewport[4]{};
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
            glGetIntegerv(GL_VIEWPORT, viewport);
            CHECK(framebuffer == 0 && viewport[0] == 1 && viewport[1] == 2 &&
                viewport[2] == 17 && viewport[3] == 19);
            CHECK(instance.statistics().draws == before.draws &&
                instance.statistics().render_passes == before.render_passes);
            glBindFramebuffer(GL_FRAMEBUFFER, replacement.framebuffer);
            const GLfloat clear[4] = {};
            glClearBufferfv(GL_COLOR, 0, clear);
            const bool painted = instance.render_continuation(0,
                {replacement.framebuffer, replacement.texture, 32, 32}, error);
            if (screen.tick == 4) {
                CHECK(!painted && replacement.pixel()[0] == 0);
                break;
            }
            CHECK(painted);
            CHECK(replacement.pixel()[0] == (screen.tick == 2 ? 0 : 255));
            CHECK(instance.accept_continuation(screen.tick));
        }
    }
    Host host;
    ContinuationConsumer consumer(host, host.scope);
    for (std::uint64_t serial = 1; serial <= 4; ++serial) {
        const auto w = host.witness(serial);
        CHECK(host.acquire(w));
        if (serial == 1) CHECK(host.reserve_scope(host.scope));
        glBindFramebuffer(GL_FRAMEBUFFER, host.output.framebuffer);
        const GLfloat clear[4] = {};
        glClearBufferfv(GL_COLOR, 0, clear);
        const auto updates = host.updates;
        CHECK(consumer.begin(program, w, true, error));
        // Host does not opt in: even warm updates use its scratch-target callback.
        CHECK(host.updates == updates + 1);
        const auto composites = host.composites;
        const bool painted = consumer.draw(ContinuationConsumer::Paint::Candidate, w,
            ContinuationPlacement::PostWindows, 42);
        if (serial == 4) {
            CHECK(!painted && consumer.retired());
            CHECK(host.composites == composites && host.output.pixel()[0] == 0);
            break;
        }
        CHECK(painted);
        CHECK(host.output.pixel()[0] == (serial == 2 ? 0 : 255));
        CHECK(host.broker.seal_collection(w));
        const CommitReceipt receipt{w, serial, true};
        CHECK(host.broker.composed({w, serial, {}}));
        CHECK(consumer.composed({w, serial, {}}));
        CHECK(host.broker.commit_result(receipt));
        CHECK(consumer.result(receipt, host.broker.committed_revision(host.scope, receipt)));
    }
}

void mixed_prefix(std::string wasm) {
    auto spec = package(std::move(wasm));
    spec.buffers.push_back({.name = "shared", .bytes = 4 * sizeof(float)});
    spec.meshes.push_back({.name = "mixed", .count = 3, .instances = 2,
        .attributes = {
            {.location = 0, .components = 1, .stride = sizeof(float),
                .buffer = {ResourceKind::Buffer, 0, Side::Single}},
            {.location = 1, .components = 1, .stride = sizeof(float), .divisor = 1,
                .buffer = {ResourceKind::Buffer, 0, Side::Single}}}});
    spec.passes[5].cpu = "mixed_update";
    spec.passes[5].outputs = {{ResourceKind::Buffer, 0, Side::Single}};
    spec.passes[6].mesh = 0;
    spec.passes[6].vertex = R"(
layout(location=0) in float vertex_value;
layout(location=1) in float instance_value;
out vec2 hypr_uv;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    hypr_uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, (vertex_value + instance_value) * 0.5);
})";
    CHECK(bool(validate_package(spec)));
    auto values = parameter_values(spec); Program program; std::string error;
    if (!values || !program.initialize_window(std::move(spec), *values, error, eglGetProcAddress)) {
        std::fprintf(stderr, "mixed prefix program: %s\n", error.c_str()); ++g_failures; return;
    }
    {
        Instance instance;
        CHECK(instance.initialize_continuation(program, 0, 32, 32, error));
        Image scratch, target;
        HyprimateContinuationScreenV1 screen{};
        screen.width = screen.height = 32;
        HyprimateContinuationOutputV1 output{};
        output.logical[2] = output.logical[3] = 32;
        output.scale = 1; output.regular_scope = 2; output.stream_seed = 1;
        HyprimateContinuationFrameResultV1 result{};
        std::array<HyprimateContinuationDrawV1, 1> draws{};
        screen.tick = 1;
        CHECK(instance.update_continuation(screen, output, {},
            {scratch.framebuffer, scratch.texture, 32, 32}, result, draws, error));
        CHECK(instance.render_continuation(0, {target.framebuffer, target.texture, 32, 32}, error));
        CHECK(target.pixel()[0] == 255);
        CHECK(instance.accept_continuation(screen.tick));
        CHECK(!instance.update_continuation_buffers(screen, output, {}, result, draws, error));
        glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
        const GLfloat clear[4] = {};
        glClearBufferfv(GL_COLOR, 0, clear);
        CHECK(!instance.render_continuation(0, {target.framebuffer, target.texture, 32, 32}, error));
        CHECK(target.pixel()[0] == 0);
    }
    Host host;
    ContinuationConsumer consumer(host, host.scope);
    for (std::uint64_t serial = 1; serial <= 2; ++serial) {
        const auto w = host.witness(serial);
        CHECK(host.acquire(w));
        if (serial == 1) CHECK(host.reserve_scope(host.scope));
        glBindFramebuffer(GL_FRAMEBUFFER, host.output.framebuffer);
        const GLfloat clear[4] = {};
        glClearBufferfv(GL_COLOR, 0, clear);
        const auto composites = host.composites;
        if (serial == 2) {
            CHECK(!consumer.begin(program, w, true, error));
            const bool painted = consumer.draw(ContinuationConsumer::Paint::Candidate, w,
                ContinuationPlacement::PostWindows, 42);
            CHECK(!painted && consumer.retired());
            CHECK(host.composites == composites && host.output.pixel()[0] == 0);
            break;
        }
        CHECK(consumer.begin(program, w, true, error));
        const bool painted = consumer.draw(ContinuationConsumer::Paint::Candidate, w,
            ContinuationPlacement::PostWindows, 42);
        CHECK(painted && host.output.pixel()[0] == 255);
        CHECK(host.broker.seal_collection(w));
        const CommitReceipt receipt{w, serial, true};
        CHECK(host.broker.composed({w, serial, {}}));
        CHECK(consumer.composed({w, serial, {}}));
        CHECK(host.broker.commit_result(receipt));
        CHECK(consumer.result(receipt, host.broker.committed_revision(host.scope, receipt)));
    }
}
void wallpaper_continuation(std::string wasm) {
    auto spec=wallpaper_package(std::move(wasm));
    CHECK(bool(validate_package(spec)));
    auto values=parameter_values(spec); Program program; std::string error;
    if (!values || !program.initialize_window(std::move(spec),*values,error,eglGetProcAddress)) {
        std::fprintf(stderr,"wallpaper program: %s\n",error.c_str()); ++g_failures; return;
    }
    Host host;
    host.wallpaper_mode=true;
    host.limits.placements=std::uint64_t{1}<<static_cast<unsigned>(ContinuationPlacement::PostWallpaper);
    const auto first=host.witness(1); CHECK(host.acquire(first)); CHECK(host.reserve_scope(host.scope));
    CHECK(host.broker.reserve_producer(host.producer,0,PublicationKind::AcceptedOwnerDraw,host.limits,std::span(&host.lane,1)));
    const float record=1;
    auto staged=host.broker.stage_records(host.producer,0,{1},{first.model_frame,0},1,std::as_bytes(std::span(&record,1)));
    CHECK(staged.has_value()); if (!staged) return;
    CHECK(host.broker.accept_owner({*staged,first,host.scope.scope,OwnerDrawProof::FinalMappedBody,.5F,9,true}));
    CHECK(host.broker.publish_notice({host.producer,0,{1},ProducerNoticeKind::Interrupted,.5F,9,{}}));
    CHECK(host.close(first,101));
    std::array<unsigned char,32*32*4> source{};
    for (unsigned y=0;y<32;++y) for (unsigned x=0;x<32;++x) {
        const auto i=(y*32+x)*4; source[i]=static_cast<unsigned char>(x*7);
        source[i+1]=static_cast<unsigned char>(y*7); source[i+2]=64; source[i+3]=255;
    }
    glBindTexture(GL_TEXTURE_2D,host.wallpaper.texture);
    glTexSubImage2D(GL_TEXTURE_2D,0,0,0,32,32,GL_RGBA,GL_UNSIGNED_BYTE,source.data());
    host.wallpaper_available=true;
    const auto second=host.witness(2); CHECK(host.acquire(second));
    ContinuationConsumer consumer(host,host.scope);
    CHECK(consumer.begin(program,second,true,error));
    CHECK(consumer.plan(ContinuationConsumer::Paint::Candidate,second,ContinuationPlacement::PostWallpaper,42));
    CHECK(consumer.draw(ContinuationConsumer::Paint::Candidate,second,ContinuationPlacement::PostWallpaper,42));
    const auto sampled=host.output.pixel();
    CHECK(host.wallpaper_borrows==1 && sampled[0]>35 && sampled[0]<75 &&
        sampled[1]>35 && sampled[1]<75 && sampled[2]>55 && sampled[2]<75);
    CHECK(host.broker.seal_collection(second)); CHECK(host.broker.composed({second,102,{}}));
    CHECK(consumer.composed({second,102,{}})); CHECK(host.broker.commit_result({second,102,true}));
    const CommitReceipt accepted{second,102,true};
    CHECK(consumer.result(accepted,host.broker.committed_revision(host.scope,accepted)));
    CHECK(host.last_wallpaper_evidence.has_value());
    const auto third=host.witness(3);
    const OriginalWallpaperRequest request{{second.logical_x,second.logical_y,second.logical_width,second.logical_height},0};
    if (host.last_wallpaper_evidence)
        CHECK(host.validate_original_wallpaper(second,request,*host.last_wallpaper_evidence));
    const auto painted_before_replay=host.composites;
    CHECK(host.acquire(third));
    if (host.last_wallpaper_evidence) {
        CHECK(!host.validate_original_wallpaper(third,request,*host.last_wallpaper_evidence));
        CHECK(host.original_wallpaper_identity_still_authorized(third,request,*host.last_wallpaper_evidence));
    }
    glBindFramebuffer(GL_FRAMEBUFFER,host.output.framebuffer); const GLfloat clear[4]={};
    glClearBufferfv(GL_COLOR,0,clear);
    CHECK(consumer.plan(ContinuationConsumer::Paint::Replay,third,ContinuationPlacement::PostWallpaper,42));
    CHECK(consumer.draw(ContinuationConsumer::Paint::Replay,third,ContinuationPlacement::PostWallpaper,42));
    CHECK(!consumer.retired() && host.composites==painted_before_replay &&
        host.output.pixel()[3]==0 && host.images.size()==1 && host.wallpaper_identity_checks>0);
    CHECK(host.close(third,103));
    const auto fourth=host.witness(4); CHECK(host.acquire(fourth));
    ++host.wallpaper_owner;
    if (host.last_wallpaper_evidence)
        CHECK(!host.original_wallpaper_identity_still_authorized(fourth,request,*host.last_wallpaper_evidence));
    --host.wallpaper_owner; host.wallpaper_available=false;
    glBindFramebuffer(GL_FRAMEBUFFER,host.output.framebuffer); glClearBufferfv(GL_COLOR,0,clear);
    CHECK(consumer.plan(ContinuationConsumer::Paint::Replay,fourth,ContinuationPlacement::PostWallpaper,42));
    CHECK(!consumer.draw(ContinuationConsumer::Paint::Replay,fourth,ContinuationPlacement::PostWallpaper,42));
    CHECK(consumer.retired() && host.wallpaper_identity_checks>1 && host.output.pixel()[3]==0);
    CHECK(host.images.empty());

    for (unsigned denied=0;denied<3;++denied) {
        Host protected_host;
        protected_host.limits.placements=std::uint64_t{1}<<static_cast<unsigned>(ContinuationPlacement::PostWallpaper);
        protected_host.wallpaper_mode=true;
        const auto owner=protected_host.witness(1); CHECK(protected_host.acquire(owner));
        CHECK(protected_host.reserve_scope(protected_host.scope));
        CHECK(protected_host.broker.reserve_producer(protected_host.producer,0,PublicationKind::AcceptedOwnerDraw,
            protected_host.limits,std::span(&protected_host.lane,1)));
        auto packet=protected_host.broker.stage_records(protected_host.producer,0,{1},{owner.model_frame,0},1,
            std::as_bytes(std::span(&record,1)));
        CHECK(packet.has_value()); if (!packet) continue;
        CHECK(protected_host.broker.accept_owner({*packet,owner,protected_host.scope.scope,
            OwnerDrawProof::FinalMappedBody,.5F,9,true}));
        CHECK(protected_host.broker.publish_notice({protected_host.producer,0,{1},
            ProducerNoticeKind::Interrupted,.5F,9,{}})); CHECK(protected_host.close(owner,201));
        protected_host.wallpaper_available=true;
        if (denied==0) protected_host.wallpaper_protected=true;
        if (denied==1) protected_host.capture_active=true;
        if (denied==2) protected_host.locked=true;
        const auto w=protected_host.witness(2); CHECK(protected_host.acquire(w));
        ContinuationConsumer fallback(protected_host,protected_host.scope);
        CHECK(fallback.begin(program,w,true,error));
        CHECK(fallback.plan(ContinuationConsumer::Paint::Candidate,w,ContinuationPlacement::PostWallpaper,42));
        CHECK(fallback.draw(ContinuationConsumer::Paint::Candidate,w,ContinuationPlacement::PostWallpaper,42));
        const auto pixel=protected_host.output.pixel();
        CHECK(pixel[0]<3 && pixel[1]>95 && pixel[1]<110 && pixel[2]>195 && pixel[2]<212 && pixel[3]==255);
        CHECK(protected_host.wallpaper_borrows==1);
    }
}
}

int main(int argc, char **argv) {
    const bool es30 = argc == 3 && std::string_view(argv[2]) == "--require-es30";
    if (argc != 2 && !es30) return 2;
    gl_harness::CContext context(32, 32);
    if (!context.valid()) return 77;
    GLint major = 0, minor = 0; glGetIntegerv(GL_MAJOR_VERSION, &major); glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (es30 && (major != 3 || minor != 0)) return 77;
    std::ifstream file(argv[1], std::ios::binary);
    std::string wasm{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    if (wasm.empty()) { std::fprintf(stderr, "missing guest fixture\n"); return 1; }
    instance_prefix(wasm);
    mixed_prefix(wasm);
    wallpaper_continuation(wasm);
    run(std::move(wasm));
    return g_failures ? 1 : 0;
}
