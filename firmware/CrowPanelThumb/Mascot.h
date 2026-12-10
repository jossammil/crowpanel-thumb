#pragma once
#include <LovyanGFX.hpp>
#include <cmath>

// Replace this renderer with an owned sprite-sheet renderer using the same pose interface.
// Orbit is an original desk robot with bendable limbs and a two-light visor.
inline void drawMascot(lgfx::LGFXBase &canvas, int x, int y, unsigned frame, bool dance, bool alert) {
    const auto mint = canvas.color565(100, 235, 207);
    const auto gold = canvas.color565(255, 190, 74);
    const auto navy = canvas.color565(15, 32, 48);
    const auto white = canvas.color565(226, 250, 245);
    const float phase = frame * .32f;
    y += dance ? static_cast<int>(7 * std::sin(phase * 2)) : 0;
    const int swing = dance ? static_cast<int>(25 * std::sin(phase)) : 6;
    canvas.fillEllipse(x, y + 82, 67, 8, navy);
    for (int side : {-1, 1}) {
        int elbowX = x + side * 49, elbowY = y + 10;
        int handX = x + side * 73, handY = y + (alert ? -28 : 17 + side * swing);
        canvas.drawWideLine(x + side * 23, y + 11, elbowX, elbowY, 7, mint);
        canvas.drawWideLine(elbowX, elbowY, handX, handY, 7, mint);
        canvas.fillCircle(handX, handY, 6, gold);
        int knee = x + side * (24 + swing / 4);
        canvas.drawWideLine(x + side * 13, y + 29, knee, y + 54, 7, mint);
        canvas.drawWideLine(knee, y + 54, x + side * 35, y + 77, 7, mint);
        canvas.fillEllipse(x + side * 39, y + 77, 12, 5, gold);
    }
    canvas.fillRoundRect(x - 29, y + 1, 58, 39, 16, mint);
    canvas.fillCircle(x, y - 20, 37, mint);
    canvas.fillRoundRect(x - 28, y - 31, 56, 27, 10, navy);
    canvas.fillRoundRect(x - 16, y - 24, 8, frame % 47 == 0 && !alert ? 2 : 11, 3, white);
    canvas.fillRoundRect(x + 8, y - 24, 8, frame % 47 == 0 && !alert ? 2 : 11, 3, white);
    canvas.drawWideLine(x + 11, y - 53, x + 23, y - 68, 4, mint);
    canvas.fillCircle(x + 23, y - 68, 6, gold);
    if (alert) {
        canvas.fillRoundRect(x + 65, y - 65, 6, 16, 3, gold);
        canvas.fillCircle(x + 68, y - 44, 3, gold);
    }
}
