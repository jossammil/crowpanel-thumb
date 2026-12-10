#include "PointerInput.h"
#include <cassert>

static void click(TouchTracker &point, uint32_t at, int x = 170, int y = 110) {
    point.update({true, static_cast<int16_t>(x), static_cast<int16_t>(y)}, at);
    point.update({}, at + 60);
}
static void expectButton(TouchTracker &point, bool held, uint8_t which = leftButton) {
    assert(point.pending());
    const auto next = point.frame();
    assert(next.buttons == (held ? which : 0));
    point.delivered(next);
}
static TouchPoint at(int x, int y) { return {true, static_cast<int16_t>(x), static_cast<int16_t>(y)}; }

int main() {
    TouchTracker point;
    point.configure(0, 125);
    click(point, 0);
    point.tick(294); assert(!point.pending());
    point.tick(295); expectButton(point, true); expectButton(point, false); assert(!point.pending());

    click(point, 400); click(point, 550);
    expectButton(point, true); expectButton(point, false);
    expectButton(point, true); expectButton(point, false); assert(!point.pending());

    click(point, 800);
    point.update({true, 100, 100}, 950);
    point.update({true, 112, 88}, 987);
    assert(point.frame().buttons == leftButton && point.frame().x == 15 && point.frame().y == -15);
    point.update({}, 993);  // The last movement must still be sent with the button down.
    expectButton(point, true); expectButton(point, false); assert(!point.pending());

    click(point, 1100);
    point.update({true, 100, 100}, 1240); point.update({true, 110, 100}, 1260);
    expectButton(point, true);
    point.tick(1380); expectButton(point, false);
    point.update({true, 240, 200}, 1390); assert(!point.pending());
    point.update({}, 1400);

    assert(headingFromTouch(180, 180) == -1);
    assert(headingFromTouch(180, 20) == 0);
    assert(headingFromTouch(320, 40) == 45);
    assert(headingFromTouch(320, 180) == 90);
    point.reset(); point.configure(90, 100);
    point.update({true, 100, 100}, 1500); point.update({true, 120, 100}, 1510);
    assert(point.frame().x == 0 && point.frame().y == -20);
    point.reset(); point.configure(45, 100);
    point.update({true, 100, 130}, 1600); point.update({true, 130, 100}, 1610);
    assert(point.frame().x == 0 && point.frame().y < -41);
    assert(scrollStep(28, 2) == 8 && scrollStep(60, 2) == 4 && scrollStep(120, 2) == 2);

    RotaryScroll rotary(0);
    for (uint8_t step : {2, 0, 2, 3, 1}) assert(rotary.update(step) == 0);
    assert(rotary.update(0) == 1);
    for (uint8_t step : {1, 3, 2}) assert(rotary.update(step) == 0);
    assert(rotary.update(0) == -1);

    // Long press on a first touch sends one right click and nothing on lift.
    TouchTracker g;
    g.configure(0, 100); g.configureGestures(600, 30, true, 1);
    g.update(at(100, 100), 5000); g.update(at(102, 101), 5300); assert(!g.pending());
    g.update(at(101, 100), 5600);
    expectButton(g, true, rightButton); expectButton(g, false); assert(!g.pending());
    g.update(at(140, 100), 5650); assert(!g.frame().x);  // waits for lift
    g.update({}, 5700); g.tick(6000); assert(!g.pending());
    g.configureGestures(0, 30, true, 1);
    g.update(at(100, 100), 6100); g.update(at(100, 100), 7500); assert(!g.pending());
    g.update({}, 7510); g.tick(7600); assert(!g.pending());
    g.configureGestures(600, 30, true, 1);

    // With the knob held (fine mode), a still thumb never right-clicks or latches,
    // even if the knob is pressed after the touch began or released before the lift.
    TouchTracker f;
    f.configure(0, 100); f.configureGestures(600, 30, true, 1);
    f.update(at(100, 100), 100); f.update(at(100, 100), 200, true);
    f.update(at(101, 100), 800); assert(!f.pending());
    f.update({}, 810); f.tick(1100); assert(!f.pending());
    click(f, 1200); f.update(at(100, 100), 1350, true); f.update(at(100, 100), 1800, true);
    assert(!f.dragLocked()); f.update({}, 1850); f.tick(2200);
    assert(!f.dragLocked() && !f.pending());

    // Tap, then touch and hold: drag lock survives lifting; the next tap releases it.
    click(g, 8000); g.update(at(100, 100), 8150); g.update(at(100, 100), 8560);
    assert(g.dragLocked()); expectButton(g, true);
    g.update(at(130, 100), 8580); assert(g.frame().buttons == leftButton && g.frame().x == 30);
    g.delivered(g.frame());
    g.update({}, 8600); g.tick(8900); assert(g.dragLocked() && !g.pending());
    g.update(at(100, 100), 9000); g.update(at(100, 140), 9020);
    assert(g.frame().buttons == leftButton && g.frame().y == 40); g.delivered(g.frame());
    g.update({}, 9040);
    g.update(at(200, 200), 9200); g.update({}, 9250);
    assert(!g.dragLocked()); expectButton(g, false); g.tick(9600); assert(!g.pending());
    click(g, 10000); g.update(at(100, 100), 10150); g.update(at(100, 100), 10560); g.update({}, 10600);
    assert(g.dragLocked()); expectButton(g, true);
    g.tick(20559); assert(g.dragLocked());
    g.tick(20560); assert(!g.dragLocked()); expectButton(g, false);

    // Sliding around the rim scrolls instead of moving; clockwise is down.
    g.update(at(180, 25), 21000); g.update(at(200, 27), 21010);
    assert(g.frame().wheel == -1 && !g.frame().x && !g.frame().y); g.delivered(g.frame());
    g.update(at(240, 37), 21020); g.update(at(290, 70), 21030);
    assert(g.frame().wheel <= -4 && !g.frame().x); g.delivered(g.frame());
    g.update(at(240, 37), 21040); assert(g.frame().wheel == 2); g.delivered(g.frame());
    g.update({}, 21050); g.tick(21400); assert(!g.pending());
    g.configureGestures(600, 30, true, -2);
    g.update(at(180, 25), 21500); g.update(at(200, 27), 21510); assert(g.frame().wheel == 2);
    g.delivered(g.frame()); g.update({}, 21520); g.tick(21900);
    // Moving inward from the rim, or with the rim off, moves the pointer.
    g.update(at(180, 25), 22000); g.update(at(181, 60), 22010);
    assert(!g.frame().wheel && g.frame().y == 35); g.delivered(g.frame()); g.update({}, 22020); g.tick(22400);
    g.configureGestures(600, 30, false, 1);
    g.update(at(180, 25), 22500); g.update(at(200, 27), 22510);
    assert(!g.frame().wheel && g.frame().x == 20); g.delivered(g.frame()); g.update({}, 22520); g.tick(22900);

    // Fine pointer scales movement while the knob is held.
    g.update(at(100, 100), 23000, true); g.update(at(120, 100), 23010, true);
    assert(g.frame().x == 6); g.delivered(g.frame());
    g.update(at(140, 100), 23020, false); assert(g.frame().x == 20);
}
