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
    uint8_t buttons;  // bit 0 left, bit 1 right
    int8_t x;
    int8_t y;
    int8_t wheel;
};

constexpr uint8_t leftButton = 1, rightButton = 2;

inline int headingFromTouch(int x, int y) {
    const int dx = x - 180, dy = y - 180;
    if (dx * dx + dy * dy < 80 * 80) return -1;
    return (static_cast<int>(std::lround(std::atan2(dx, -dy) * 57.2957795)) + 360) % 360;
}

// Clockwise screen angle in degrees, 0 at the top of the raw panel.
inline float rimAngle(int x, int y) { return std::atan2(float(x - 180), float(180 - y)) * 57.2957795f; }
inline int radiusSquared(int x, int y) { return (x - 180) * (x - 180) + (y - 180) * (y - 180); }

struct GestureConfig {
    float rotationX = 1, rotationY = 0;
    uint16_t rightClickMs = 600;  // 0 disables long-press right click
    float fineGain = .3f;          // pointer gain while the knob is held
    bool rim = true;               // slide around the outer ring to scroll
    int rimScale = 1;              // wheel steps per rim notch, negative reverses
};

class TouchTracker {
public:
    static constexpr int rimRadius = 148, stillSlop = 6;
    static constexpr uint32_t tapMs = 190, doubleTapMs = 235, lockMs = 400, lockTimeoutMs = 10000;
    static constexpr float rimDegrees = 7;

    void configure(uint16_t north, uint8_t speed) {
        const float angle = north * .01745329252f;
        cfg.rotationX = std::cos(angle) * speed / 100.f;
        cfg.rotationY = std::sin(angle) * speed / 100.f;
    }
    void configureGestures(uint16_t rightClickMs, uint8_t finePercent, bool rim, int rimScale) {
        cfg.rightClickMs = rightClickMs;
        cfg.fineGain = finePercent / 100.f;
        cfg.rim = rim;
        cfg.rimScale = rimScale;
    }

    void reset(bool requireLift = false) {
        const GestureConfig keep = cfg;
        const uint8_t lastButtons = sent;
        *this = TouchTracker();
        cfg = keep;
        sent = lastButtons;
        waitForLift = requireLift;
    }

    void update(TouchPoint point, uint32_t now, bool fine = false) {
        lastSample = now;
        if (!point.down) {
            dragRelease |= dragging;
            if (tracking && !moved && !rimming && now - begin <= tapMs) {
                if (locked) locked = false;
                else if (second) queueClicks(2);
                else { tapWaiting = true; tappedAt = now; }
            }
            tracking = moved = second = dragging = waitForLift = rimming = false;
            return;
        }
        lastTouch = now;
        if (waitForLift) return;
        if (!tracking) {
            tick(now);
            tracking = true;
            start = previous = point;
            begin = now;
            second = tapWaiting;
            tapWaiting = false;
            fineTouch = fine;
            return;
        }
        fineTouch |= fine;  // the knob is a modifier: no hold gestures for this touch
        if (!moved && std::abs(point.x - start.x) <= stillSlop && std::abs(point.y - start.y) <= stillSlop) {
            if (fineTouch) return;
            if (second && !locked && now - begin >= lockMs) {
                locked = true;  // tap, then touch and hold: drag stays latched after lifting
                second = false;
            } else if (!second && !locked && cfg.rightClickMs && now - begin >= cfg.rightClickMs) {
                rightPulses = std::min(rightPulses + 2, 4);
                waitForLift = true;
            }
            return;
        }
        if (!moved) {
            moved = true;
            rimming = cfg.rim && !second && radiusSquared(start.x, start.y) >= rimRadius * rimRadius
                && tangential(start, point);
            rimLast = rimAngle(start.x, start.y);
            rimTravel = 0;
        }
        if (rimming) {
            float delta = rimAngle(point.x, point.y) - rimLast;
            if (delta > 180) delta -= 360;
            if (delta < -180) delta += 360;
            rimLast += delta;
            rimTravel += delta;
            while (std::abs(rimTravel) >= rimDegrees) {
                const int notch = rimTravel > 0 ? 1 : -1;
                rimTravel -= notch * rimDegrees;
                scroll(-notch * cfg.rimScale);  // clockwise scrolls down, like a click wheel
            }
            previous = point;
            return;
        }
        const int dx = point.x - previous.x, dy = point.y - previous.y;
        previous = point;
        if (std::abs(dx) > 105 || std::abs(dy) > 105) return;
        dragging = second;
        const float gain = fine ? cfg.fineGain : 1.f;
        x = std::clamp(x + gain * (dx * cfg.rotationX + dy * cfg.rotationY), -254.f, 254.f);
        y = std::clamp(y + gain * (-dx * cfg.rotationY + dy * cfg.rotationX), -254.f, 254.f);
    }

    void tick(uint32_t now) {
        if (tracking && now - lastSample >= 120) reset(true);
        if (tapWaiting && now - tappedAt >= doubleTapMs) {
            queueClicks(1);
            tapWaiting = false;
        }
        if (locked && !tracking && now - lastTouch >= lockTimeoutMs) locked = false;
    }

    void scroll(int steps) { wheel = std::clamp(wheel + steps, -127, 127); }

    MouseFrame frame() const {
        const bool leftPulse = transitions > 0 && transitions % 2 == 0;
        const bool rightPulse = !transitions && rightPulses > 0 && rightPulses % 2 == 0;
        const uint8_t buttons = (dragging || dragRelease || locked || leftPulse ? leftButton : 0)
            | (rightPulse ? rightButton : 0);
        return {buttons, count(x), count(y), static_cast<int8_t>(wheel)};
    }

    bool pending() const {
        const auto next = frame();
        return transitions || rightPulses || next.buttons != sent || next.x || next.y || next.wheel;
    }

    void delivered(MouseFrame report) {
        x -= report.x;
        y -= report.y;
        wheel -= report.wheel;
        sent = report.buttons;
        if (dragRelease && !frame().x && !frame().y) dragRelease = false;
        if (transitions > 0) --transitions;
        else if (rightPulses > 0) --rightPulses;
    }

    void dropMovement() { x = y = 0; wheel = 0; }
    bool dragLocked() const { return locked; }
    bool sliding() const { return tracking && moved; }

private:
    static bool tangential(TouchPoint from, TouchPoint to) {
        const float rx = from.x - 180, ry = from.y - 180, length = std::sqrt(rx * rx + ry * ry);
        const float mx = to.x - from.x, my = to.y - from.y;
        const float radial = std::abs((mx * rx + my * ry) / length);
        const float across = std::abs((mx * -ry + my * rx) / length);
        return across >= radial;
    }
    void queueClicks(int clicks) { transitions = std::min(transitions + 2 * clicks, 8); }
    static int8_t count(float n) { return static_cast<int8_t>(std::clamp(n, -127.f, 127.f)); }
    GestureConfig cfg{};
    TouchPoint start{}, previous{};
    uint32_t begin = 0, lastSample = 0, tappedAt = 0, lastTouch = 0;
    bool tracking = false, moved = false, second = false, dragging = false, rimming = false, locked = false;
    bool dragRelease = false, tapWaiting = false, waitForLift = false, fineTouch = false;
    uint8_t sent = 0;
    float x = 0, y = 0, rimLast = 0, rimTravel = 0;
    int wheel = 0, transitions = 0, rightPulses = 0;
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
