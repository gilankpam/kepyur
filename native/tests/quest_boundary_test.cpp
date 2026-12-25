// When the Quest is asked to hide its boundary, or to show it again (quest/boundary.hpp).
#include <cassert>
#include <cstdio>
#include "quest/boundary.hpp"

int main() {
    quest::BoundaryAsk b;
    assert(b.next(false, 0) == -1);      // the room off: as it is
    assert(b.next(true, 1) == 1);        // on: asked at once
    assert(b.next(true, 1.1) == -1);     // no answer yet, or refused
    assert(b.next(true, 1.3) == 1);      // again after 0.25 s
    b.hidden = true;
    assert(b.next(true, 9) == -1);
    b.hidden = false;                    // Horizon took it back
    assert(b.next(true, 10) == 1);
    b.hidden = true;
    assert(b.next(false, 10.01) == 0);   // off: at once
    assert(b.next(true, 10.02) == -1);   // on again before the answer: still hidden
    b.hidden = false;                    // the answer to "show"
    assert(b.next(true, 10.03) == 1);
    puts("quest_boundary_test: ok");
}
