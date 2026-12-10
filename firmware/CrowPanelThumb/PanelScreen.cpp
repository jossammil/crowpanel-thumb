#include <Arduino.h>
#include <LovyanGFX.hpp>
#include "PanelState.h"
#include "Mascot.h"

namespace {
class CrowDisplay : public lgfx::LGFX_Device {
    lgfx::Panel_ST77961 panel;
    lgfx::Bus_SPI bus;
public:
    CrowDisplay() {
        auto b = bus.config();
        b.spi_host = SPI2_HOST;
        b.freq_write = 80000000;
        b.freq_read = 20000000;
        b.spi_3wire = true;
        b.pin_sclk = 10;
        b.pin_mosi = 11;
        b.pin_miso = -1;
        b.pin_dc = 3;
        bus.config(b);
        panel.setBus(&bus);
        auto p = panel.config();
        p.pin_cs = 9;
        p.pin_rst = 14;
        p.memory_width = p.memory_height = p.panel_width = p.panel_height = 360;
        p.invert = false;
        p.rgb_order = true;
        p.readable = false;
        panel.config(p);
        setPanel(&panel);
    }
};
CrowDisplay display;
lgfx::LGFX_Sprite sprite(&display);
QueueHandle_t screenQueue;
constexpr uint8_t backlight = 46;
constexpr int lcdSleepDelayMs = 120;
constexpr uint16_t background = 0x0883, accent = 0x6F79, cream = 0xF79E, muted = 0x8C96, warning = 0xFE25;

void label(lgfx::LGFXBase &canvas, const char *text, int x, int y, int size, uint16_t color) {
    canvas.setTextDatum(lgfx::textdatum_t::middle_center);
    canvas.setTextSize(size);
    canvas.setTextColor(color);
    canvas.drawString(text, x, y);
}

void paint(lgfx::LGFXBase &canvas, const ScreenState &s, uint32_t frame) {
    canvas.fillScreen(background);
    canvas.drawCircle(180, 180, 175, muted);
    const int rotation = ((s.north + 45) / 90) * 90;
    const float north = (s.north - rotation) * .01745329252f;
    const int nx = 180 + 162 * std::sin(north), ny = 180 - 162 * std::cos(north);
    canvas.fillCircle(nx, ny, 5, accent);
    if (s.page == Page::Menu || s.page == Page::Settings) {
        const bool settings = s.page == Page::Settings;
        const int count = settings ? SettingCount + 1 : menuCount;
        label(canvas, settings ? "SETTINGS" : "CROWPANEL", 180, 58, 2, accent);
        for (int row = -2; row <= 2; ++row) {
            const int i = (s.index + row + count) % count;
            const char *name = settings ? (i == SettingCount ? "Back" : settingsList[i].label) : menuLabels[i];
            if (!row) canvas.fillRoundRect(53, 158, 254, 40, 14, 0x19C8);
            label(canvas, name, 180, 178 + row * 37, row == 0 ? 2 : 1, row == 0 ? cream : muted);
        }
        label(canvas, "Turn to choose  |  Press to open", 180, 306, 1, muted);
    } else if (s.page == Page::Edit) {
        const auto &setting = settingsList[s.index];
        label(canvas, setting.label, 180, 92, 2, accent);
        char value[24];
        const bool words = s.index == Aerospace || s.index == HondaKeys || (s.index == RightClick && !s.value);
        if (s.index == Aerospace) snprintf(value, sizeof(value), "%s", s.value == 1 ? "Workspaces" : s.value == 2 ? "Play/Pause" : "Off");
        else if (s.index == HondaKeys) snprintf(value, sizeof(value), "%s", s.value ? "Keyboard" : "Media keys");
        else if (s.index == RightClick) snprintf(value, sizeof(value), s.value ? "%d ms" : "Off", s.value);
        else if (setting.high == 1) snprintf(value, sizeof(value), "%s", s.value ? "On" : "Off");
        else snprintf(value, sizeof(value), "%d%s", s.value, s.index == Pointer || s.index == FineGain ? "%" : "");
        label(canvas, value, 180, 171, words || s.index == RightClick ? 3 : 5, cream);
        label(canvas, "Turn to adjust  |  Press to save", 180, 254, 1, muted);
    } else if (s.page == Page::North) {
        label(canvas, "SET NORTH", 180, 82, 2, accent);
        canvas.drawWideLine(180, 221, 180, 126, 8, accent);
        canvas.fillTriangle(180, 115, 162, 149, 198, 149, accent);
        label(canvas, "Tap the rim where up should be", 180, 261, 1, cream);
        label(canvas, "Press to go back", 180, 286, 1, muted);
    } else if (s.page == Page::Quotas) {
        label(canvas, "USAGE QUOTAS", 180, 74, 2, accent);
        label(canvas, s.quota.provider, 180, 116, 3, cream);
        label(canvas, s.quota.window, 180, 146, 1, muted);
        char line[42];
        if (s.quota.percent >= 0) snprintf(line, sizeof(line), "%d%% left", s.quota.percent);
        else if (s.quota.amount >= 0) snprintf(line, sizeof(line), "%d left", s.quota.amount);
        else snprintf(line, sizeof(line), "Unavailable");
        label(canvas, line, 180, 187, 3, s.quota.percent >= 0 && s.quota.percent <= 20 ? warning : cream);
        if (s.quota.reset > s.time && s.time) {
            uint32_t mins = (s.quota.reset - s.time + 59) / 60;
            snprintf(line, sizeof(line), "Resets in %luh %lum", (unsigned long)(mins / 60), (unsigned long)(mins % 60));
        } else snprintf(line, sizeof(line), "Awaiting a new reading");
        label(canvas, line, 180, 222, 1, muted);
        if (s.time && s.quota.observed && s.time >= s.quota.observed) {
            const unsigned long age = (s.time - s.quota.observed) / 60;
            snprintf(line, sizeof(line), "Seen %lum ago%s", age, age >= 15 ? " (stale)" : "");
            label(canvas, line, 180, 251, 1, muted);
        }
        label(canvas, "Turn for more  |  Press to return", 180, 286, 1, muted);
    } else if (s.page == Page::Network) {
        label(canvas, "WI-FI", 180, 70, 2, accent);
        for (int i = 0; i < 4; ++i) {
            if (s.net[i][0]) label(canvas, s.net[i], 180, 124 + i * 34, i == 0 || i == 2 ? 2 : 1, i == 0 ? cream : i == 2 ? cream : muted);
        }
        if (s.progress >= 0) {
            canvas.drawRoundRect(70, 262, 220, 14, 7, muted);
            canvas.fillRoundRect(72, 264, 216 * s.progress / 100, 10, 5, accent);
        }
    } else if (s.profile == Profile::Mac) {
        label(canvas, s.workspace ? "AEROSPACE" : "TRACKPAD", 180, 67, 2, accent);
        const Mood mood = s.alert ? Mood::Alert : s.playing ? Mood::Dance : s.lowQuota ? Mood::Worried
            : s.sleepy ? Mood::Sleep : Mood::Idle;
        drawMascot(canvas, 180, 178, frame, mood);
        label(canvas, s.alert ? "Usage limit approaching" : s.linked ? "Mac connected" : "Connect USB or pair Mac", 180, 286, 1, cream);
    } else {
        const char *title = s.profile == Profile::Quest ? "QUEST MEDIA" : s.profile == Profile::Phone ? "PHONE MEDIA"
            : s.testing ? "HONDA TEST" : "HONDA MEDIA";
        label(canvas, title, 180, 70, 2, accent);
        drawMascot(canvas, 180, 128, frame, s.playing ? Mood::Dance : s.linked ? Mood::Idle : Mood::Sleep, .5f);
        label(canvas, s.linked ? "Connected" : "Waiting to pair", 180, 192, 2, cream);
        label(canvas, "Press for play / pause", 180, 228, 1, muted);
        label(canvas, s.profile == Profile::Quest ? "Turn to seek" : "Turn for volume, hold and turn to skip", 180, 250, 1, muted);
        if (s.profile == Profile::Honda) {
            label(canvas, s.hondaKeys ? "Sending keyboard media keys" : "Sending consumer media keys", 180, 272, 1, muted);
            if (s.testing && s.linked) {
                const bool media = s.channels & 2, keys = s.channels & 4;
                label(canvas, media && keys ? "Car accepts both styles" : media ? "Car accepts consumer keys only"
                    : "Car accepts keyboard keys only", 180, 292, 1, cream);
            }
        }
    }
    if (s.notice[0]) label(canvas, s.notice, 180, 313, 1, warning);
    else if (s.pairing) label(canvas, "Pair CrowPanel Thumb now", 180, 314, 1, warning);
}

void drawTask(void *) {
    digitalWrite(2, HIGH);
    display.init();
    sprite.setColorDepth(16);
    sprite.setPsram(true);
    const bool buffered = sprite.createSprite(360, 360) != nullptr;
    ScreenState s{};
    bool sleeping = false;
    unsigned frame = 0;
    int brightness = -1, rotation = -1;
    TickType_t wait = portMAX_DELAY;
    for (;;) {
        const bool updated = xQueueReceive(screenQueue, &s, wait);
        wait = pdMS_TO_TICKS(90);
        if (!s.lit) {
            if (!sleeping) {
                ledcWrite(backlight, 0);
                brightness = -1;
                display.sleep();
                sleeping = true;
                vTaskDelay(pdMS_TO_TICKS(lcdSleepDelayMs));
            }
            continue;
        }
        const bool animate = s.page == Page::Home || (s.page == Page::Network && s.progress >= 0);
        if (!updated && !animate && !sleeping) continue;
        if (sleeping) {
            display.wakeup();
            vTaskDelay(pdMS_TO_TICKS(lcdSleepDelayMs));
            sleeping = false;
        }
        if (rotation != ((s.north + 45) / 90) % 4) {
            rotation = ((s.north + 45) / 90) % 4;
            display.setRotation((4 - rotation) % 4);
        }
        if (buffered) { paint(sprite, s, frame++); sprite.pushSprite(0, 0); }
        else { display.startWrite(); paint(display, s, frame++); display.endWrite(); }
        if (brightness != s.brightness) { brightness = s.brightness; ledcWrite(backlight, brightness); }
        vTaskDelay(pdMS_TO_TICKS(65));
    }
}
}

void beginScreen() {
    pinMode(2, OUTPUT);
    ledcAttach(backlight, 5000, 8);
    ledcWrite(backlight, 0);
    screenQueue = xQueueCreate(1, sizeof(ScreenState));
    xTaskCreatePinnedToCore(drawTask, "round-display", 6656, nullptr, 1, nullptr, 0);
}
void renderScreen(const ScreenState &state) { xQueueOverwrite(screenQueue, &state); }
