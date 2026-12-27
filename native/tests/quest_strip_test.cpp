// What the hands do to the Quest's strip (quest/strip_hands.hpp): showing it, pointing, pinching, dragging.
#include <cassert>
#include <cmath>
#include <cstdio>
#include "quest/strip_hands.hpp"

using namespace quest;

static bool near(float a, float b) { return std::fabs(a - b) < 2e-3f; }
static bool same(V3 a, V3 b) { return near(a.x, b.x) && near(a.y, b.y) && near(a.z, b.z); }
static V3 add(V3 a, V3 b, float k = 1) { return {a.x + k * b.x, a.y + k * b.y, a.z + k * b.z}; }
static Q turned_left(float a) { return {0, std::sin(a / 2), 0, std::cos(a / 2)}; }

constexpr float kOpen = .06f, kShut = .01f;
constexpr V3 kRaised{.1f, -.25f, -.36f};   // from the head: 0.45 m out
constexpr Q kPalmDown{}, kPalmToEyes{-.8788f, 0, 0, .4772f};

struct Rig {
    Pose head{turned_left(.5f), {1, 1.5f, 2}};
    Hang hang;
    StripHands hands;
    StripIn in{775, true, .4f};
    int64_t t = 1'000'000'000;

    explicit Rig(Spots s = {}) : hang(s) { hang.see(head); }

    V3 in_room(V3 p) const { return add(head.p, pointer::rotate(head.q, p)); }
    V3 place() const { return hang.with_head() ? in_room(hang.place().pos()) : hang.place().pos(); }
    V3 unit(float x, float y) const {   // a unit of the sheet, in the room
        const float m = quads(kScreenDeg, kScreenM * hang.place().size).ov_w / 1440;
        const V3 p = add(hang.place().pos(), pointer::rotate(hang.place().facing(), {(x - 720) * m, (540 - y) * m, 0}));
        return hang.with_head() ? in_room(p) : p;
    }
    // A hand at `palm` from the head, pointing at a unit of the sheet, its thumb and index `gap` apart.
    HandIn at(float x, float y, float gap, V3 palm = kRaised, Q turn = kPalmDown) const {
        const V3 p = in_room(palm), d = add(unit(x, y), p, -1);
        return {{true, p, add(p, {0, gap, 0}), {turn, p}}, true, p, add({}, d, 1 / std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z))};
    }
    StripOut step(HandIn right, HandIn left = {}, int ms = 14) {
        t += int64_t(ms) * 1'000'000;
        const HandIn both[2] = {left, right};
        return hands.update(both, &head, hang, in, t);
    }
    void grab() { step(at(720, 775, kOpen)); step(at(720, 775, kShut)); }
};

static void shows_and_goes() {
    Rig r;
    assert(!r.step(r.at(720, 540, kOpen, {0, -.5f, -.2f})).shown);
    assert(r.step(r.at(720, 540, kOpen)).shown);
    const HandIn low = r.at(720, 540, kOpen, {0, -.5f, -.2f});
    assert(r.step(low, {}, 600).shown);
    assert(!r.step(low, {}, 200).shown);
    assert(!r.step(r.at(1300, 540, kOpen)).shown);   // off to the side
    assert(r.step({}, r.at(720, 540, kOpen)).shown);   // the left hand too
    puts("ok shows_and_goes");
}

static void low_or_facing_hands_do_nothing() {
    struct { V3 palm; Q turn; } hands[] = {{{0, -.5f, -.2f}, kPalmDown}, {{0, -.05f, -.14f}, kPalmDown}, {kRaised, kPalmToEyes}};
    for (auto& h : hands) {
        Rig r;
        r.step(r.at(720, 775, kOpen, h.palm, h.turn));
        const StripOut o = r.step(r.at(720, 775, kShut, h.palm, h.turn));
        assert(!r.hands.holding() && !o.shown && !o.moved && o.zone == kNowhere);
        assert(!r.step(r.at(832, 775, kOpen, h.palm, h.turn)).moved && !r.step(r.at(832, 775, kShut, h.palm, h.turn)).moved);
        assert(r.hang.with_head());
    }
    puts("ok low_or_facing_hands_do_nothing");
}

static void zones() {
    Rig r;
    struct { float x, y; Zone z; } at[] = {{608, 775, kOpacity}, {720, 775, kHandle}, {832, 775, kFollow}, {880, 775, kRecentre},
                                           {500, 775, kNowhere}, {958, 775, kNowhere}, {720, 735, kNowhere}, {720, 815, kNowhere}};
    for (auto& a : at) assert(r.step(r.at(a.x, a.y, kOpen)).zone == a.z);
    puts("ok zones");
}

static void drags_and_reports_once() {
    for (bool follow : {true, false}) {
        Rig r({follow, {}});
        const V3 before = r.place();
        const float ahead = r.hang.place().yaw;
        r.grab();
        assert(r.hands.holding() && same(r.place(), before));
        V3 palm = kRaised;
        for (int i = 0; i < 40; ++i) {
            palm.x = std::min(palm.x + .005f, .2f);
            const StripOut o = r.step(r.at(200, 200, kShut, palm));   // wherever the ray points
            assert(o.shown && o.zone == kDragging && !o.moved && o.opacity == -1);
        }
        assert(r.hang.place().yaw < ahead - .1f && near(r.hang.place().dist, 5));
        const V3 there = r.place();
        assert(r.step(r.at(200, 200, kOpen, palm)).moved && !r.hands.holding());
        assert(!r.step(r.at(200, 200, kOpen, palm)).moved && same(r.place(), there));
    }
    puts("ok drags_and_reports_once");
}

static void grabbed_from_elsewhere_in_the_room() {
    Rig r({false, {0, 0, 4}});
    r.head.p = {1.5f, 1.4f, 1.5f};   // walked since it was hung
    const V3 before = r.place();
    r.grab();
    r.step(r.at(720, 775, kShut));
    assert(r.hands.holding() && same(r.place(), before));
    puts("ok grabbed_from_elsewhere_in_the_room");
}

static void ray_swings_as_the_fingers_close() {
    Rig r;
    r.step(r.at(720, 775, kOpen));
    r.step(r.at(100, 100, .02f), {}, 100);
    r.step(r.at(100, 100, kShut));
    assert(r.hands.holding());
    Rig late;
    late.step(late.at(720, 775, kOpen));
    late.step(late.at(100, 100, kShut), {}, 200);
    assert(!late.hands.holding());
    puts("ok ray_swings_as_the_fingers_close");
}

static void one_hand_at_a_time() {
    Rig r;
    r.grab();
    r.step(r.at(720, 775, kShut), r.at(832, 775, kOpen, {-.1f, -.25f, -.36f}));
    const StripOut o = r.step(r.at(720, 775, kShut), r.at(832, 775, kShut, {-.1f, -.25f, -.36f}));
    assert(r.hang.with_head() && !o.moved && r.hands.holding());
    puts("ok one_hand_at_a_time");
}

static void comes_back_pinched() {
    Rig r;
    r.step(r.at(720, 775, kShut));
    r.step(r.at(720, 775, kShut));
    assert(!r.hands.holding());
    r.grab();
    assert(r.hands.holding());
    puts("ok comes_back_pinched");
}

static void lost_in_a_drag() {
    Rig r;
    r.grab();
    for (int i = 0; i < 20; ++i) r.step(r.at(720, 775, kShut, {.2f, -.25f, -.36f}));
    const V3 there = r.place();
    assert(r.step({}).moved && !r.hands.holding() && same(r.place(), there));
    assert(!r.step({}).moved);
    r.step(r.at(720, 775, kShut));
    assert(!r.hands.holding() && same(r.place(), there));
    r.grab();
    const HandIn both[2] = {{}, r.at(720, 775, kShut)};
    const V3 now = r.place();
    assert(r.hands.update(both, nullptr, r.hang, r.in, r.t += 14'000'000).moved);   // the head is lost
    assert(!r.hands.holding() && same(r.place(), now));
    puts("ok lost_in_a_drag");
}

static void room_moved_in_a_drag() {
    Rig r({false, {.3f, .1f, 4}});
    r.grab();
    for (int i = 0; i < 20; ++i) r.step(r.at(720, 775, kShut, {.2f, -.25f, -.36f}));
    r.hang.room_moved(nullptr);
    r.hands.drop();
    r.head = {};
    const V3 there = r.place();
    const HandIn still = r.at(720, 775, kShut, {.2f, -.25f, -.36f});
    assert(r.step(still).moved);   // where the drag had brought it is kept
    assert(!r.step(still).moved && !r.hands.holding() && same(r.place(), there));
    r.hands.drop();
    assert(!r.step(still).moved);   // nothing was held
    puts("ok room_moved_in_a_drag");
}

static void strip_moves_in_a_drag() {
    Rig r;
    r.grab();
    const V3 there = r.place();
    const HandIn still = r.at(720, 775, kShut);
    r.in.y = 813;
    for (int i = 0; i < 20; ++i) r.step(still);
    assert(r.hands.holding() && same(r.place(), there));
    puts("ok strip_moves_in_a_drag");
}

static void toggles_and_recentres() {
    Rig r({true, {.2f, -.1f, 4}});
    const V3 seen = r.place();
    r.step(r.at(832, 775, kOpen));
    assert(r.step(r.at(832, 775, kShut)).moved && !r.hang.with_head() && same(r.place(), seen));
    assert(!r.step(r.at(832, 775, kShut)).moved && !r.hang.with_head());   // held: once
    r.step(r.at(832, 775, kOpen));
    assert(r.step(r.at(832, 775, kShut)).moved && r.hang.with_head());
    r.step(r.at(880, 775, kOpen));
    assert(r.step(r.at(880, 775, kShut)).moved);
    assert(near(r.hang.place().yaw, 0) && near(r.hang.place().pitch, 0) && near(r.hang.place().dist, 4) && !r.hands.holding());
    puts("ok toggles_and_recentres");
}

static void opacity() {
    for (auto [degrees, pct] : {std::pair{-10.f, 90}, std::pair{25.f, 0}}) {
        Rig r;
        const V3 there = r.place();
        r.step(r.at(608, 775, kOpen));
        assert(r.step(r.at(608, 775, kShut)).opacity == -1 && r.hands.holding());
        const V3 palm = pointer::rotate(turned_left(degrees / 57.29578f), kRaised);
        int last = -1;
        for (int i = 0; i < 60; ++i) {
            const StripOut o = r.step(r.at(608, 775, kShut, palm));
            assert(o.zone == kDimming && !o.moved);
            if (o.opacity >= 0) { assert(o.opacity % 5 == 0 && o.opacity != last); last = o.opacity; }
        }
        assert(last == pct && same(r.place(), there));
        const StripOut o = r.step(r.at(608, 775, kOpen, palm));
        assert(o.opacity == -1 && !o.moved && !r.hands.holding());
    }
    puts("ok opacity");
}

static void no_room_no_button() {
    Rig r;
    r.in.room = false;
    assert(r.step(r.at(608, 775, kOpen)).zone == kNowhere);
    r.step(r.at(608, 775, kShut));
    assert(!r.hands.holding());
    puts("ok no_room_no_button");
}

static void sliders() {
    Rig r;
    const auto pinch = [&](float x, float y, V3 palm = kRaised) {
        r.step(r.at(x, y, kOpen, palm), {}, 200);   // past kZoneKept: what was pointed at before
        const StripOut o = r.step(r.at(x, y, kShut, palm));
        r.step(r.at(x, y, kOpen, palm));
        return o.sliders;
    };
    assert(!pinch(720, 450, {0, -.5f, -.2f}));   // a low hand
    assert(pinch(720, 450) && !r.hands.holding() && !pinch(500, 380));   // on the video: either way
    assert(pinch(720, 450));
    assert(!pinch(1150, 540) && pinch(720, 450) && !pinch(880, 775) && pinch(720, 450));   // beside it; the strip
    assert(!pinch(560, 775) && pinch(560, 775));   // their button: either way
    r.step(r.at(720, 590, kOpen));
    assert(r.step(r.at(720, 590, kShut)).zone == kSliding + 1);
    const V3 palm = pointer::rotate(turned_left(-10 / 57.29578f), kRaised);
    int last = 0;
    for (int i = 0; i < 60; ++i) {
        const StripOut o = r.step(r.at(720, 590, kShut, palm));
        assert(o.sliders && !o.moved && o.opacity < 0);
        if (o.look >= 0) { assert(o.look == 1); last = o.look_to; }
    }
    assert(last == 50);
    assert(r.step(r.at(720, 590, kOpen, palm)).hud < 0 && !r.hands.holding());
    assert(r.step({}, {}, 800).sliders);   // they stay with no hand up
    r.step(r.at(800, 698, kOpen), {}, 200);   // the ratio
    StripOut o = r.step(r.at(800, 698, kShut));
    assert(o.sliders && o.wide == 1 && o.look < 0 && !r.hands.holding());
    assert(r.step(r.at(800, 698, kShut)).wide < 0);
    r.in.wide = true;
    r.step(r.at(550, 698, kOpen), {}, 200);
    assert(r.step(r.at(550, 698, kShut)).wide < 0);   // its name does nothing
    for (float x : {700.f, 770.f}) {   // 4:3, to its right end (778)
        r.step(r.at(x, 698, kOpen), {}, 200);
        assert(r.step(r.at(x, 698, kShut)).wide == 0);
    }
    assert(!pinch(1040, 540) && pinch(1040, 540));   // 16:9: the video there
    r.in.wide = false;
    assert(!pinch(1040, 540) && !pinch(1040, 540));   // 4:3: beside it
    assert(pinch(720, 450));
    r.step(r.at(720, 590, kOpen), {}, 200);
    r.step(r.at(720, 590, kShut));
    assert(r.hands.holding());
    r.in.video = false;   // the status card comes up: no sliders, nor their button
    const StripOut card = r.step(r.at(720, 590, kShut));
    assert(!card.sliders && card.look < 0 && !r.hands.holding());
    assert(!pinch(720, 450) && !pinch(560, 775));
    r.in.video = true;
    assert(!r.step({}).sliders && pinch(560, 775));
    puts("ok sliders");
}

static void slider_near_0_stays() {   // taken by a hand that trembles 1 mm
    for (int was : {-5, 5}) for (float mm : {-1.f, 0.f, 1.f}) {
        Rig r;
        r.in.look[1] = was;
        r.step(r.at(560, 775, kOpen));
        r.step(r.at(560, 775, kShut));   // opens them
        r.step(r.at(720, 590, kOpen), {}, 200);
        V3 palm = kRaised;
        assert(r.step(r.at(720, 590, kShut, palm)).look < 0 && r.hands.holding());
        palm.x += mm * 1e-3f;
        for (int i = 0; i < 40; ++i) assert(r.step(r.at(720, 590, kShut, palm)).look < 0);
    }
    puts("ok slider_near_0_stays");
}

constexpr HudBox kTopHud{586, 249, 854, 312};

static void hud_is_pointed_at() {
    Rig r;
    assert(r.step(r.at(700, 256, kOpen)).zone == kNowhere);
    r.in.hud = kTopHud;
    const StripOut o = r.step(r.at(700, 256, kOpen));
    assert(o.zone == kHud && o.shown && r.hands.pointing(1).dot);
    assert(r.step(r.at(500, 280, kOpen), {}, 200).zone == kNowhere);
    puts("ok hud_is_pointed_at");
}

static void hud_goes_to_a_side() {
    for (bool follow : {true, false}) {
        Rig r({follow, {}});
        r.in.hud = kTopHud;
        const V3 there = r.place();
        r.step(r.at(700, 280, kOpen));
        assert(r.step(r.at(700, 280, kShut)).zone == kHudTop && r.hands.holding());
        assert(r.step(r.at(1100, 540, kShut)).zone == kHudRight);
        assert(r.step(r.at(740, 560, kShut)).zone == kHudRight);     // the middle of the picture: no other side yet
        assert(r.step(r.at(400, 540, kShut)).zone == kHudLeft);
        assert(r.step(r.at(460, 740, kShut)).zone == kHudLeft);      // about the corner it does not flicker
        assert(r.step(r.at(460, 750, kShut)).zone == kHudLeft);
        const StripOut held = r.step(r.at(720, 800, kShut));
        assert(held.zone == kHudBottom && held.hud == -1 && held.shown);
        StripOut o = r.step(r.at(720, 800, kOpen));
        assert(o.hud == 3 && !o.moved && o.opacity == -1 && !r.hands.holding());
        assert(r.step(r.at(720, 540, kOpen)).hud == -1);   // once
        assert(same(r.place(), there));
    }
    puts("ok hud_goes_to_a_side");
}

static void hud_is_carried() {
    Rig r;
    r.in.hud = kTopHud;
    r.step(r.at(700, 280, kOpen));
    StripOut o = r.step(r.at(700, 280, kShut));
    assert(std::fabs(o.x - 700) < 1 && std::fabs(o.y - 280) < 1);
    o = r.step(r.at(1000, 500, kShut));
    assert(o.x > 710 && o.x < 990);   // smoothed
    for (int i = 0; i < 40; ++i) o = r.step(r.at(1000, 500, kShut));
    assert(std::fabs(o.x - 1000) < 1 && std::fabs(o.y - 500) < 1);
    puts("ok hud_is_carried");
}

static void hud_drag_given_up() {
    for (int how = 0; how < 3; ++how) {   // the hand is lost, the HUD goes (the status card), the room moves
        Rig r;
        r.in.hud = kTopHud;
        r.step(r.at(700, 280, kOpen));
        r.step(r.at(700, 280, kShut));
        r.step(r.at(1100, 540, kShut));
        assert(r.hands.holding());
        StripOut o;
        if (how == 0) o = r.step({});
        else if (how == 1) { r.in.hud = {}; o = r.step(r.at(1100, 540, kShut)); }
        else { r.hands.drop(); o = r.step(r.at(1100, 540, kShut)); }
        assert(!r.hands.holding() && o.hud == -1 && !o.moved && o.zone < kHudLeft);
        assert(r.step(r.at(1100, 540, kOpen)).hud == -1);
    }
    puts("ok hud_drag_given_up");
}

static void line() {
    for (bool follow : {true, false}) {
        Rig r({follow, {.2f, follow ? 0 : .1f, 5}});
        const HandIn in = r.at(600, 500, kOpen);
        r.step(in);
        const Pointing& p = r.hands.pointing(1);
        assert(p.up && p.line && p.dot && same(p.from, in.from) && same(p.to, r.unit(600, 500)) && !r.hands.pointing(0).up);
        r.grab();
        for (int i = 0; i < 20; ++i) r.step(r.at(100, 100, kShut, {.2f, -.25f, -.36f}));
        assert(p.dot && same(p.to, r.unit(720, 775)));   // holds on to the handle
        r.step(r.at(1400, 100, kOpen));
        assert(p.line && !p.dot);
        const V3 d = add(p.to, p.from, -1);
        assert(near(std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), .6f));
        r.step(r.at(720, 775, kOpen, kRaised, kPalmToEyes));
        assert(p.up && !p.line && !p.dot);
        r.step({});
        assert(!p.up);
    }
    puts("ok line");
}

constexpr float kLeft = 451.3f, kRight = 988.7f, kTop = 338.5f, kBottom = 741.5f;   // the 4:3 picture's edges

// A palm turned by this many degrees to the right and down, seen from the head.
static V3 turned(V3 palm, float right, float down) {
    const float b = -down / 57.29578f;
    return pointer::rotate(turned_left(-right / 57.29578f), pointer::rotate({std::sin(b / 2), 0, 0, std::cos(b / 2)}, palm));
}

static void corners_are_pointed_at() {
    Rig r;
    const auto zone = [&](float x, float y) { return r.step(r.at(x, y, kOpen), {}, 200); };
    const auto all = [&](float left, float right, bool there) {
        for (int i = 0; i < 4; ++i) {
            const float x = i & 1 ? right : left, y = i & 2 ? kBottom : kTop, out = i & 1 ? 1 : -1, down = i & 2 ? 1 : -1;
            const StripOut o = zone(x, y);
            assert(there ? o.zone == kCorner + i && o.shown : !on_corner(o.zone));
            for (float off : {45.f, -45.f}) assert(!on_corner(zone(x + off * out, y + off * down).zone));
        }
    };
    all(kLeft, kRight, true);
    r.in.wide = true;
    all(361.7f, 1078.3f, true);
    all(kLeft, kRight, false);
    r.in.wide = false;
    r.in.video = false;   // the status card
    all(kLeft, kRight, false);
    puts("ok corners_are_pointed_at");
}

static void corner_resizes() {
    for (bool follow : {true, false}) {
        Rig r({follow, {.1f, 0, 5}});
        const V3 there = r.place();
        r.step(r.at(kRight, kBottom, kOpen));
        assert(r.step(r.at(kRight, kBottom, kShut)).zone == kSizing + 3 && r.hands.holding());
        const auto drag = [&](V3 palm) {
            for (int i = 0; i < 40; ++i) {
                const StripOut o = r.step(r.at(200, 200, kShut, palm));   // wherever the ray points
                assert(o.shown && o.zone == kSizing + 3 && !o.moved && !o.sliders && o.hud == -1 && o.opacity == -1);
            }
            assert(same(r.place(), there) && near(r.hang.place().dist, 5) && same(r.hands.pointing(1).to, r.unit(kRight, kBottom)));
        };
        const V3 out = turned(kRaised, 6, 4);
        drag(out);
        const float big = r.hang.place().size;
        assert(big > 1.2f && big < 1.6f);
        StripOut o = r.step(r.at(200, 200, kOpen, out));
        assert(o.moved && !o.sliders && !r.hands.holding());
        assert(!r.step(r.at(200, 200, kOpen, out)).moved && near(r.hang.place().size, big));
        r.step(r.at(kRight, kBottom, kOpen), {}, 200);
        r.step(r.at(kRight, kBottom, kShut));
        drag(turned(kRaised, -6, -4));
        assert(r.hang.place().size < big - .2f);
    }
    puts("ok corner_resizes");
}

static void corner_or_hud() {   // the HUD begins just beside the picture
    struct { float x, y; bool hud; } at[] = {{1012, 345, true}, {995, 335, false}};
    for (auto& a : at) {
        Rig r;
        r.in.hud = {989 + 26, 338, 1095, 742};
        r.step(r.at(a.x, a.y, kOpen));
        const Zone z = r.step(r.at(a.x, a.y, kShut)).zone;
        assert(a.hud ? hud_held(z) : z == kSizing + 1);
    }
    puts("ok corner_or_hud");
}

static void corner_closes_the_sliders() {   // as the strip does, and never opens them
    Rig r;
    r.step(r.at(720, 450, kOpen));
    assert(r.step(r.at(720, 450, kShut)).sliders);
    for (int i = 0; i < 2; ++i) {
        r.step(r.at(kLeft, kTop, kOpen), {}, 200);
        assert(!r.step(r.at(kLeft, kTop, kShut)).sliders && r.hands.holding());
    }
    puts("ok corner_closes_the_sliders");
}

static void corner_ends_early() {
    for (int how = 0; how < 3; ++how) {   // the hand is lost, the status card comes up, the room moves
        Rig r;
        const V3 out = turned(kRaised, 6, 4);
        r.step(r.at(kRight, kBottom, kOpen));
        r.step(r.at(kRight, kBottom, kShut));
        for (int i = 0; i < 20; ++i) r.step(r.at(kRight, kBottom, kShut, out));
        const float was = r.hang.place().size;
        assert(r.hands.holding() && was > 1.1f);
        StripOut o;
        if (how == 0) o = r.step({});
        else if (how == 1) { r.in.video = false; o = r.step(r.at(200, 200, kShut, out)); }
        else { r.hands.drop(); o = r.step(r.at(200, 200, kShut, out)); }
        assert(!r.hands.holding() && o.moved && o.zone < kSizing && near(r.hang.place().size, was));
        assert(!r.step(r.at(200, 200, kShut, turned(kRaised, 12, 8))).moved && near(r.hang.place().size, was));
    }
    puts("ok corner_ends_early");
}

static void small_picture_can_grow() {   // the ray trembles more, for its size
    Rig r({true, {0, 0, 5, .4307f}});
    assert(r.step(r.at(kRight + 45, kBottom + 45, kOpen)).zone == kCorner + 3);
    puts("ok small_picture_can_grow");
}

static void resized_from_elsewhere_in_the_room() {   // only its size changes: it does not turn to the hand's owner
    struct { V3 walked; bool grows; } to[] = {{{1.5f, .4f, -1}, true}, {{0, 0, -4.2f}, false}};   // off to the side; close up, where it is too wide already
    for (auto& w : to) {
        Rig r({false, {.1f, .05f, 5}});
        const Placement hung = r.hang.place();
        r.head.p = add(hung.eye, pointer::rotate(r.head.q, w.walked));
        r.step(r.at(kRight, kBottom, kOpen));
        r.step(r.at(kRight, kBottom, kShut));
        assert(r.hands.holding() && near(r.hang.place().size, 1));
        const V3 out = turned(kRaised, 4, 3);
        for (int i = 0; i < 40; ++i) r.step(r.at(200, 200, kShut, out));
        assert(r.step(r.at(200, 200, kOpen, out)).moved);
        const Placement now = r.hang.place();
        assert(same(now.pos(), hung.pos()) && near(now.yaw, hung.yaw) && near(now.pitch, hung.pitch) && near(now.dist, hung.dist) && near(now.eye_yaw, hung.eye_yaw));
        assert(w.grows ? now.size > 1.1f : near(now.size, 1));
    }
    puts("ok resized_from_elsewhere_in_the_room");
}

static void corner_is_found_from_far_away() {   // it looks small from there
    Rig r({false, {0, 0, 5}});
    r.head.p = add(r.head.p, pointer::rotate(r.head.q, {0, 0, 5}));   // 10 m from it
    assert(r.step(r.at(kRight + 45, kBottom + 45, kOpen)).zone == kCorner + 3);
    puts("ok corner_is_found_from_far_away");
}

static void record_button() {
    Rig r;
    assert(r.step(r.at(928, 775, kOpen)).zone == kRecord);
    assert(r.step(r.at(928, 700, kShut)).record);   // the ray swings as the fingers close
    for (int i = 0; i < 20; ++i) assert(!r.step(r.at(928, 775, kShut)).record);   // held: once
    assert(!r.hands.holding());
    r.step(r.at(928, 775, kOpen));
    assert(r.step(r.at(928, 775, kShut)).record);
    r.step(r.at(880, 775, kOpen));
    assert(!r.step(r.at(880, 775, kShut)).record);   // its neighbour's
    Rig card;
    card.in.video = false;   // the status card is up
    assert(card.step(card.at(928, 775, kOpen)).zone == kNowhere);
    assert(!card.step(card.at(928, 775, kShut)).record);
    puts("ok record_button");
}

static void record_button_by_a_small_picture() {   // the corner's reach grows over half of it
    Rig r({false, {0, 0, 5}});
    r.head.p = add(r.head.p, pointer::rotate(r.head.q, {0, 0, 5}));
    assert(r.step(r.at(944, 775, kOpen)).zone == kRecord);
    assert(r.step(r.at(980, 750, kOpen), {}, 200).zone == kCorner + 3);
    puts("ok record_button_by_a_small_picture");
}

int main() {
    shows_and_goes();
    low_or_facing_hands_do_nothing();
    zones();
    drags_and_reports_once();
    grabbed_from_elsewhere_in_the_room();
    ray_swings_as_the_fingers_close();
    one_hand_at_a_time();
    comes_back_pinched();
    lost_in_a_drag();
    room_moved_in_a_drag();
    strip_moves_in_a_drag();
    toggles_and_recentres();
    opacity();
    no_room_no_button();
    sliders();
    slider_near_0_stays();
    hud_is_pointed_at();
    hud_goes_to_a_side();
    hud_is_carried();
    hud_drag_given_up();
    line();
    corners_are_pointed_at();
    corner_resizes();
    corner_or_hud();
    corner_closes_the_sliders();
    corner_ends_early();
    small_picture_can_grow();
    corner_is_found_from_far_away();
    resized_from_elsewhere_in_the_room();
    record_button();
    record_button_by_a_small_picture();
}
