// The Quest's two head-locked layers sized from Settings › Quest view (quest/view_size.hpp).
#include <cassert>
#include <cmath>
#include <cstdio>
#include "quest/view_size.hpp"

static bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

int main() {
    const quest::Quads m = quest::quads(60, 1.0f);
    assert(near(m.pic_w, 1.1547f) && near(m.pic_h, 0.8660f));   // 4:3, 60 degrees wide at 1 m
    // the overlay: a sheet of 1440 x 1080 units, 879 of them from the eye, whatever the picture's size
    assert(near(m.ov_w, 1.6382f) && near(m.ov_h, 1.2287f));
    assert(near(quest::quads(30, 1.0f).ov_w, 1.6382f) && near(quest::quads(40, 2.0f).ov_w, 3.2765f));
    assert(near(quest::quads(75, 2.0f).pic_w, 3.0693f));
    puts("quest_view_test: ok");
}
