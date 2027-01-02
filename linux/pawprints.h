#pragma once
// Where the cat leaves pawprints. The shared controller reports them, except while it dashes after the pointer; and a
// dash only ends once the cat has caught up completely, so with a pointer that keeps moving the prints stayed away for
// good. Pawprints watches the feet itself and fills in as soon as the cat is close to the pointer again.

#include "../src/cat_controller.h"
#include <cmath>
#include <string_view>
#include <vector>

namespace catlinux {

class Pawprints {
public:
    using Print = cat::CatController::FootprintOut;

    // Once per frame, with what the controller just returned. dt in seconds.
    const std::vector<Print>& update(const cat::CatController::FrameOut& p, double dt) {
        out_.clear();
        sinceLast_ += dt;
        const double step = std::hypot(p.x - x_, (p.y - y_) / cat::CatController::DV);
        const double speed = dt > 0.0 ? step / (dt * p.scale) : 0.0;
        x_ = p.x; y_ = p.y;
        for (int i = 0; i < p.footprintCount; ++i) add(p.footprints[static_cast<size_t>(i)]);

        const std::string_view state = p.state;
        const bool moving = (state == "walk" || state == "run") && speed > kMinSpeed;
        const double yaw = p.pose.root.yaw, c = std::cos(yaw), s = std::sin(yaw);
        for (int i = 0; i < 4; ++i) {
            const auto& leg = p.pose.leg(i);
            const bool was = lifted_[i];
            if (leg.y > kLifted) lifted_[i] = true;
            else if (leg.y < kDown) lifted_[i] = false;
            if (!was || lifted_[i] || !moving || p.away > kSprint || sinceLast_ < kMinTime) continue;
            Print f;
            f.x = p.x + (p.pose.root.x + leg.x * c + leg.z * s) * p.scale;
            f.y = p.y + (p.pose.root.z - leg.x * s + leg.z * c) * p.scale * cat::CatController::DV;
            f.angle = std::atan2(s, -c * cat::CatController::DV);
            f.scale = p.scale;
            f.front = i < 2;
            if (std::hypot(f.x - lastX_, f.y - lastY_) >= kMinGap * p.scale) add(f);
        }
        return out_;
    }

private:
    // The spacing is the controller's own.
    static constexpr double kMinTime = 0.115, kMinGap = 24.0, kMinSpeed = 28.0;
    static constexpr double kLifted = 1.0, kDown = 0.35; // height of a foot
    static constexpr double kSprint = 110.0;             // this far behind the pointer, the cat really is sprinting

    void add(const Print& f) {
        out_.push_back(f);
        lastX_ = f.x; lastY_ = f.y;
        sinceLast_ = 0.0;
    }

    std::vector<Print> out_;
    bool lifted_[4] = {};
    double x_ = 0, y_ = 0, lastX_ = -1e9, lastY_ = -1e9, sinceLast_ = 0;
};

} // namespace catlinux
