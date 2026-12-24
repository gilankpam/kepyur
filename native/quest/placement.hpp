#pragma once
// Where the Quest's picture hangs, with the head or in the room, and dragging it with a hand.
// Pure maths, no OpenXR (native/tests/quest_placement_test.cpp). Metres and radians, y up, -z ahead.
#include <algorithm>
#include <cmath>

#include "quest/menu_gesture.hpp"
#include "quest/view_size.hpp"

namespace quest {

using pointer::Pose;
using pointer::Q;
using pointer::V3;

struct Sphere { float yaw = 0, pitch = 0, r = 1; };   // seen from an eye: yaw to the left, pitch up

inline Sphere sphere(V3 v) {
    const float r = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (r < 1e-4f) return {};
    return {std::atan2(-v.x, -v.z), std::asin(std::clamp(v.y / r, -1.f, 1.f)), r};
}

// The picture on a sphere around the eye it was placed from, upright and facing that eye.
struct Placement {
    V3 eye;
    float yaw = 0, pitch = 0, dist = 1;
    float eye_yaw = 0;   // where the head faced then: a recentre keeps the angle to it

    V3 pos() const {
        const float c = std::cos(pitch);
        return {eye.x - dist * std::sin(yaw) * c, eye.y + dist * std::sin(pitch), eye.z - dist * std::cos(yaw) * c};
    }
    Q facing() const {   // about y by yaw, then about x by pitch
        const float cy = std::cos(yaw / 2), sy = std::sin(yaw / 2), cp = std::cos(pitch / 2), sp = std::sin(pitch / 2);
        return {cy * sp, sy * cp, -sy * sp, cy * cp};
    }
};

constexpr float kOffAhead = 0.5236f, kUpDown = 1.3963f;   // how far off the picture goes: 30 degrees with the head, 80 up or down in the room

inline float head_yaw(Q q) { return sphere(pointer::rotate(q, {0, 0, -1})).yaw; }

// The same picture, placed from the head as it is now.
inline Placement placed_from(V3 pos, Pose head) {
    const Sphere s = sphere({pos.x - head.p.x, pos.y - head.p.y, pos.z - head.p.z});
    return {head.p, s.yaw, s.pitch, s.r, head_yaw(head.q)};
}

// Where a ray meets the overlay sheet, in its units (1440 x 1080). on: it meets its plane, from its front.
struct Aim { bool on = false; float x = 0, y = 0; };

// The ray against the sheet, which hangs at `sheet` and is `w_m` wide.
inline Aim aim_at(Pose sheet, float w_m, V3 from, V3 dir) {
    const Q back{-sheet.q.x, -sheet.q.y, -sheet.q.z, sheet.q.w};
    const V3 o = pointer::rotate(back, {from.x - sheet.p.x, from.y - sheet.p.y, from.z - sheet.p.z}), d = pointer::rotate(back, dir);
    if (o.z <= 0 || d.z >= -1e-4f) return {};
    const float t = o.z / -d.z, k = 1440 / w_m;
    return {true, 720 + (o.x + t * d.x) * k, 540 - (o.y + t * d.y) * k};
}

// One pinched hand: its direction from the head turns the picture, its reach moves it nearer or farther.
class Drag {
  public:
    static constexpr float kReachDead = 0.18f;   // ln of the reach's change that is only the arm's swing
    static constexpr float kReachGain = 1.5f;

    void start(V3 hand, const Placement& p) { hand0_ = from(hand, p.eye); place0_ = p; }

    // `eye`: the head now; `follow`: the picture goes with the head, and only so far off straight ahead
    Placement move(V3 hand, V3 eye, bool follow) const {
        const Sphere h = from(hand, eye);
        Placement p = place0_;
        p.eye = eye;
        p.yaw += std::remainder(h.yaw - hand0_.yaw, 6.2831853f);
        p.pitch += h.pitch - hand0_.pitch;
        const float limit = follow ? kOffAhead : kUpDown;
        p.pitch = std::clamp(p.pitch, -limit, limit);
        if (follow) p.yaw = std::clamp(p.yaw, -limit, limit);
        const float l = std::log(std::max(h.r, 0.05f) / std::max(hand0_.r, 0.05f));
        const float past = std::copysign(std::max(std::fabs(l) - kReachDead, 0.f), l);
        if (past != 0)   // it may start outside the limits: walked up to, or away from, since it was hung
            p.dist = std::clamp(place0_.dist * std::exp(past * kReachGain), std::min(distance_for(kWidest), place0_.dist),
                                std::max(distance_for(kNarrowest), place0_.dist));
        return p;
    }

  private:
    static Sphere from(V3 v, V3 eye) { return sphere({v.x - eye.x, v.y - eye.y, v.z - eye.z}); }
    Sphere hand0_;
    Placement place0_;
};

// What is saved of a place: the angles off where the head faces, and the distance.
struct Spot { float yaw = 0, pitch = 0, dist = kScreenM; };
struct Spots { bool follow = true; Spot head, room; };   // one for each mode

// A saved spot brought inside the limits.
inline Spot usable(Spot s, bool follow) {
    const auto in = [](float v, float low, float high, float otherwise) { return std::isfinite(v) ? std::clamp(v, low, high) : otherwise; };
    const float limit = follow ? kOffAhead : kUpDown;
    if (!follow) s.yaw = std::remainder(s.yaw, 6.2831853f);
    return {in(s.yaw, follow ? -limit : -3.1415927f, follow ? limit : 3.1415927f, 0), in(s.pitch, -limit, limit, 0),
            in(s.dist, distance_for(kWidest), distance_for(kNarrowest), kScreenM)};
}

// Where the picture hangs in each mode.
class Hang {
  public:
    explicit Hang(Spots saved = {}) : follow_(saved.follow), head_(placed(usable(saved.head, true))), room_(placed(usable(saved.room, false))) {}

    // place() is seen from the eyes: it follows, or the head's place in the room is not known yet to hang it there.
    bool with_head() const { return follow_ || !hung_; }
    const Placement& place() const { return follow_ ? head_ : room_; }

    void see(Pose head) {   // each frame the head's place is known
        if (follow_ || hung_) return;
        const float yaw = head_yaw(head.q);
        room_ = {head.p, room_.yaw - room_.eye_yaw + yaw, room_.pitch, room_.dist, yaw};
        hung_ = true;
    }
    void toggle(Pose head) {   // into the room: where it is seen now
        if (follow_) {
            const V3 p = pointer::rotate(head.q, head_.pos());
            room_ = placed_from({head.p.x + p.x, head.p.y + p.y, head.p.z + p.z}, head);
            room_.pitch = std::clamp(room_.pitch, -kUpDown, kUpDown);
            hung_ = true;
        }
        follow_ = !follow_;
    }
    void recentre(Pose head) {   // straight ahead, as far as it was; in the room level
        const float yaw = head_yaw(head.q);
        if (follow_) head_ = placed({0, 0, head_.dist});
        else room_ = {head.p, yaw, 0, room_.dist, yaw};
    }
    void room_moved() {   // the headset made the head, level, the room's origin: the same angles from it
        room_ = placed({room_.yaw - room_.eye_yaw, room_.pitch, room_.dist});
    }
    void put(const Placement& p) { (follow_ ? head_ : room_) = p; }

    Spots spots() const { return {follow_, spot(head_, true), spot(room_, false)}; }

  private:
    static Placement placed(Spot s) { return {{}, s.yaw, s.pitch, s.dist, 0}; }
    static Spot spot(const Placement& p, bool follow) { return usable({p.yaw - p.eye_yaw, p.pitch, p.dist}, follow); }

    bool follow_, hung_ = false;   // hung_: room_ is a place in the room
    Placement head_, room_;
};

}  // namespace quest
