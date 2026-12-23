#pragma once

#include <array>
#include <cstdint>

namespace claw {

struct Box { double x = 0, y = 0, w = 0, h = 0; };
struct ClawParams {
    double air = 1, curl = 0.5, fling = 1, gash_width = 10, gravity = 3000, hang = 0.5, spin = 1;
    int swipes = 0, talons = 3;
};
struct Emission {
    std::array<float, 220> cuts{};
    std::array<float, 128 * 20> shreds{};
    unsigned count = 0;
    Box bounds{};
};

class ClawModel {
public:
    bool start(Box capture, Box screen, double duration, const ClawParams& params, uint64_t seed);
    void advance(double dt);
    bool complete() const;
    void emit(Emission& out) const;
    float progress() const;

private:
    struct Vec { double x = 0, y = 0, z = 0; };
    struct Quat { double x = 0, y = 0, z = 0, w = 1; };
    struct Swipe {
        double cx = 0, cy = 0, dx = 0, dy = 0, curvature = 0, fan = 0, half = 0, start = 0, duration = 0;
        double offset[4]{}, entry[4]{}, exit[4]{}, width[4]{};
    };
    struct Piece {
        unsigned samples = 0;
        double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0, topSum = 0;
        unsigned topCount = 0;
        double minx = 0, miny = 0, maxx = 0, maxy = 0;
        double cx = 0, cy = 0, anchorx = 0, anchory = 0, length = 0;
        double ixx = 0, iyy = 0, ixy = 0, izz = 0, axisx = 1, axisy = 0;
        double release = 0, hang = 0, theta = 0, thetaDot = 0;
        double kn = 0, kt = 0, cp = 0, bend = 0;
        Vec position{}, velocity{}, kick{}, fling{};
        Quat rotation{};
        bool free = false, gone = false;
    };
    static Vec rotate(Quat q, Vec v);
    bool projectedBounds(const Piece& piece, Box& bounds) const;
    double alpha() const;
    Box screen_{};
    ClawParams params_{};
    Swipe swipes_[3]{};
    Piece pieces_[128]{};
    double width_ = 0, height_ = 0, duration_ = 0, scale_ = 0, time_ = 0, done_ = 0;
    double viewx_ = 0, viewy_ = 0, focal_ = 0, salt_ = 0;
    int swipeCount_ = 0, talonCount_ = 0, pieceCount_ = 0;
    bool started_ = false;
};

}
