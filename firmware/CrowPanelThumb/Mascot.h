#pragma once
#include <LovyanGFX.hpp>
#include <cmath>

// Stilts: an original cartoon harvestman ("daddy longlegs") who lives on the dial.
// Round amber body, eyes on a little turret, eight long teal legs with high knees.
enum class Mood : uint8_t { Idle, Dance, Alert, Sleep, Worried };

inline void drawMascot(lgfx::LGFXBase &canvas, int x, int y, unsigned frame, Mood mood, float k = 1) {
    const auto amber = canvas.color565(255, 176, 59);
    const auto rust = canvas.color565(214, 112, 38);
    const auto teal = canvas.color565(72, 208, 192);
    const auto knee = canvas.color565(160, 240, 228);
    const auto ink = canvas.color565(15, 32, 48);
    const auto white = canvas.color565(240, 250, 248);
    const auto shadow = canvas.color565(8, 22, 34);
    const float t = frame * .3f;
    const bool dance = mood == Mood::Dance, alert = mood == Mood::Alert, sleep = mood == Mood::Sleep;
    auto px = [&](float dx) { return x + static_cast<int>(dx * k); };
    auto py = [&](float dy) { return y + static_cast<int>(dy * k); };

    float bob = 0, sway = 0;
    if (dance) { bob = -std::fabs(std::sin(t)) * 10; sway = std::sin(t * .5f) * 6; }
    else if (sleep) bob = 26;
    else sway = std::sin(t * .15f) * 2;
    const float floor = 80;
    canvas.fillEllipse(px(0), py(floor + 2), static_cast<int>(100 * k), static_cast<int>(7 * k), shadow);

    // Legs first, so the body sits on top of the hips.
    for (int side : {-1, 1}) {
        for (int i = 0; i < 4; ++i) {
            const float hipX = side * (12 + i * 3) + sway, hipY = bob + (i - 1.5f) * 5;
            float kneeX = side * (30 + i * 17) + sway * .5f, kneeY = bob - 44 + i * 7;
            float footX = side * (40 + i * 22), footY = floor;
            if (dance) {
                const float lift = std::max(0.f, std::sin(t * 2 + i * 1.6f + (side > 0 ? 3.1f : 0))) * 16;
                footY -= lift;
                kneeY -= lift * .6f;
            } else if (sleep) {
                kneeX = side * (34 + i * 20);
                kneeY = bob - 8 + i * 4;
                footX = side * (46 + i * 22);
            } else if (alert && i == 0) {
                kneeX = side * 34;
                kneeY = bob - 58;
                footX = side * (52 + std::sin(t * 3 + (side > 0 ? 1.5f : 0)) * 10);
                footY = bob - 92;
            }
            const float width = 2.6f * k;
            canvas.drawWideLine(px(hipX), py(hipY), px(kneeX), py(kneeY), width, teal);
            canvas.drawWideLine(px(kneeX), py(kneeY), px(footX), py(footY), width, teal);
            canvas.fillCircle(px(kneeX), py(kneeY), static_cast<int>(3.5f * k), knee);
            canvas.fillCircle(px(footX), py(footY), static_cast<int>(3 * k), knee);
        }
    }

    // Body with a darker saddle stripe.
    canvas.fillEllipse(px(sway), py(bob + 2), static_cast<int>(30 * k), static_cast<int>(23 * k), amber);
    canvas.fillEllipse(px(sway), py(bob + 12), static_cast<int>(18 * k), static_cast<int>(7 * k), rust);

    // Eye turret.
    const float ex = sway, ey = bob - 20;
    canvas.fillEllipse(px(ex), py(ey + 4), static_cast<int>(17 * k), static_cast<int>(11 * k), amber);
    const bool blink = !alert && frame % 53 < 2;
    for (int side : {-1, 1}) {
        const int cx = px(ex + side * 8), cy = py(ey);
        if (sleep || blink) {
            canvas.drawWideLine(px(ex + side * 8 - 5), cy, px(ex + side * 8 + 5), cy, 1.6f * k, ink);
            continue;
        }
        canvas.fillCircle(cx, cy, static_cast<int>(7 * k), white);
        float lookX = 0, lookY = 0;
        if (mood == Mood::Worried) lookY = 2.5f;
        else if (alert) lookY = -2.5f;
        else if (dance) lookX = std::sin(t) * 2;
        else lookX = std::sin(t * .07f) * 2;
        canvas.fillCircle(cx + static_cast<int>(lookX * k), cy + static_cast<int>(lookY * k), static_cast<int>(3.5f * k), ink);
        if (mood == Mood::Worried) {
            // Brows tilted up toward the middle.
            canvas.drawWideLine(px(ex + side * 13), py(ey - 9), px(ex + side * 4), py(ey - 12), 1.4f * k, ink);
        }
    }

    // Mouth.
    if (dance) canvas.fillCircle(px(ex), py(ey + 14), static_cast<int>(4 * k), ink);
    else if (mood == Mood::Worried) canvas.drawWideLine(px(ex - 5), py(ey + 15), px(ex + 5), py(ey + 13), 1.2f * k, ink);
    else if (!sleep) {
        canvas.drawWideLine(px(ex - 5), py(ey + 12), px(ex), py(ey + 15), 1.2f * k, ink);
        canvas.drawWideLine(px(ex), py(ey + 15), px(ex + 5), py(ey + 12), 1.2f * k, ink);
    }

    // Extras.
    if (alert) {
        canvas.fillRoundRect(px(78), py(-74), static_cast<int>(7 * k), static_cast<int>(20 * k), static_cast<int>(3 * k), amber);
        canvas.fillCircle(px(81), py(-46), static_cast<int>(4 * k), amber);
    } else if (sleep) {
        const int drift = static_cast<int>(frame % 30) / 3;
        canvas.setTextDatum(lgfx::textdatum_t::middle_center);
        canvas.setTextColor(knee);
        canvas.setTextSize(std::max(1, static_cast<int>(2 * k)));
        canvas.drawString("z", px(34), py(bob - 30 - drift));
        canvas.setTextSize(std::max(1, static_cast<int>(3 * k)));
        canvas.drawString("Z", px(52), py(bob - 52 - drift));
    } else if (mood == Mood::Worried) {
        canvas.fillCircle(px(ex + 22), py(ey - 2), static_cast<int>(3 * k), knee);
        canvas.fillTriangle(px(ex + 19), py(ey - 3), px(ex + 25), py(ey - 3), px(ex + 22), py(ey - 10), knee);
    } else if (dance) {
        // A couple of bouncing music notes.
        for (int n = 0; n < 2; ++n) {
            const float nx = (n ? 70 : -76) + std::sin(t + n) * 4, ny = -64 - std::fabs(std::sin(t * .8f + n * 1.7f)) * 12;
            canvas.fillEllipse(px(nx), py(ny), static_cast<int>(5 * k), static_cast<int>(4 * k), amber);
            canvas.drawWideLine(px(nx + 4), py(ny), px(nx + 4), py(ny - 16), 1.3f * k, amber);
            canvas.drawWideLine(px(nx + 4), py(ny - 16), px(nx + 10), py(ny - 12), 1.3f * k, amber);
        }
    }
}
