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
    float size = 1;      // times view_size.hpp's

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
inline Placement placed_from(V3 pos, Pose head, float size = 1) {
    const Sphere s = sphere({pos.x - head.p.x, pos.y - head.p.y, pos.z - head.p.z});
    return {head.p, s.yaw, s.pitch, s.r, head_yaw(head.q), size};
}

// The runtime's line points some 50 degrees over where the hand is seen, so what is low was hard to reach: turned down
// by this it felt right (one user, Quest 3S, 2026-12-25; the hand is 2 to 4 cm higher for the same spot).
constexpr float kLineDown = 0.1745f;   // 10 degrees

// A direction turned this far toward the floor, the same way round.
inline V3 tilted_down(V3 dir, float by) {
    const Sphere s = sphere(dir);
    return Placement{{}, s.yaw, std::max(s.pitch - by, -1.55f), s.r}.pos();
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

inline Sphere from(V3 v, V3 eye) { return sphere({v.x - eye.x, v.y - eye.y, v.z - eye.z}); }

// One pinched hand. Along the line an arm goes when it is stretched out or pulled in the picture goes farther or nearer,
// across it the picture goes with the hand; what is nearly one of the two is only that. The line is the arm's, not the
// one from the eye to the hand: from there a hand stretched straight ahead also rises, and took the picture up with it.
class Drag {
  public:
    static constexpr float kPush = 3;   // ln of the distance for each metre of the hand: 23 cm doubles it
    static constexpr float kLineYaw = 0.1745f, kLinePitch = -0.314f;   // 10 degrees outward, 18 down (122 strokes of one user, 2026-12-25)
    static constexpr float kLooksUp = 0.35f;   // 20 degrees: looking up by more, as when lying back, the line goes up too. A guess, not tried

    void start(V3 hand, const Placement& p, bool right, double now) {
        was_ = {hand.x - p.eye.x, hand.y - p.eye.y, hand.z - p.eye.z};
        way_ = {};
        t_ = now;
        right_ = right;
        place_ = p;
        near_ = std::min(nearest(p.size), p.dist);   // it may start outside the limits: walked up to, or away from, since it was hung
        far_ = std::max(farthest(p.size), p.dist);
    }

    // `eye`: the head now; `follow`: the picture goes with the head, and only so far off straight ahead
    Placement move(V3 hand, Pose eye, bool follow, double now) {
        const auto dot = [](V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
        const auto ease = [](float v, float from, float to) { const float k = std::clamp((v - from) / (to - from), 0.f, 1.f); return k * k * (3 - 2 * k); };
        const V3 v{hand.x - eye.p.x, hand.y - eye.p.y, hand.z - eye.p.z}, step{v.x - was_.x, v.y - was_.y, v.z - was_.z};
        const Sphere look = sphere(pointer::rotate(eye.q, {0, 0, -1}));
        const float yaw = look.yaw + (right_ ? -kLineYaw : kLineYaw), pitch = kLinePitch + std::max(look.pitch - kLooksUp, 0.f);
        const V3 out = Placement{{}, yaw, pitch}.pos(), up = Placement{{}, yaw, pitch + 1.5708f}.pos();
        const float keep = std::exp(-float(now - t_) / 0.1f);   // the way of the last 0.1 s
        way_ = {way_.x * keep + step.x, way_.y * keep + step.y, way_.z * keep + step.z};
        const float share = std::fabs(dot(way_, out)) / std::max(std::hypot(way_.x, way_.y, way_.z), 1e-6f);
        const float turn = 1 - ease(share, 0.8f, 0.95f);
        // Its way round the wearer is taken by itself: who turns about has the picture stay with the hand, wherever it is held.
        const float level = std::max(std::hypot(v.x, v.z), 1e-3f);
        const V3 side{v.z / level, 0, -v.x / level};
        const float round = dot(step, side);
        const V3 rest{step.x - round * side.x, step.y, step.z - round * side.z};
        place_.eye = eye.p;
        place_.dist = std::clamp(place_.dist * std::exp(kPush * ease(share, 0.6f, 0.9f) * dot(step, out)), near_, far_);
        place_.yaw += turn * round / std::max(level, 0.3f);
        place_.pitch += turn * dot(rest, up) / std::max(sphere(v).r, 0.3f);
        was_ = v;
        t_ = now;
        Placement p = place_;   // (place_ keeps what the hand went past the limit: the picture stays under the hand)
        const float limit = follow ? kOffAhead : kUpDown;
        p.pitch = std::clamp(p.pitch, -limit, limit);
        if (follow) p.yaw = std::clamp(p.yaw, -limit, limit);
        return p;
    }

  private:
    V3 was_, way_;   // from the eye: the hand at the last move, and its way lately
    double t_ = 0;
    Placement place_;
    float near_ = 0, far_ = 0;
    bool right_ = true;
};

// One pinched hand on a corner: the corner goes with the hand as the eye sees it, the middle stays.
class Resize {
  public:
    // p: as seen from the eye now. right, top: which corner. wide: the picture is 16:9.
    void start(V3 hand, const Placement& p, bool right, bool top, bool wide) {
        const Quads q = quads(kScreenDeg, kScreenM * p.size, wide);
        hand0_ = from(hand, p.eye);
        place0_ = p;
        x_ = right ? q.pic_w / 2 : -q.pic_w / 2;
        y_ = top ? q.pic_h / 2 : -q.pic_h / 2;
    }

    // The size it has now.
    float move(V3 hand, V3 eye) const {
        const Sphere h = from(hand, eye);
        const Placement& p = place0_;
        // the hand's way in the picture's plane, along the line from the middle to the corner
        const float right = -p.dist * std::remainder(h.yaw - hand0_.yaw, 6.2831853f), up = p.dist * (h.pitch - hand0_.pitch);
        const float to = p.size * (1 + (right * x_ + up * y_) / (x_ * x_ + y_ * y_));
        // (it may start outside the limits, as in Drag)
        return std::clamp(to, std::min(std::max(kSmallest, p.dist / distance_for(kNarrowest)), p.size),
                          std::max(std::min(kBiggest, p.dist / distance_for(kWidest)), p.size));
    }

  private:
    Sphere hand0_;
    Placement place0_;
    float x_ = 1, y_ = 1;   // the corner from the middle, m
};

// What is saved of a place: the angles off where the head faces, the distance and the size.
struct Spot { float yaw = 0, pitch = 0, dist = kScreenM, size = 1; };
struct Spots { bool follow = true; Spot head, room; };   // one for each mode

// A saved spot brought inside the limits.
inline Spot usable(Spot s, bool follow) {
    const auto in = [](float v, float low, float high, float otherwise) { return std::isfinite(v) ? std::clamp(v, low, high) : otherwise; };
    const float limit = follow ? kOffAhead : kUpDown;
    if (!follow) s.yaw = std::remainder(s.yaw, 6.2831853f);
    const float size = in(s.size, kSmallest, kBiggest, 1);
    return {in(s.yaw, follow ? -limit : -3.1415927f, follow ? limit : 3.1415927f, 0), in(s.pitch, -limit, limit, 0),
            in(s.dist, nearest(size), farthest(size), std::clamp(kScreenM, nearest(size), farthest(size))), size};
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
        room_ = {head.p, room_.yaw - room_.eye_yaw + yaw, room_.pitch, room_.dist, yaw, room_.size};
        hung_ = true;
    }
    void toggle(Pose head) {   // either way: where it is seen now
        if (follow_) {
            const V3 p = pointer::rotate(head.q, head_.pos());
            room_ = placed_from({head.p.x + p.x, head.p.y + p.y, head.p.z + p.z}, head, head_.size);
            room_.pitch = std::clamp(room_.pitch, -kUpDown, kUpDown);
            hung_ = true;
        } else {
            const V3 p = room_.pos();
            const Q back{-head.q.x, -head.q.y, -head.q.z, head.q.w};
            head_ = placed_from(pointer::rotate(back, {p.x - head.p.x, p.y - head.p.y, p.z - head.p.z}), {}, room_.size);
            head_.yaw = std::clamp(head_.yaw, -kOffAhead, kOffAhead);   // it may be out of sight
            head_.pitch = std::clamp(head_.pitch, -kOffAhead, kOffAhead);
        }
        follow_ = !follow_;
    }
    void recentre(Pose head) {   // straight ahead, as far and as big as it was; in the room level
        const float yaw = head_yaw(head.q);
        if (follow_) head_ = placed({0, 0, head_.dist, head_.size});
        else room_ = {head.p, yaw, 0, room_.dist, yaw, room_.size};
    }
    // The headset moved the room's origin (level), to there in the old room: the picture stays where it is. Null: it did
    // not say where to, and the picture keeps its angles from it.
    void room_moved(const Pose* origin) {
        if (origin) {
            if (!hung_) return;
            const Q back{-origin->q.x, -origin->q.y, -origin->q.z, origin->q.w};
            const float yaw = head_yaw(origin->q);
            room_.eye = pointer::rotate(back, {room_.eye.x - origin->p.x, room_.eye.y - origin->p.y, room_.eye.z - origin->p.z});
            room_.yaw -= yaw;
            room_.eye_yaw -= yaw;
            return;
        }
        room_ = placed({room_.yaw - room_.eye_yaw, room_.pitch, room_.dist, room_.size});
    }
    void put(const Placement& p) { (follow_ ? head_ : room_) = p; }

    Spots spots() const { return {follow_, spot(head_, true), spot(room_, false)}; }

  private:
    static Placement placed(Spot s) { return {{}, s.yaw, s.pitch, s.dist, 0, s.size}; }
    static Spot spot(const Placement& p, bool follow) { return usable({p.yaw - p.eye_yaw, p.pitch, p.dist, p.size}, follow); }

    bool follow_, hung_ = false;   // hung_: room_ is a place in the room
    Placement head_, room_;
};

}  // namespace quest
