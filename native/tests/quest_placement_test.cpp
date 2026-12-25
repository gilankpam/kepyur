// Where the Quest's picture hangs, and dragging it (quest/placement.hpp).
#include <cassert>
#include <cmath>
#include <cstdio>
#include "quest/placement.hpp"

using namespace quest;

static bool near(float a, float b) { return std::fabs(a - b) < 1e-3f; }
static bool same(V3 a, V3 b) { return near(a.x, b.x) && near(a.y, b.y) && near(a.z, b.z); }
static V3 add(V3 a, V3 b, float k = 1) { return {a.x + k * b.x, a.y + k * b.y, a.z + k * b.z}; }
static Q turned_left(float a) { return {0, std::sin(a / 2), 0, std::cos(a / 2)}; }
static Placement screen(float yaw, float pitch, float dist) { return {{}, yaw, pitch, dist, 0}; }

static void faces_the_eye_and_stays_level() {
    for (float yaw : {-2.f, 0.f, .5f, 3.f})
        for (float pitch : {-1.f, 0.f, .7f}) {
            const Placement p{{1, 2, 3}, yaw, pitch, 2, 0};
            assert(same(add(p.pos(), pointer::rotate(p.facing(), {0, 0, 1}), 2), p.eye));
            assert(near(pointer::rotate(p.facing(), {1, 0, 0}).y, 0));
            const Placement again = placed_from(p.pos(), {{}, {1, 2, 3}});
            assert(same(again.pos(), p.pos()) && near(again.dist, 2));
        }
    assert(same(screen(0, 0, 5).pos(), {0, 0, -5}));
    assert(screen(.5f, 0, 5).pos().x < 0 && screen(0, .5f, 5).pos().y > 0);   // yaw to the left, pitch up
    puts("ok faces_the_eye_and_stays_level");
}

static void ray_meets_the_sheet() {
    const float w = quads(kScreenDeg, kScreenM).ov_w;
    for (float yaw : {0.f, .4f})
        for (float pitch : {0.f, -.3f}) {
            const Placement p{{0, 1, 0}, yaw, pitch, 4, 0};
            const Pose sheet{p.facing(), p.pos()};
            for (V3 unit : {V3{720, 540, 0}, V3{608, 775, 0}, V3{900, 200, 0}})
                for (V3 from : {V3{0, 1, 0}, V3{.2f, .7f, -.4f}}) {
                    const V3 at = add(sheet.p, pointer::rotate(sheet.q, {(unit.x - 720) * w / 1440, (540 - unit.y) * w / 1440, 0}));
                    const Aim a = aim_at(sheet, w, from, add(at, from, -1));
                    assert(a.on && std::fabs(a.x - unit.x) < .1f && std::fabs(a.y - unit.y) < .1f);
                    assert(!aim_at(sheet, w, from, add(from, at, -1)).on);   // pointing away
                }
        }
    puts("ok ray_meets_the_sheet");
}

static void line_is_tilted_down() {
    const float deg = 1 / 57.29578f;
    for (float yaw : {-2.f, 0.f, .5f}) for (float pitch : {-.6f, 0.f, .8f}) {
        const V3 to = screen(yaw, pitch, 1).pos();
        const Sphere s = sphere(tilted_down(to, 10 * deg));
        assert(near(s.yaw, yaw) && near(s.pitch, pitch - 10 * deg) && near(s.r, 1));
        assert(same(tilted_down(to, 0), to));
    }
    const Sphere down = sphere(tilted_down(screen(.5f, -1.5f, 1).pos(), 10 * deg));   // at the floor it does not turn over
    assert(near(down.yaw, .5f) && down.pitch < -1.5f);
    puts("ok line_is_tilted_down");
}

// The right hand goes there from where it was, a centimetre at a time.
struct Hand {
    Drag d;
    V3 at;
    Placement p;
    double t = 5;
    Hand(V3 from, const Placement& was) : at(from), p(was) { d.start(from, was, true, t); }
    Placement& to(V3 v, bool follow = true) {
        const V3 way = add(v, at, -1), was = at;
        const int n = std::max(1, int(std::sqrt(way.x * way.x + way.y * way.y + way.z * way.z) * 100));
        for (int i = 1; i <= n; ++i) p = d.move(at = add(was, way, float(i) / n), {}, follow, t += 1 / 72.);
        return p;
    }
};
// The hand, so far out along the line an arm goes when it is stretched straight ahead (measured: 18 degrees down, 10 outward).
static V3 arm(float m, bool right = true) { return add({0, -.2f, -.1f}, screen(right ? -.1745f : .1745f, -.314f, m).pos()); }

static void stretched_out_it_goes_straight_away() {
    for (float off : {0.f, .12f, -.12f}) {   // no arm is that straight: 7 degrees off
        Hand h(arm(.2f), screen(.3f, .2f, 4));
        const V3 from = h.at, to = add(from, screen(-.1745f + off, -.314f + off, .15f).pos());
        h.to(add(from, add(to, from, -1), 1 / 15.f));
        assert(std::fabs(h.p.dist / 4 - std::exp(.01f * Drag::kPush)) < .02f);   // at once
        h.to(to);
        assert(std::fabs(h.p.dist / 4 / std::exp(.15f * Drag::kPush) - 1) < .02f);
        assert(std::fabs(h.p.yaw - .3f) < .01f && std::fabs(h.p.pitch - .2f) < .01f);   // seen where it was
        h.to(from);
        assert(std::fabs(h.p.dist / 4 - 1) < .05f);   // the way back is as long
    }
    puts("ok stretched_out_it_goes_straight_away");
}

static void across_it_only_turns() {
    for (V3 way : {V3{.2f, 0, .035f}, V3{-.2f, 0, -.035f}, V3{0, .2f, -.065f}, V3{0, -.2f, .065f}}) {
        Hand h(arm(.35f), screen(0, 0, 4));
        h.to(add(h.at, way));
        assert(std::fabs(h.p.dist / 4 - 1) < .02f);
        assert(way.y != 0 ? h.p.pitch * way.y > .05f && std::fabs(h.p.yaw) < .03f : h.p.yaw * way.x < -.05f && std::fabs(h.p.pitch) < .03f);
    }
    puts("ok across_it_only_turns");
}

static void both_in_one_go() {
    Hand h(arm(.2f), screen(0, 0, 4));
    const V3 out = add(arm(.35f), arm(.2f), -1);
    h.to(add(h.at, add(out, {-.13f, 0, 0})));   // out and to the left at once
    assert(h.p.dist > 4.2f && h.p.yaw > .1f);
    const float dist = h.p.dist, yaw = h.p.yaw;
    h.to(add(h.at, {-.15f, 0, -.026f}));        // on across, without letting go
    assert(h.p.yaw > yaw + .15f && std::fabs(h.p.dist / dist - 1) < .1f);
    h.to(add(h.at, out, -1));                   // and in
    assert(h.p.dist < dist * .8f);
    puts("ok both_in_one_go");
}

static void left_arm_goes_the_other_way_out() {
    Drag d;
    d.start(arm(.2f, false), screen(0, 0, 4), false, 0);
    Placement p;
    for (int i = 1; i <= 15; ++i) p = d.move(arm(.2f + i * .01f, false), {}, true, i / 72.);
    assert(std::fabs(p.dist / 4 / std::exp(.15f * Drag::kPush) - 1) < .02f && std::fabs(p.yaw) < .01f);
    // and it goes with the head: turned to the left, straight ahead is there
    const Q left = turned_left(1.5708f);
    d.start(pointer::rotate(left, arm(.2f)), screen(1.5708f, 0, 4), true, 0);
    for (int i = 1; i <= 15; ++i) p = d.move(pointer::rotate(left, arm(.2f + i * .01f)), {left, {}}, false, i / 72.);
    assert(std::fabs(p.dist / 4 / std::exp(.15f * Drag::kPush) - 1) < .02f && std::fabs(p.yaw - 1.5708f) < .01f);
    puts("ok left_arm_goes_the_other_way_out");
}

static void carried_round_it_stays_with_the_hand() {   // the wearer turns about, the hand held low
    for (float low : {.44f, .7f}) for (float aside : {-.17f, 0.f, .35f}) {   // 25 and 40 degrees under the eyes; to the right, ahead, to the left
        Drag d;
        d.start(screen(aside, -low, .5f).pos(), screen(0, 0, 4), true, 0);
        Placement p;
        for (int i = 1; i <= 180; ++i) {
            const float to = i / 57.29578f;
            p = d.move(screen(to + aside, -low, .5f).pos(), {turned_left(to), {}}, false, i / 72.);
        }
        assert(std::fabs(p.yaw - 3.1415927f) < .02f && std::fabs(p.pitch) < .02f && std::fabs(p.dist / 4 - 1) < .03f);
    }
    puts("ok carried_round_it_stays_with_the_hand");
}

static void lying_back_it_is_still_pushed_away() {   // in the room, the picture overhead: the arm goes up with the look
    for (float look : {.7f, 1.047f, 1.2f}) {
        const Q head = screen(0, look, 1).facing();
        const V3 from = pointer::rotate(head, arm(.1f)), to = pointer::rotate(head, arm(.3f));
        Drag d;
        d.start(from, screen(0, look, 4), true, 0);
        Placement p;
        for (int i = 1; i <= 20; ++i) p = d.move(add(from, add(to, from, -1), i / 20.f), {head, {}}, false, i / 72.);
        assert(p.dist / 4 > 1.6f && std::fabs(p.yaw) < .06f && std::fabs(p.pitch - look) < .06f);
    }
    puts("ok lying_back_it_is_still_pushed_away");
}

static void drag_stops_at_the_limits() {
    Hand h(arm(.45f), screen(0, 0, 5));
    h.to(arm(1.2f));
    assert(near(h.p.dist, farthest(1)));
    h.to(arm(1.17f));
    assert(h.p.dist < farthest(1) * .93f);   // what went past the limit is not to be undone first
    h.to(arm(.2f));
    assert(near(h.p.dist, nearest(1)));
    for (bool follow : {true, false}) {
        Hand t({0, -.2f, -.4f}, screen(0, 0, 5));
        t.to({.4f, -.2f, -.2f}, follow);
        t.to({.44f, -.05f, 0}, follow);
        assert(follow ? near(t.p.yaw, -.5236f) : t.p.yaw < -.9f);   // Follow: 30 degrees off; in the room: anywhere round
        Hand up({0, -.2f, -.4f}, screen(0, 0, 5));
        up.to({0, .1f, -.42f}, follow);
        up.to({0, .7f, -.3f}, follow);
        assert(near(up.p.pitch, follow ? .5236f : 1.3963f));   // 80 degrees
    }
    puts("ok drag_stops_at_the_limits");
}

static void pulled_from_nearer_than_the_limit() {   // walked up to since it was hung
    Hand h(arm(.45f), screen(0, 0, 1));
    assert(near(h.to(arm(.25f), false).dist, 1));    // pulled: no nearer, and not thrown out to the limit
    h.to(arm(.4f), false);
    assert(h.p.dist > 1 && h.p.dist < nearest(1));
    Hand far(arm(.45f), screen(0, 0, 12));           // walked away from
    assert(near(far.to(arm(.65f), false).dist, 12));
    puts("ok pulled_from_nearer_than_the_limit");
}

static void drag_limits_go_with_the_size() {
    Placement half = screen(0, 0, 3);
    half.size = .5f;
    Hand h(arm(.45f), half);
    h.to(arm(.1f));
    assert(near(h.p.dist, nearest(.5f)) && near(h.p.size, .5f));
    h.to(arm(.7f));
    assert(near(h.p.dist, farthest(.5f)) && near(h.p.size, .5f));
    puts("ok drag_limits_go_with_the_size");
}

static V3 hand_at(float yaw, float pitch) {
    return {-.4f * std::sin(yaw) * std::cos(pitch), .4f * std::sin(pitch), -.4f * std::cos(yaw) * std::cos(pitch)};
}

static void corner_goes_with_the_hand() {
    for (bool right : {true, false}) for (bool top : {true, false}) for (bool wide : {true, false}) {
        const Quads q = quads(kScreenDeg, kScreenM, wide);
        const float yaw = (right ? -1 : 1) * q.pic_w / 2 / 5, pitch = (top ? 1 : -1) * q.pic_h / 2 / 5;   // the corner's way from the middle
        Resize r;
        r.start(hand_at(0, 0), screen(.2f, -.1f, 5), right, top, wide);
        assert(near(r.move(hand_at(0, 0), {}), 1));
        assert(std::fabs(r.move(hand_at(yaw / 2, pitch / 2), {}) - 1.5f) < .02f);   // half as far again
        assert(r.move(hand_at(-yaw / 4, -pitch / 4), {}) < .8f);
        assert(near(r.move(hand_at(yaw, pitch), {}), 5 / distance_for(kWidest)));        // 60 degrees wide
        assert(near(r.move(hand_at(-yaw, -pitch), {}), 5 / distance_for(kNarrowest)));   // 15
    }
    puts("ok corner_goes_with_the_hand");
}

static void resized_from_outside_the_limits() {   // walked up to: it looks far wider than 60 degrees
    Resize r;
    r.start(hand_at(0, 0), screen(0, 0, 1), true, true, false);
    assert(near(r.move(hand_at(0, 0), {}), 1));
    assert(near(r.move(hand_at(-.3f, .3f), {}), 1));   // no bigger
    assert(r.move(hand_at(.1f, -.1f), {}) < 1);
    puts("ok resized_from_outside_the_limits");
}

static void each_mode_has_its_size() {
    const Pose head{turned_left(1), {1, 1.5f, 2}};
    const Spots saved{true, {.2f, -.1f, 4, .5f}, {0, 0, 5, 1.5f}};
    Hang h(saved);
    assert(near(h.spots().head.size, .5f) && near(h.spots().room.size, 1.5f));
    h.recentre(head);
    assert(near(h.place().size, .5f));
    h.toggle(head);   // into the room: as it is seen
    assert(near(h.place().size, .5f) && near(h.spots().room.size, .5f));
    h.toggle(head);
    assert(near(h.place().size, .5f));
    Hang r({false, saved.head, saved.room});
    assert(near(r.place().size, 1.5f));
    r.see(head);
    assert(near(r.place().size, 1.5f));
    r.recentre(head);
    assert(near(r.place().size, 1.5f));
    r.room_moved(nullptr);
    assert(near(r.place().size, 1.5f));
    r.toggle(head);
    assert(near(r.place().size, 1.5f));   // with the head: as it is seen
    puts("ok each_mode_has_its_size");
}

static void usable_spots() {
    const float bad = std::nanf("");
    Spot s = usable({2, -2, 50}, true);
    assert(near(s.yaw, .5236f) && near(s.pitch, -.5236f) && near(s.dist, farthest(1)));
    s = usable({2, -2, .1f}, false);
    assert(near(s.yaw, 2) && near(s.pitch, -1.3963f) && near(s.dist, distance_for(kWidest)));
    s = usable({bad, bad, bad}, true);
    assert(s.yaw == 0 && s.pitch == 0 && s.dist == kScreenM);
    assert(s.size == 1 && usable({0, 0, 5, bad}, true).size == 1);
    assert(usable({0, 0, 5, 9}, true).size == kBiggest && usable({0, 0, 1, 0}, true).size == kSmallest);
    assert(near(usable({0, 0, 9, .3f}, true).dist, farthest(.3f)) && near(usable({0, 0, 1, 2}, true).dist, nearest(2)));
    const Hang h({true, {bad, 9, 1}, {}});
    assert(h.place().yaw == 0 && near(h.place().pitch, .5236f));
    puts("ok usable_spots");
}

static void pins_where_it_is_seen() {
    Hang h({true, {.2f, -.1f, 4}, {}});
    const Pose head{turned_left(1), {1, 1.5f, 2}};
    const V3 seen = add(head.p, pointer::rotate(head.q, h.place().pos()));
    h.toggle(head);
    assert(!h.with_head() && same(h.place().pos(), seen) && near(h.spots().room.yaw, .2f) && !h.spots().follow);
    h.toggle(head);
    assert(h.with_head() && near(h.place().yaw, .2f) && near(h.place().pitch, -.1f) && near(h.place().dist, 4) && h.spots().follow);
    puts("ok pins_where_it_is_seen");
}

static void follows_from_where_it_is_seen() {
    Hang h({false, {.4f, .3f, 7, .5f}, {.2f, -.1f, 4, 1.5f}});
    h.see({turned_left(1), {1, 1.5f, 2}});
    const Pose now{turned_left(1.3f), {1.5f, 1.4f, 1}};   // walked and turned since
    const V3 seen = h.place().pos();
    h.toggle(now);
    assert(h.with_head() && h.spots().follow && near(h.place().size, 1.5f));
    assert(same(add(now.p, pointer::rotate(now.q, h.place().pos())), seen));
    h.toggle(now);
    assert(!h.with_head() && same(h.place().pos(), seen));   // and back
    h.toggle({turned_left(3), {1, 1.5f, 2}});                // looking away from it: at the side it is on
    assert(near(h.place().yaw, -.5236f) && near(h.place().dist, 4));
    puts("ok follows_from_where_it_is_seen");
}

static void pinned_overhead_stays_when_grabbed() {   // lying back: 60 degrees up, the picture 30 above that
    const Pose head{{std::sin(.5236f), 0, 0, std::cos(.5236f)}, {}};
    Hang h({true, {0, .5236f, 5}, {}});
    h.toggle(head);
    assert(near(h.place().pitch, 1.3963f) && near(h.spots().room.pitch, 1.3963f));
    Drag d;
    d.start({0, .3f, -.3f}, h.place(), true, 0);
    assert(same(d.move({0, .3f, -.3f}, {}, false, 0).pos(), h.place().pos()));
    puts("ok pinned_overhead_stays_when_grabbed");
}

static void fixed_start_waits_for_the_head() {
    Hang h({false, {}, {.3f, .1f, 4}});
    assert(h.with_head() && near(h.place().yaw, .3f) && !h.spots().follow);   // seen at once, with the head
    h.see({turned_left(1), {1, 1.5f, 2}});
    assert(!h.with_head() && near(h.place().yaw, 1.3f) && near(h.place().pitch, .1f) && near(h.place().dist, 4) && same(h.place().eye, {1, 1.5f, 2}));
    h.see({turned_left(2), {}});
    assert(near(h.place().yaw, 1.3f));   // hung once
    assert(near(h.spots().room.yaw, .3f));
    puts("ok fixed_start_waits_for_the_head");
}

static void recentres() {
    const Pose head{turned_left(1), {1, 1.5f, 2}};
    Hang f({true, {.2f, -.1f, 4}, {}});
    f.recentre(head);
    assert(f.with_head() && near(f.place().yaw, 0) && near(f.place().pitch, 0) && near(f.place().dist, 4) && same(f.place().eye, {}));
    Hang r({false, {}, {.3f, .1f, 4}});
    r.see({turned_left(-1), {}});
    r.recentre(head);
    assert(near(r.place().yaw, 1) && near(r.place().pitch, 0) && near(r.place().dist, 4) && same(r.place().eye, head.p) && near(r.spots().room.yaw, 0));
    puts("ok recentres");
}

static void the_headsets_recentre_brings_it_in_front() {
    Hang r({false, {}, {.3f, .1f, 4}});
    r.see({turned_left(1), {1, 1.5f, 2}});
    r.room_moved(nullptr);
    assert(!r.with_head() && same(r.place().eye, {}) && near(r.place().yaw, .3f) && near(r.place().pitch, .1f) && near(r.place().dist, 4));
    Hang f({true, {.2f, -.1f, 4}, {}});
    f.room_moved(nullptr);
    assert(near(f.place().yaw, .2f));   // following: nothing to do
    puts("ok the_headsets_recentre_brings_it_in_front");
}

static void horizons_own_recentre_leaves_it_there() {
    const Pose origin{turned_left(.7f), {1, .1f, -2}};   // the room's new origin, in the old one
    const auto old = [&](V3 v) { return add(origin.p, pointer::rotate(origin.q, v)); };
    Hang r({false, {}, {.3f, .1f, 4, 1.5f}});
    r.see({turned_left(1), {1, 1.5f, 2}});
    const Placement was = r.place();
    r.room_moved(&origin);
    const Placement now = r.place();
    assert(!r.with_head() && same(old(now.pos()), was.pos()) && same(old(now.eye), was.eye) && near(now.size, 1.5f));
    assert(same(pointer::rotate(origin.q, pointer::rotate(now.facing(), {0, 0, 1})), pointer::rotate(was.facing(), {0, 0, 1})));
    assert(near(r.spots().room.yaw, .3f));   // what is saved is from the head: as it was
    Hang waits({false, {}, {.3f, .1f, 4}});   // not hung yet: nothing to leave there
    waits.room_moved(&origin);
    waits.see({turned_left(1), {1, 1.5f, 2}});
    assert(near(waits.place().yaw, 1.3f));
    puts("ok horizons_own_recentre_leaves_it_there");
}

int main() {
    faces_the_eye_and_stays_level();
    ray_meets_the_sheet();
    line_is_tilted_down();
    stretched_out_it_goes_straight_away();
    across_it_only_turns();
    both_in_one_go();
    left_arm_goes_the_other_way_out();
    carried_round_it_stays_with_the_hand();
    lying_back_it_is_still_pushed_away();
    drag_stops_at_the_limits();
    pulled_from_nearer_than_the_limit();
    drag_limits_go_with_the_size();
    corner_goes_with_the_hand();
    resized_from_outside_the_limits();
    each_mode_has_its_size();
    usable_spots();
    pins_where_it_is_seen();
    follows_from_where_it_is_seen();
    pinned_overhead_stays_when_grabbed();
    fixed_start_waits_for_the_head();
    recentres();
    the_headsets_recentre_brings_it_in_front();
    horizons_own_recentre_leaves_it_there();
}
