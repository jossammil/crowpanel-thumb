#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

struct TouchPoint {
    bool down;
    int16_t x;
    int16_t y;
};

struct MouseFrame {
    bool held;
    int8_t x;
    int8_t y;
    int8_t wheel;
};

inline int headingFromTouch(int x, int y) {
    const int dx = x - 180, dy = y - 180;
    if (dx * dx + dy * dy < 80 * 80) return -1;
    return (static_cast<int>(std::lround(std::atan2(dx, -dy) * 57.2957795)) + 360) % 360;
}

class TouchTracker {
public:
    void configure(uint16_t north, uint8_t speed) {
        const float angle = north * .01745329252f;
        rotationX = std::cos(angle) * speed / 100.f;
        rotationY = std::sin(angle) * speed / 100.f;
    }

    void reset(bool requireLift = false) {
        const bool lastButton = sent;
        *this = TouchTracker(rotationX, rotationY, requireLift);
        sent = lastButton;
    }

    TouchTracker() = default;

    void update(TouchPoint point, uint32_t now) {
        lastSample = now;
        if (!point.down) {
            dragRelease |= dragging;
            if (tracking && !moved && now - begin <= 190) {
                if (second) queueClicks(2);
                else { tapWaiting = true; tappedAt = now; }
            }
            tracking = moved = second = dragging = waitForLift = false;
            return;
        }
        if (waitForLift) return;
        if (!tracking) {
            tick(now);
            tracking = true;
            start = previous = point;
            begin = now;
            second = tapWaiting;
            tapWaiting = false;
            return;
        }
        if (!moved && std::abs(point.x - start.x) <= 6 && std::abs(point.y - start.y) <= 6) return;
        moved = true;
        const int dx = point.x - previous.x, dy = point.y - previous.y;
        previous = point;
        if (std::abs(dx) > 105 || std::abs(dy) > 105) return;
        dragging = second;
        x = std::clamp(x + dx * rotationX + dy * rotationY, -254.f, 254.f);
        y = std::clamp(y - dx * rotationY + dy * rotationX, -254.f, 254.f);
    }

    void tick(uint32_t now) {
        if (tracking && now - lastSample >= 120) reset(true);
        if (tapWaiting && now - tappedAt >= 235) {
            queueClicks(1);
            tapWaiting = false;
        }
    }

    void scroll(int steps) { wheel = std::clamp(wheel + steps, -127, 127); }

    MouseFrame frame() const {
        const bool pulse = transitions > 0 && transitions % 2 == 0;
        return {dragging || dragRelease || pulse, count(x), count(y), static_cast<int8_t>(wheel)};
    }

    bool pending() const {
        const auto next = frame();
        return transitions || next.held != sent || next.x || next.y || next.wheel;
    }

    void delivered(MouseFrame report) {
        x -= report.x;
        y -= report.y;
        wheel -= report.wheel;
        sent = report.held;
        if (dragRelease && !frame().x && !frame().y) dragRelease = false;
        if (transitions > 0) --transitions;
    }

    void dropMovement() { x = y = 0; wheel = 0; }

private:
    TouchTracker(float c, float s, bool release) : waitForLift(release), rotationX(c), rotationY(s) {}
    void queueClicks(int clicks) { transitions = std::min(transitions + 2 * clicks, 8); }
    static int8_t count(float n) { return static_cast<int8_t>(std::clamp(n, -127.f, 127.f)); }
    TouchPoint start{}, previous{};
    uint32_t begin = 0, lastSample = 0, tappedAt = 0;
    bool tracking = false, moved = false, second = false, dragging = false;
    bool dragRelease = false, tapWaiting = false, waitForLift = false, sent = false;
    float rotationX = 1, rotationY = 0, x = 0, y = 0;
    int wheel = 0, transitions = 0;
};

class RotaryScroll {
public:
    explicit RotaryScroll(uint8_t state) : previous(state) {}
    int8_t update(uint8_t state) {
        static constexpr int8_t steps[4][4] = {
            {0, -1, 1, 0}, {1, 0, 0, -1}, {-1, 0, 0, 1}, {0, 1, -1, 0},
        };
        if ((previous ^ state) == 3) quarterSteps = 0;
        else quarterSteps += steps[previous][state];
        previous = state;
        if (std::abs(quarterSteps) < 4) return 0;
        const int8_t detent = quarterSteps / 4;
        quarterSteps = 0;
        return detent;
    }
private:
    uint8_t previous;
    int8_t quarterSteps = 0;
};

inline int scrollStep(uint32_t interval, int speed) {
    return speed * (interval < 38 ? 4 : interval < 85 ? 2 : 1);
}
