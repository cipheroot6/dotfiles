#include "ClawModel.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace claw {
namespace {
constexpr double pi = 3.14159265358979323846;
double clamp(double x, double lo, double hi) { return std::max(lo, std::min(hi, x)); }
double mix(double a, double b, double t) { return a + (b - a) * t; }
double smooth(double a, double b, double x) { double t = clamp((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
template<class V> V add(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
template<class V> V sub(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
template<class V> V mul(V a, double s) { return {a.x * s, a.y * s, a.z * s}; }
template<class V> double dot(V a, V b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
template<class V> V cross(V a, V b) { return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x}; }
template<class V> double norm(V a) { return std::sqrt(dot(a, a)); }
template<class V> bool finite(V a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
bool validBox(Box b) { return std::isfinite(b.x) && std::isfinite(b.y) && std::isfinite(b.w) && std::isfinite(b.h) && b.w > 0 && b.h > 0 && std::isfinite(b.x+b.w) && std::isfinite(b.y+b.h); }
struct Random {
    uint64_t state;
    uint64_t next() { uint64_t z = (state += UINT64_C(0x9E3779B97F4A7C15)); z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9); z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB); return z ^ (z >> 31); }
    double uniform() { return (next() >> 11) * 0x1.0p-53; }
};
}

ClawModel::Vec ClawModel::rotate(Quat q, Vec v) {
    Vec u{q.x, q.y, q.z};
    return add(v, add(mul(cross(u, v), 2*q.w), mul(cross(u, cross(u, v)), 2)));
}

bool ClawModel::start(Box capture, Box screen, double duration, const ClawParams& p, uint64_t seed) {
    started_ = false;
    if (!validBox(capture) || !validBox(screen) || !std::isfinite(duration) ||
        !std::isfinite(p.air) || !std::isfinite(p.curl) || !std::isfinite(p.fling) ||
        !std::isfinite(p.gash_width) || !std::isfinite(p.gravity) || !std::isfinite(p.hang) || !std::isfinite(p.spin)) return false;
    time_ = done_ = 0;
    width_ = capture.w; height_ = capture.h;
    screen_ = {screen.x - capture.x, screen.y - capture.y, screen.w, screen.h};
    if (!validBox(screen_)) return false;
    duration_ = duration > 0 ? duration : 2.2;
    scale_ = clamp(duration_ / 2.2, 0.35, 1);
    params_ = p;
    viewx_ = screen_.x + 0.5 * screen_.w; viewy_ = screen_.y + 0.5 * screen_.h;
    focal_ = 1.6 * std::max(screen_.w, screen_.h);
    if (!std::isfinite(focal_) || !std::isfinite(viewx_) || !std::isfinite(viewy_)) return false;
    Random rng{seed};
    auto r = [&]() { return rng.uniform(); };
    if (p.swipes == 0) { double v = r(); swipeCount_ = v < 0.2 ? 1 : v < 0.7 ? 2 : 3; }
    else swipeCount_ = std::max(1, std::min(3, p.swipes));
    talonCount_ = std::max(2, std::min(4, p.talons));
    pieceCount_ = 1;
    for (int s = 0; s < swipeCount_; ++s) pieceCount_ *= talonCount_ + 1;
    std::fill_n(pieces_, pieceCount_, Piece{});
    salt_ = static_cast<double>(rng.next() & 0xffff);
    const double minDim = std::min(width_, height_);
    double firstAngle = 0;
    for (int s = 0; s < swipeCount_; ++s) {
        Swipe& sw = swipes_[s];
        double a = 0;
        if (s == 0) { a = mix(32, 58, r()) * pi / 180; if (r() < 0.5) a = pi - a; firstAngle = a; }
        else if (s == 1) a = pi - firstAngle + mix(-12, 12, r()) * pi / 180;
        else { a = mix(8, 22, r()) * pi / 180; if (r() < 0.5) a = pi - a; }
        sw.dx = std::cos(a); sw.dy = std::sin(a);
        sw.cx = width_ * (0.5 + (r()-0.5)*0.36); sw.cy = height_ * (0.5 + (r()-0.5)*0.30);
        double umin = std::numeric_limits<double>::infinity(), umax = -umin;
        for (int i = 0; i < 4; ++i) {
            double u = ((i & 1 ? width_ : 0) - sw.cx)*sw.dx + ((i & 2 ? height_ : 0) - sw.cy)*sw.dy;
            umin = std::min(umin, u); umax = std::max(umax, u);
        }
        sw.half = std::max(0.5*(umax-umin), 1.0);
        double spacing = clamp(minDim * mix(0.09, 0.14, r()), 18, 120);
        double bow = minDim * mix(0.02, 0.08, r());
        bow *= r() < 0.5 ? -1 : 1;
        sw.curvature = bow / (sw.half * sw.half); sw.fan = (r()-0.5)*0.3;
        // Multi-swipe cuts overlap slightly so the last swipe doesn't delay the whole fall.
        sw.start = s == 0 ? 0.04*scale_ : swipes_[s-1].start + (0.065+0.05*r())*scale_;
        sw.duration = (0.075+0.035*r())*scale_;
        for (int k = 0; k < talonCount_; ++k) {
            double c = 0.5*(talonCount_-1);
            sw.offset[k] = (k-c)*spacing + (r()-0.5)*0.2*spacing;
            sw.entry[k] = mix(umin, umax, mix(0.04, 0.20, r()));
            sw.exit[k] = mix(umin, umax, mix(0.80, 0.97, r()));
            sw.width[k] = 0.5*p.gash_width*mix(1.0, 0.72, std::abs(k-c)/c)*mix(0.9, 1.1, r());
        }
        done_ = std::max(done_, sw.start + sw.duration);
    }
    done_ += 0.03*scale_;
    const double dx = width_/96, dy = height_/96, cellArea = dx*dy;
    if (!std::isfinite(cellArea) || cellArea <= 0) return false;
    for (int y = 0; y < 96; ++y) for (int x = 0; x < 96; ++x) {
        double px = (x+0.5)*dx, py = (y+0.5)*dy;
        int id = 0, factor = 1;
        for (int s = 0; s < swipeCount_; ++s) {
            const Swipe& sw = swipes_[s];
            double qx = px-sw.cx, qy = py-sw.cy;
            double u = qx*sw.dx + qy*sw.dy, v = -qx*sw.dy + qy*sw.dx;
            int band = 0;
            for (int k = 0; k < talonCount_; ++k) {
                double curve = sw.curvature*u*u + sw.offset[k]*(1 + sw.fan*u/sw.half);
                if (v > curve) ++band;
            }
            id += factor*band; factor *= talonCount_+1;
        }
        Piece& piece = pieces_[id];
        if (!piece.samples) { piece.minx = piece.maxx = px; piece.miny = piece.maxy = py; piece.topSum = px; piece.topCount = 1; }
        else {
            piece.minx = std::min(piece.minx, px); piece.maxx = std::max(piece.maxx, px);
            piece.maxy = py;
            if (py == piece.miny) { piece.topSum += px; ++piece.topCount; }
        }
        ++piece.samples; piece.sx += px; piece.sy += py; piece.sxx += px*px; piece.syy += py*py; piece.sxy += px*py;
    }
    for (int id = 0; id < pieceCount_; ++id) {
        Piece& piece = pieces_[id];
        if (piece.samples) {
            double area = piece.samples*cellArea;
            piece.cx = piece.sx/piece.samples; piece.cy = piece.sy/piece.samples;
            double xx = piece.sxx*cellArea - area*piece.cx*piece.cx + area*dx*dx/12;
            double yy = piece.syy*cellArea - area*piece.cy*piece.cy + area*dy*dy/12;
            double xy = piece.sxy*cellArea - area*piece.cx*piece.cy;
            piece.length = std::sqrt(area);
            piece.ixx = yy/area + 0.01*area; piece.iyy = xx/area + 0.01*area;
            piece.ixy = -xy/area; piece.izz = piece.ixx + piece.iyy;
            double phi = 0.5*std::atan2(2*xy, xx-yy); piece.axisx = std::cos(phi); piece.axisy = std::sin(phi);
            piece.anchorx = piece.topSum/piece.topCount; piece.anchory = piece.miny;
            piece.minx = clamp(piece.minx-0.5*dx-4, 0, width_); piece.maxx = clamp(piece.maxx+0.5*dx+4, 0, width_);
            piece.miny = clamp(piece.miny-0.5*dy-4, 0, height_); piece.maxy = clamp(piece.maxy+0.5*dy+4, 0, height_);
        } else { piece.cx = width_*0.5; piece.cy = height_*0.5; piece.anchorx = piece.cx; piece.anchory = piece.cy; piece.length = 1; }
        piece.position = {piece.cx, piece.cy, 0};
        piece.release = done_ + (0.02 + 0.10*r() + 0.12*(1-piece.cy/height_))*scale_;
        bool hanging = r() < p.hang && std::hypot(piece.cx-piece.anchorx, piece.cy-piece.anchory) >= 2;
        piece.hang = hanging ? (0.10+0.30*r())*scale_ : 0;
        piece.thetaDot = (r()-0.5)*0.8;
        piece.kn = p.air*0.0015*(0.8+0.4*r()); piece.kt = 0.05*piece.kn; piece.cp = 0.2*(0.8+0.4*r());
        double beta = 2*pi*r(), tilt = p.spin*(0.4+1.6*r());
        piece.kick = {std::cos(beta)*tilt, std::sin(beta)*tilt, 0};
        double sign = r() < 0.5 ? -1 : 1;
        piece.kick.z = p.spin*sign*(0.2+1.2*r())*clamp(120/piece.length, 0.5, 2);
        double speed = p.fling*(50+150*r());
        double angle = (r()-0.5)*0.9;
        const Swipe& last = swipes_[swipeCount_-1];
        double cs = std::cos(angle), sn = std::sin(angle), factor = piece.hang > 0 ? 0.35 : 1;
        piece.fling = {factor*speed*(last.dx*cs-last.dy*sn), factor*speed*(last.dx*sn+last.dy*cs), p.fling*(-60+120*r())};
    }
    started_ = true;
    return true;
}

bool ClawModel::projectedBounds(const Piece& p, Box& bounds) const {
    double loX = std::numeric_limits<double>::infinity(), loY = loX, hiX = -loX, hiY = -loX;
    for (int i = 0; i < 4; ++i) {
        double x = (i & 1 ? p.maxx : p.minx)-p.cx, y = (i & 2 ? p.maxy : p.miny)-p.cy;
        double d = x*p.axisx+y*p.axisy;
        Vec world = add(p.position, rotate(p.rotation, Vec{x,y,0.5*p.bend*d*d}));
        double denom = focal_ + world.z;
        if (!finite(world) || !std::isfinite(denom) || denom <= 1e-6*focal_) return false;
        double sx = viewx_ + (world.x-viewx_)*focal_/denom, sy = viewy_ + (world.y-viewy_)*focal_/denom;
        if (!std::isfinite(sx) || !std::isfinite(sy)) return false;
        loX = std::min(loX,sx); loY = std::min(loY,sy); hiX = std::max(hiX,sx); hiY = std::max(hiY,sy);
    }
    bounds = {loX,loY,hiX-loX,hiY-loY};
    return std::isfinite(bounds.w) && std::isfinite(bounds.h);
}

double ClawModel::alpha() const { return 1-smooth(duration_-std::min(0.35,0.25*duration_), duration_, time_); }
float ClawModel::progress() const { return started_ ? static_cast<float>(clamp(time_/duration_,0,1)) : 0; }
bool ClawModel::complete() const {
    if (!started_) return false;
    if (time_ >= duration_) return true;
    if (time_ <= done_) return false;
    for (int i = 0; i < pieceCount_; ++i) if (!pieces_[i].gone) return false;
    return true;
}

void ClawModel::advance(double dt) {
    if (!started_ || !std::isfinite(dt)) return;
    dt = clamp(dt,0,0.05);
    int steps = static_cast<int>(std::ceil(dt*240));
    if (!steps) return;
    double h = dt/steps, base = time_;
    for (int step = 0; step < steps; ++step) {
        double begin = base + step*h, end = base + (step+1)*h;
        for (int i = 0; i < pieceCount_; ++i) {
            Piece& p = pieces_[i];
            if (p.gone) continue;
            if (!p.samples) { if (end >= p.release+0.1*scale_) p.gone = true; continue; }
            if (end <= p.release) continue;
            double cursor = std::max(begin,p.release);
            double hangEnd = p.release+p.hang;
            if (!p.free && cursor < hangEnd) {
                double hHang = std::min(end,hangEnd)-cursor;
                double rx = p.cx-p.anchorx, ry = p.cy-p.anchory;
                double cs = std::cos(p.theta), sn = std::sin(p.theta);
                double x = cs*rx-sn*ry;
                p.thetaDot += (params_.gravity*x/(rx*rx+ry*ry+p.izz)-0.8*p.thetaDot)*hHang;
                p.theta += p.thetaDot*hHang;
                cs = std::cos(p.theta); sn = std::sin(p.theta);
                p.position = {p.anchorx+cs*rx-sn*ry,p.anchory+sn*rx+cs*ry,0};
                p.rotation = {0,0,std::sin(p.theta*0.5),std::cos(p.theta*0.5)};
                cursor += hHang;
            }
            if (!p.free && cursor >= hangEnd) {
                p.free = true;
                p.velocity = p.fling;
                p.kick.z += p.hang > 0 ? p.thetaDot : 0;
                if (p.hang > 0) p.velocity = add(p.velocity, Vec{-p.thetaDot*(p.position.y-p.anchory),p.thetaDot*(p.position.x-p.anchorx),0});
            }
            double hf = end-cursor;
            if (p.free && hf > 0) {
                Vec n = rotate(p.rotation, Vec{0,0,1});
                double vn = dot(p.velocity,n);
                Vec fn = mul(n,-p.kn*std::abs(vn)*vn), vt = sub(p.velocity,mul(n,vn));
                Vec acceleration = add(Vec{0,params_.gravity,0},add(fn,mul(vt,-p.kt*norm(vt))));
                double e = p.position.z-clamp(p.position.z,-0.2*focal_,0.2*focal_);
                acceleration.z += -30*e-(e != 0 ? 2*p.velocity.z : 0);
                Vec rcp = mul(vt,p.cp*p.length/std::max(norm(p.velocity),1.0));
                Vec torque = cross(rcp,fn);
                Quat inv{-p.rotation.x,-p.rotation.y,-p.rotation.z,p.rotation.w};
                Vec omegaBody = rotate(inv,p.kick);
                Vec iwBody{p.ixx*omegaBody.x+p.ixy*omegaBody.y,p.ixy*omegaBody.x+p.iyy*omegaBody.y,p.izz*omegaBody.z};
                Vec rhs = rotate(inv,sub(torque,cross(p.kick,rotate(p.rotation,iwBody))));
                double det = p.ixx*p.iyy-p.ixy*p.ixy;
                if (!(det > 0) || !(p.izz > 0) || !std::isfinite(det)) { p.gone = true; continue; }
                Vec ab{(p.iyy*rhs.x-p.ixy*rhs.y)/det,(p.ixx*rhs.y-p.ixy*rhs.x)/det,rhs.z/p.izz};
                Vec angular = sub(rotate(p.rotation,ab),mul(p.kick,0.3*params_.air+0.02*params_.air*norm(p.kick)));
                p.velocity = add(p.velocity,mul(acceleration,hf)); p.position = add(p.position,mul(p.velocity,hf));
                p.kick = add(p.kick,mul(angular,hf));
                double speed = norm(p.kick); if (speed > 30) p.kick = mul(p.kick,30/speed);
                Quat q = p.rotation; Vec w = p.kick;
                p.rotation.x += 0.5*hf*(w.x*q.w+w.y*q.z-w.z*q.y);
                p.rotation.y += 0.5*hf*(-w.x*q.z+w.y*q.w+w.z*q.x);
                p.rotation.z += 0.5*hf*(w.x*q.y-w.y*q.x+w.z*q.w);
                p.rotation.w += 0.5*hf*(-w.x*q.x-w.y*q.y-w.z*q.z);
                double qn = std::sqrt(p.rotation.x*p.rotation.x+p.rotation.y*p.rotation.y+p.rotation.z*p.rotation.z+p.rotation.w*p.rotation.w);
                if (!(qn > 0) || !std::isfinite(qn)) { p.gone = true; continue; }
                p.rotation.x /= qn; p.rotation.y /= qn; p.rotation.z /= qn; p.rotation.w /= qn;
                double target = -(vn > 0 ? 1 : vn < 0 ? -1 : 0)*params_.curl*std::min(1.0,p.kn*vn*vn/std::max(params_.gravity,100.0))*1.5/p.length;
                p.bend += (target-p.bend)*std::min(1.0,6*hf);
            }
            if (!finite(p.position) || !finite(p.velocity) || !finite(p.kick) || !std::isfinite(p.theta) || !std::isfinite(p.thetaDot) || !std::isfinite(p.bend)) { p.gone = true; continue; }
            if (p.free) {
                Box b;
                if (!projectedBounds(p,b) || b.x+b.w < screen_.x || b.y+b.h < screen_.y || b.x > screen_.x+screen_.w || b.y > screen_.y+screen_.h) p.gone = true;
            }
        }
    }
    time_ = base+dt;
    if (alpha() <= 0) for (int i = 0; i < pieceCount_; ++i) pieces_[i].gone = true;
}

void ClawModel::emit(Emission& out) const {
    out.count = 0;
    out.cuts.fill(0);
    if (!started_) { out.bounds = {}; return; }
    auto& c = out.cuts;
    c[0] = static_cast<float>(swipeCount_); c[1] = static_cast<float>(talonCount_); c[2] = static_cast<float>(time_); c[3] = static_cast<float>(salt_);
    c[4] = static_cast<float>(viewx_); c[5] = static_cast<float>(viewy_); c[6] = static_cast<float>(focal_);
    for (int s = 0; s < swipeCount_; ++s) {
        const Swipe& sw = swipes_[s];
        c[8+4*s] = static_cast<float>(sw.cx); c[9+4*s] = static_cast<float>(sw.cy); c[10+4*s] = static_cast<float>(sw.dx); c[11+4*s] = static_cast<float>(sw.dy);
        c[20+4*s] = static_cast<float>(sw.curvature); c[21+4*s] = static_cast<float>(sw.fan); c[22+4*s] = static_cast<float>(sw.half);
        c[32+4*s] = static_cast<float>(sw.start); c[33+4*s] = static_cast<float>(sw.duration);
        for (int k = 0; k < talonCount_; ++k) {
            c[44+4*s+k] = static_cast<float>(sw.offset[k]); c[56+4*s+k] = static_cast<float>(sw.entry[k]);
            c[68+4*s+k] = static_cast<float>(sw.exit[k]); c[80+4*s+k] = static_cast<float>(sw.width[k]);
        }
    }
    double a = alpha(); bool rest = false;
    int order[128], count = 0;
    for (int id = 0; id < pieceCount_; ++id) {
        const Piece& p = pieces_[id];
        double ra = time_ < p.release ? a : (!p.samples && !p.gone ? a*(1-smooth(p.release,p.release+0.1*scale_,time_)) : 0);
        c[92+id] = static_cast<float>(ra); rest = rest || ra > 0;
        if (p.samples && !p.gone && time_ >= p.release) {
            int j = count;
            while (j > 0 && (pieces_[order[j-1]].position.z < p.position.z || (pieces_[order[j-1]].position.z == p.position.z && order[j-1] > id))) { order[j] = order[j-1]; --j; }
            order[j] = id; ++count;
        }
    }
    double lx = rest ? 0 : std::numeric_limits<double>::infinity(), ly = rest ? 0 : std::numeric_limits<double>::infinity();
    double hx = rest ? width_ : -std::numeric_limits<double>::infinity(), hy = rest ? height_ : -std::numeric_limits<double>::infinity();
    for (int j = 0; j < count; ++j) {
        int id = order[j]; const Piece& p = pieces_[id]; Box b;
        if (!projectedBounds(p,b)) continue;
        double radius = 0.5*std::hypot(p.maxx-p.minx,p.maxy-p.miny);
        double extra = 6+0.5*std::abs(p.bend)*radius*radius;
        if (!std::isfinite(extra)) continue;
        lx = std::min(lx,b.x-extra); ly = std::min(ly,b.y-extra); hx = std::max(hx,b.x+b.w+extra); hy = std::max(hy,b.y+b.h+extra);
        double moving = smooth(0,1,norm(sub(p.position,Vec{p.cx,p.cy,0})) + 2*std::acos(std::min(1.0,std::abs(p.rotation.w)))*radius + 0.5*std::abs(p.bend)*radius*radius);
        float* dst = out.shreds.data()+20*out.count++;
        double values[20] = {p.minx,p.miny,p.maxx,p.maxy,p.cx,p.cy,static_cast<double>(id),moving,p.position.x,p.position.y,p.position.z,a,p.rotation.x,p.rotation.y,p.rotation.z,p.rotation.w,p.bend,p.axisx,p.axisy,0};
        for (int k = 0; k < 20; ++k) dst[k] = static_cast<float>(values[k]);
    }
    lx = std::max(lx,screen_.x); ly = std::max(ly,screen_.y); hx = std::min(hx,screen_.x+screen_.w); hy = std::min(hy,screen_.y+screen_.h);
    if (!(hx > lx && hy > ly) || !std::isfinite(lx) || !std::isfinite(ly) || !std::isfinite(hx) || !std::isfinite(hy)) { out.bounds = {screen_.x,screen_.y,1,1}; out.count = 0; }
    else out.bounds = {lx,ly,hx-lx,hy-ly};
}
}
