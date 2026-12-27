#include "quest/strip_hands.hpp"

#include <algorithm>
#include <cmath>

namespace quest {
namespace {

using pointer::rotate;

V3 plus(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 minus(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 times(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float length(V3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
Q back(Q q) { return {-q.x, -q.y, -q.z, q.w}; }
Q both(Q h, Q f) {   // f, then h
    return {h.w * f.x + h.x * f.w + h.y * f.z - h.z * f.y, h.w * f.y - h.x * f.z + h.y * f.w + h.z * f.x,
            h.w * f.z + h.x * f.y - h.y * f.x + h.z * f.w, h.w * f.w - h.x * f.x - h.y * f.y - h.z * f.z};
}
// How far something smoothed over `s` seconds goes in `dt` ns.
float step(int64_t dt, float s) { return 1 - std::exp(-float(dt) * 1e-9f / s); }

// Raised and held out: hands on a radio's sticks point and pinch too, but low.
constexpr float kBelowEyes = 0.45f, kReach = 0.20f;   // m; hands that pointed were up to 0.39 under
constexpr int64_t kShownAfter = 700'000'000, kZoneKept = 150'000'000;   // ns
// A slider's value where the hand has it: in steps of 5, and it catches at 0 (short of 5, or one at 5 falls to 0 when taken).
int slider_at(float v) { return std::fabs(v) < 4 ? 0 : int(std::lround(std::clamp(v, -100.f, 100.f) / 5)) * 5; }
constexpr float kDimTurn = 0.35f;   // the hand's way to the side, seen from the head, for the whole opacity, or a slider from 0 to its end: 20 degrees

struct Raised { bool up, points; };   // points: up, and its palm not toward the eyes (that is the menu's, or Horizon's own)
Raised raised(Pose palm, V3 eye) {
    const V3 v = minus(palm.p, eye);
    const float r = length(v);
    const V3 n = rotate(palm.q, {0, -1, 0});
    const bool up = -v.y < kBelowEyes && r > kReach;
    return {up, up && -(n.x * v.x + n.y * v.y + n.z * v.z) <= pointer::MenuGesture::kFacingCos * r};
}

// The hand points at the picture or just around it: the strip shows.
struct Half { float w, h; };   // of the picture, the sheet's units
Half half(const StripIn& in) {
    const Quads q = quads(kScreenDeg, 879, in.wide);
    return {q.pic_w / 2, q.pic_h / 2};
}
bool near_screen(Aim a, const StripIn& in) {
    const auto [half_w, half_h] = half(in);
    const float strip_y = in.y;
    return a.on && std::fabs(a.x - 720) < half_w + 60 && a.y > std::min(540 - half_h - 60, strip_y - 90) &&
           a.y < std::max(540 + half_h + 60, strip_y + 90);
}
// The sliders' rows and the ratio's, from the top: on the picture, by the strip's side of it (QuestStrip.kt's sliderY).
float slider_y(float strip_y, int i) { return (strip_y > 540 ? 536 : 382) + 54.f * float(i); }
struct At { float x, y; };
At corner_at(int i, const StripIn& in) {   // kCorner + i
    const Half h = half(in);
    return {720 + (i & 1 ? h.w : -h.w), 540 + (i & 2 ? h.h : -h.h)};
}
// How near a corner counts: more on a picture that looks small, where the ray trembles over more of it.
float corner_reach(const Placement& p, V3 eye) { return std::clamp(30 * length(minus(p.pos(), eye)) / (kScreenM * p.size), 30.f, 60.f); }
Zone zone_at(Aim a, const StripIn& in, bool sliders, float reach) {
    if (!a.on) return kNowhere;
    if (sliders && a.x > 490 && a.x < 950) for (int i = 0; i < 4; ++i)
        if (std::fabs(a.y - slider_y(in.y, i)) < 27) {
            if (i < 3) return Zone(kSlider + i);
            return (a.x < 630 ? in.wide : a.x > 782) ? kWide : kNarrow;   // (its name: as it is)
        }
    if (in.hud.r > in.hud.l && a.x > in.hud.l - 8 && a.x < in.hud.r + 8 && a.y > in.hud.t - 8 && a.y < in.hud.b + 8) return kHud;
    const bool on_strip = std::fabs(a.y - in.y) <= 38;   // it is 32 high; some to spare
    if (in.video && on_strip && a.x > 484 && a.x <= 530) return kRecord;   // (before the corners: a small picture's reaches over half of it)
    if (in.video) for (int i = 0; i < 4; ++i)
        if (const At c = corner_at(i, in); std::fabs(a.x - c.x) < reach && std::fabs(a.y - c.y) < reach) return Zone(kCorner + i);
    if (!on_strip) return kNowhere;
    if (a.x > 530 && a.x <= 584) return in.video ? kPicture : kNowhere;
    if (a.x > 584 && a.x < 640) return in.room ? kOpacity : kNowhere;
    if (a.x >= 640 && a.x <= 800) return kHandle;
    if (a.x > 800 && a.x < 856) return kFollow;
    return a.x >= 856 && a.x < 912 ? kRecentre : kNowhere;
}
bool on_video(Aim a, const StripIn& in) {
    const Half h = half(in);
    return in.video && a.on && std::fabs(a.x - 720) < h.w && std::fabs(a.y - 540) < h.h;
}
// The side of the picture a point is toward: it stays `was` in the picture's middle and about the corners.
Zone side_at(float x, float y, Zone was, const StripIn& in) {
    const Half h = half(in);
    const float u = (x - 720) / h.w, v = (y - 540) / h.h;
    if (std::max(std::fabs(u), std::fabs(v)) < 0.35f) return was;
    const bool beside = std::fabs(u) > std::fabs(v) * (was == kHudLeft || was == kHudRight ? 0.87f : 1.15f);
    return beside ? (u < 0 ? kHudLeft : kHudRight) : (v < 0 ? kHudTop : kHudBottom);
}

}  // namespace

void StripHands::drop() {
    if (held_by_ >= 0 && (took_ == kHandle || on_corner(took_))) left_ = true;
    held_by_ = -1;
}

StripOut StripHands::update(const HandIn hands[2], const Pose* known, Hang& hang, const StripIn& in, int64_t t) {
    const Pose head = known ? *known : Pose{};
    const auto sheet_w = [&] { return quads(kScreenDeg, kScreenM * hang.place().size).ov_w; };
    const int64_t dt = t - t_;
    t_ = t;
    StripOut out;
    if (!in.video) {   // the status card is up
        sliders_ = false;
        if (on_slider(took_) || on_corner(took_)) drop();
    }
    int pointer = -1;   // the hand whose line ends on the screen
    const auto point = [&](Aim a) {
        const float k = dotted_ ? step(dt, 0.04f) : 1;
        dot_x_ += k * (std::clamp(a.x, 0.f, 1440.f) - dot_x_);
        dot_y_ += k * (std::clamp(a.y, 0.f, 1080.f) - dot_y_);
    };
    for (int i = 1; i >= 0; --i) {   // the right hand has the first claim
        const HandIn& h = hands[i];
        Hand& s = hand_[i];
        Pointing& p = pointing_[i] = {};
        if (!known || !h.hand.valid) {
            s = {};
            if (held_by_ == i) drop();
            continue;
        }
        // a picture that goes with the head is moved as the eyes see the hand, one in the room as the room does
        const bool with_head = hang.with_head();
        const auto here = [&](V3 v) { return with_head ? rotate(back(head.q), minus(v, head.p)) : v; };
        const Pose eye = with_head ? Pose{} : head;

        const Raised up = raised(h.hand.palm, head.p);
        const bool points = h.ray && up.points;
        p = {up.up || held_by_ == i, h.ray && (points || held_by_ == i), false, h.from, plus(h.from, times(h.dir, 0.6f)), {}};
        const Pose sheet{hang.place().facing(), hang.place().pos()};
        const Aim aim = points || (held_by_ == i && h.ray) ? aim_at(sheet, sheet_w(), here(h.from), with_head ? rotate(back(head.q), h.dir) : h.dir) : Aim{};
        const Zone now = zone_at(aim, in, sliders_, corner_reach(hang.place(), eye.p));
        if (now != kNowhere) s.last = now, s.last_t = t;
        const Zone zone = t - s.last_t > kZoneKept ? now : s.last;   // the ray swings as the fingers close

        const V3 palm = here(h.hand.palm.p);
        using Pinch = pointer::MenuGesture;
        s.pinched = length(minus(h.hand.thumb_tip, h.hand.index_tip)) < (s.pinched ? Pinch::kPinchOut : Pinch::kPinchIn);
        if (!s.pinched) {
            s.seen_open = true;
            if (held_by_ == i) {
                if (took_ == kHud) out.hud = side_ - kHudLeft;
                drop();
            }
        } else if (s.seen_open) {   // it closes now: judged once
            s.seen_open = false;
            // a pinch on the video or on their button opens the sliders or closes them, one anywhere else closes them
            if (held_by_ < 0 && up.points && !on_slider(zone) && zone != kNarrow && zone != kWide) sliders_ = !sliders_ && (zone == kPicture || (zone == kNowhere && on_video(aim, in)));
            if (held_by_ < 0) switch (zone) {
                case kHandle:
                    held_by_ = i;
                    took_ = zone;
                    palm_ = palm;   // the palm: the fingertips move when the pinch opens
                    if (!with_head) hang.put(placed_from(hang.place().pos(), head, hang.place().size));
                    drag_.start(palm_, hang.place(), i == 1, double(t) * 1e-9);
                    break;
                case kCorner: case kCorner2: case kCorner3: case kCorner4: {
                    held_by_ = i;
                    took_ = zone;
                    palm_ = palm;
                    const int n = zone - kCorner;   // as it is seen from here, while it hangs as it did
                    resize_.start(palm_, placed_from(hang.place().pos(), eye, hang.place().size), n & 1, !(n & 2), in.wide);
                    break;
                }
                case kOpacity:
                    held_by_ = i;
                    took_ = zone;
                    palm_ = palm;
                    dim_yaw_ = sphere(minus(palm, eye.p)).yaw;
                    dim_from_ = in.opacity;
                    dim_at_ = int(std::lround(dim_from_ * 20)) * 5;
                    break;
                case kSlider: case kSlider2: case kSlider3:
                    held_by_ = i;
                    took_ = zone;
                    palm_ = palm;
                    dim_yaw_ = sphere(minus(palm, eye.p)).yaw;
                    dim_at_ = in.look[zone - kSlider];
                    dim_from_ = float(dim_at_);
                    break;
                case kNarrow: case kWide:
                    if ((zone == kWide) != in.wide) out.wide = zone == kWide;
                    break;
                case kRecord: out.record = true; break;
                case kHud:
                    held_by_ = i;
                    took_ = zone;
                    side_ = side_at((in.hud.l + in.hud.r) / 2, (in.hud.t + in.hud.b) / 2, kHudTop, in);
                    break;
                case kFollow: hang.toggle(head); out.moved = true; break;
                case kRecentre: hang.recentre(head); out.moved = true; break;
                default: break;
            }
        }
        if (held_by_ == i) {
            palm_ = plus(palm_, times(minus(palm, palm_), step(dt, 0.05f)));   // the joints' jitter
            if (took_ == kHud) {
                if (in.hud.r <= in.hud.l) drop();   // it went: the status card is up
                else if (aim.on) side_ = side_at(aim.x, aim.y, side_, in), point(aim);
            } else if (took_ == kOpacity) {
                const float to = dim_from_ + std::remainder(dim_yaw_ - sphere(minus(palm_, eye.p)).yaw, 6.2831853f) / kDimTurn;
                const int pct = int(std::lround(std::clamp(to, 0.f, 1.f) * 20)) * 5;
                if (pct != dim_at_) dim_at_ = out.opacity = pct;
            } else if (on_slider(took_)) {
                const int to = slider_at(dim_from_ + 100 * std::remainder(dim_yaw_ - sphere(minus(palm_, eye.p)).yaw, 6.2831853f) / kDimTurn);
                if (to != dim_at_) dim_at_ = out.look_to = to, out.look = took_ - kSlider;
            } else if (on_corner(took_)) {
                Placement place = hang.place();
                place.size = resize_.move(palm_, eye.p);
                hang.put(place);
            } else {
                Placement place = drag_.move(palm_, eye, with_head, double(t) * 1e-9);
                place.eye_yaw = head_yaw(eye.q);
                hang.put(place);
            }
        } else if (held_by_ < 0 && pointer < 0 && (now == kHud || near_screen(aim, in))) {
            pointer = i;
            out.zone = now;
            point(aim);
        }
    }
    if (held_by_ >= 0) {   // the line holds on to what the pinch took
        pointer = held_by_;
        out.zone = took_ == kHud ? side_ : took_ == kOpacity ? kDimming : on_slider(took_) ? Zone(took_ - kSlider + kSliding) :
                   on_corner(took_) ? Zone(took_ - kCorner + kSizing) : kDragging;
        if (on_slider(took_)) dot_x_ = 750 + 1.1f * float(dim_at_), dot_y_ = slider_y(in.y, took_ - kSlider);   // on its knob
        else if (on_corner(took_)) dot_x_ = corner_at(took_ - kCorner, in).x, dot_y_ = corner_at(took_ - kCorner, in).y;
        else if (took_ != kHud) dot_x_ = took_ == kOpacity ? 608 : 720, dot_y_ = in.y;
        else out.x = dot_x_, out.y = dot_y_;
    }
    dotted_ = pointer >= 0;
    if (dotted_) {
        shown_until_ = t + kShownAfter;
        const Pose at{hang.place().facing(), hang.place().pos()};
        const float m = sheet_w() / 1440;
        const V3 to = plus(at.p, rotate(at.q, {(dot_x_ - 720) * m, (540 - dot_y_) * m, 0}));
        Pointing& p = pointing_[pointer];
        p.dot = true;
        p.to = hang.with_head() ? plus(head.p, rotate(head.q, to)) : to;
        p.screen = hang.with_head() ? both(head.q, at.q) : at.q;
    }
    out.shown = t < shown_until_;
    out.sliders = sliders_;
    out.moved = out.moved || left_;
    left_ = false;
    return out;
}

}  // namespace quest
