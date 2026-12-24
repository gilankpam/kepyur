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

static void drag_goes_with_the_hand() {
    Drag d;
    d.start({0, -.2f, -.4f}, screen(0, 0, 5));
    const Placement down = d.move({0, -.3f, -.33f}, {}, true);   // the arm's arc: a little farther or nearer is no zoom
    assert(down.pitch < -.2f && near(down.dist, 5) && near(down.yaw, 0));
    assert(d.move({.2f, -.2f, -.35f}, {}, true).pos().x > 0);
    assert(near(d.move({0, -.4f, -.8f}, {}, true).dist, distance_for(kNarrowest)));
    assert(near(d.move({0, -.1f, -.2f}, {}, true).dist, distance_for(kWidest)));
    puts("ok drag_goes_with_the_hand");
}

static void drag_stops_at_the_limits() {
    Drag d;
    d.start({0, -.2f, -.4f}, screen(0, 0, 5));
    assert(near(d.move({.4f, -.2f, 0}, {}, true).yaw, -.5236f));      // Follow: 30 degrees off
    assert(near(d.move({.4f, -.2f, 0}, {}, false).yaw, -1.5708f));    // in the room: anywhere round
    assert(near(d.move({0, .45f, -.01f}, {}, true).pitch, .5236f));
    assert(near(d.move({0, .45f, -.01f}, {}, false).pitch, 1.3963f));   // 80 degrees
    puts("ok drag_stops_at_the_limits");
}

static void pulled_from_nearer_than_the_limit() {   // walked up to since it was hung
    Drag d;
    d.start({0, -.2f, -.4f}, screen(0, 0, 1));
    assert(near(d.move({0, -.1f, -.2f}, {}, false).dist, 1));    // pulled: no nearer, and not thrown out to the limit
    const float pushed = d.move({0, -.3f, -.6f}, {}, false).dist;
    assert(pushed > 1 && pushed < distance_for(kWidest));
    d.start({0, -.2f, -.4f}, screen(0, 0, 9));                   // walked away from
    assert(near(d.move({0, -.4f, -.8f}, {}, false).dist, 9));
    puts("ok pulled_from_nearer_than_the_limit");
}

static void usable_spots() {
    const float bad = std::nanf("");
    Spot s = usable({2, -2, 50}, true);
    assert(near(s.yaw, .5236f) && near(s.pitch, -.5236f) && near(s.dist, distance_for(kNarrowest)));
    s = usable({2, -2, .1f}, false);
    assert(near(s.yaw, 2) && near(s.pitch, -1.3963f) && near(s.dist, distance_for(kWidest)));
    s = usable({bad, bad, bad}, true);
    assert(s.yaw == 0 && s.pitch == 0 && s.dist == kScreenM);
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

static void pinned_overhead_stays_when_grabbed() {   // lying back: 60 degrees up, the picture 30 above that
    const Pose head{{std::sin(.5236f), 0, 0, std::cos(.5236f)}, {}};
    Hang h({true, {0, .5236f, 5}, {}});
    h.toggle(head);
    assert(near(h.place().pitch, 1.3963f) && near(h.spots().room.pitch, 1.3963f));
    Drag d;
    d.start({0, .3f, -.3f}, h.place());
    assert(same(d.move({0, .3f, -.3f}, {}, false).pos(), h.place().pos()));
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
    r.room_moved();
    assert(!r.with_head() && same(r.place().eye, {}) && near(r.place().yaw, .3f) && near(r.place().pitch, .1f) && near(r.place().dist, 4));
    Hang f({true, {.2f, -.1f, 4}, {}});
    f.room_moved();
    assert(near(f.place().yaw, .2f));   // following: nothing to do
    puts("ok the_headsets_recentre_brings_it_in_front");
}

int main() {
    faces_the_eye_and_stays_level();
    ray_meets_the_sheet();
    drag_goes_with_the_hand();
    drag_stops_at_the_limits();
    pulled_from_nearer_than_the_limit();
    usable_spots();
    pins_where_it_is_seen();
    pinned_overhead_stays_when_grabbed();
    fixed_start_waits_for_the_head();
    recentres();
    the_headsets_recentre_brings_it_in_front();
}
