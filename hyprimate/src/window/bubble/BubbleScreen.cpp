#include "window/bubble/BubbleScreen.hpp"

#include <algorithm>
#include <cmath>

namespace hyprimate::bubble_screen {
    namespace {
        bool finite(float value) { return std::isfinite(value) && std::abs(value) <= 1e6F; }
        bool finite(const std::array<float,2> &v) { return finite(v[0]) && finite(v[1]); }
        bool valid(const Record &r) {
            if (r.version != 1 || r.kind < 1 || r.kind > 3 || (r.flags & ~3U) ||
                !finite(r.origin) || !finite(r.position) || !finite(r.velocity) ||
                !finite(r.anchor) || !finite(r.squash) || !finite(r.squash_rate) ||
                !finite(r.radius) || !finite(r.width) || !finite(r.thickness) || !finite(r.seed) ||
                !finite(r.flow) || !finite(r.attach) || !finite(r.life) || !finite(r.delay) ||
                !finite(r.duration) || r.duration <= 0) return false;
            if (r.kind == static_cast<unsigned>(Kind::Trail)) return r.width > 0 && r.thickness > 0;
            if (r.flags || r.strand) return false;
            if (r.kind == static_cast<unsigned>(Kind::Release)) return r.radius > 0 && r.thickness > 0;
            return r.radius > 0;
        }
        float f(double value) { return static_cast<float>(value); }
        Lane lane(double a,double b,double c,double d) { return {f(a),f(b),f(c),f(d)}; }
        void include(Box &box,Vec2 p,double radius) {
            if (!(box.w>0 && box.h>0)) {box={p.x-radius,p.y-radius,2*radius,2*radius};return;}
            const double x=std::min(box.x,p.x-radius), y=std::min(box.y,p.y-radius);
            box.w=std::max(box.x+box.w,p.x+radius)-x;box.h=std::max(box.y+box.h,p.y+radius)-y;
            box.x=x;box.y=y;
        }
    }
    Store::Store(std::uint64_t serial) noexcept : wake(serial * 0x9E3779B97F4A7C15ULL) {}
    bool Store::advance(Frame frame,std::span<const Record> records) noexcept {
        if (frame.revision<=last_revision || !std::isfinite(frame.delta) || frame.delta<0 ||
            !std::isfinite(frame.producer_progress) || frame.producer_progress<last_progress ||
            (frame.ended && frame.cancelled) || (frame.cancelled && !records.empty()) ||
            records.size()>MAX_RECORDS) return false;
        unsigned trails=0,releases=0,impacts=0;
        for (const auto &r:records) {
            if (!valid(r)) return false;
            trails += r.kind==static_cast<unsigned>(Kind::Trail);
            releases += r.kind==static_cast<unsigned>(Kind::Release);
            impacts += r.kind==static_cast<unsigned>(Kind::Impact);
        }
        if (trails>16 || releases>16 || impacts>8 || impacts>MAX_BEADS-bead_count) return false;
        const auto update = [&](Store &next) {
            const double delta = std::min(frame.delta, STALL_SECONDS);
            next.wake.advance(delta);
            std::size_t kept = 0;
            for (std::size_t i = 0; i < next.bead_count; ++i) {
                auto bead = next.beads[i];
                if (bead.pending && frame.cancelled) continue;
                if (bead.pending) {
                    bead.age = frame.producer_progress - bead.land;
                    if (bead.age >= 0 || frame.ended) bead.pending = false;
                } else bead.age += delta;
                if (bead.age < bead.lifetime) next.beads[kept++] = bead;
            }
            next.bead_count = kept;
            for (const auto &record : records) {
                const Vec2 origin{record.origin[0], record.origin[1]};
                if (record.kind == static_cast<unsigned>(Kind::Trail)) {
                    BubbleTrailPoint point{
                        .position = {record.position[0], record.position[1]},
                        .velocity = {record.velocity[0], record.velocity[1]},
                        .half_width = record.width, .thickness = record.thickness,
                        .strand = record.strand, .provisional = bool(record.flags & Provisional),
                        .last = bool(record.flags & Last)};
                    if (!next.wake.extend(point, origin)) return false;
                } else if (record.kind == static_cast<unsigned>(Kind::Release)) {
                    BubbleRelease release{};
                    release.micro.centre = {record.position[0], record.position[1]};
                    release.micro.anchor = {record.anchor[0], record.anchor[1]};
                    release.micro.radius = record.radius; release.micro.growth = 1;
                    release.micro.thickness = record.thickness; release.micro.seed = record.seed;
                    release.micro.flow = record.flow; release.micro.attach = record.attach;
                    release.micro.visibility = 1;
                    release.micro.squash = {record.squash[0], record.squash[1]};
                    release.velocity = {record.velocity[0], record.velocity[1]};
                    release.squash_rate = {record.squash_rate[0], record.squash_rate[1]};
                    release.life = record.life;
                    if (!next.wake.release(release, origin)) return false;
                } else {
                    const double lifetime = std::clamp(.35 + .07 * record.radius, .35, .7);
                    if (record.delay <= -lifetime) continue;
                    next.beads[next.bead_count++] = {
                        .position = {origin.x + record.position[0], origin.y + record.position[1]},
                        .drift = {record.velocity[0], record.velocity[1]}, .radius = record.radius,
                        .age = -record.delay, .lifetime = lifetime,
                        .land = frame.producer_progress + record.delay, .pending = record.delay > 0};
                }
            }
            next.last_revision = frame.revision;
            next.last_progress = frame.producer_progress;
            return true;
        };
        // Advancing without ingress cannot fail and needs no state copy. Ingress is
        // transactional because a later strand or foam slot can exhaust capacity.
        if (records.empty()) return update(*this);
        auto candidate=*this;
        if (!update(candidate)) return false;
        *this=candidate;
        return true;
    }
    void Store::view(View &out) const noexcept {
        out={};BubbleWakeView view{};wake.view(view);
        Box bounds=wake.bounds();
        out.wake_bounds=lane(bounds.x,bounds.y,bounds.w,bounds.h);
        out.material=lane(view.seed,0,0,0);
        out.counts=lane(view.node_count,view.segment_count,view.bubble_count,0);
        for (std::size_t i=0;i<view.node_count;++i) {
            const auto &n=view.nodes[i];
            out.nodes[2*i]=lane(n.position.x,n.position.y,n.direction.x,n.direction.y);
            out.nodes[2*i+1]=lane(n.half_width,n.arc,n.thickness,n.evaporated);
        }
        for (std::size_t i=0;i<view.segment_count;++i) {
            const auto &s=view.segments[i];out.segments[i]=lane(s.first,s.count,s.from,s.to);
        }
        for (std::size_t i=0;i<view.bubble_count;++i) {
            const auto &b=view.bubbles[i];out.bubbles[i]={lane(b.centre.x,b.centre.y,b.radius,b.growth),
                lane(b.anchor.x,b.anchor.y,b.attach,b.collapse),lane(b.thickness,b.seed,b.flow,b.visibility),
                lane(b.squash.x,b.squash.y,0,0)};
        }
        std::size_t count=0;
        for (std::size_t i=0;i<bead_count;++i) {
            const auto &b=beads[i];if (b.age<0) continue;
            const Vec2 p{b.position.x+b.drift.x*b.age,b.position.y+b.drift.y*b.age};
            const double radius=b.radius*(1+.3*std::min(b.age/.03,1.0))*std::sqrt(std::max(0.0,1-b.age/b.lifetime));
            out.beads[count++]={lane(p.x,p.y,p.x,p.y),lane(radius,0,0,0)};
            include(bounds,p,radius+4);
        }
        out.counts[3]=f(count);out.bounds=lane(bounds.x,bounds.y,bounds.w,bounds.h);
    }
}
