#include "PointerInput.h"
#include <cassert>

static void click(TouchTracker &point, uint32_t at, int x = 170, int y = 110) {
    point.update({true, static_cast<int16_t>(x), static_cast<int16_t>(y)}, at);
    point.update({}, at + 60);
}
static void expectButton(TouchTracker &point, bool held) {
    assert(point.pending());
    const auto next = point.frame();
    assert(next.held == held);
    point.delivered(next);
}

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
    assert(point.frame().held && point.frame().x == 15 && point.frame().y == -15);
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
}
