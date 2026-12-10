#pragma once

#include <cstdint>

constexpr char companionService[] = "e48dfcc0-e420-4bb3-8b80-193076040000";
constexpr char companionWrite[] = "e48dfcc0-e420-4bb3-8b80-193076040001";
constexpr char companionNotify[] = "e48dfcc0-e420-4bb3-8b80-193076040002";
constexpr char wireVersion[] = "THUMB2";

enum class Profile : uint8_t { Mac, Quest, Honda };
struct Setting { const char *id; const char *label; int low; int high; int step; int initial; };
inline constexpr Setting settingsList[] = {
    {"north", "North angle", 0, 359, 1, 270},
    {"pointer", "Pointer speed", 50, 250, 25, 125},
    {"scroll", "Scroll speed", 1, 4, 1, 1},
    {"reverse", "Reverse scroll", 0, 1, 1, 0},
    {"bright", "Brightness", 8, 255, 16, 92},
    {"dark", "Dark trackpad", 0, 1, 1, 0},
    {"macbutton", "Mac knob press", 0, 2, 1, 1},
    {"questkeys", "Quest YouTube keys", 0, 1, 1, 0},
    {"carplay", "Honda play / pause", 0, 1, 1, 0},
    {"carprev", "Honda previous track", 0, 1, 1, 0},
    {"carnext", "Honda next track", 0, 1, 1, 0},
    {"carup", "Honda volume up", 0, 1, 1, 0},
    {"cardown", "Honda volume down", 0, 1, 1, 0},
};
enum SettingID { North, Pointer, Scroll, Reverse, Bright, Dark, Aerospace, QuestKeys, CarPlay, CarPrevious, CarNext, CarLouder, CarQuieter, SettingCount };
enum class Page : uint8_t { Home, Menu, Settings, Edit, North, Quotas };
inline constexpr const char *profiles[] = {"Mac", "Quest", "Honda"};
inline constexpr const char *menuLabels[] = {
    "Mac trackpad", "Dark trackpad", "Usage quotas", "Set North", "Settings", "Quest media", "Honda media",
    "Test Honda parked", "Pair active profile", "Return",
};
constexpr int menuCount = sizeof(menuLabels) / sizeof(menuLabels[0]);
constexpr int maxQuotaRows = 48;
struct QuotaRow {
    char provider[16]{};
    char window[39]{};
    int percent = -1;
    int amount = -1;
    uint32_t reset = 0;
    uint32_t observed = 0;
};
struct ScreenState {
    Page page = Page::Home;
    Profile profile = Profile::Mac;
    bool lit = true;
    bool linked = false;
    bool workspace = false;
    bool playing = false;
    bool alert = false;
    bool pairing = false;
    bool testing = false;
    int index = 0;
    int value = 0;
    int north = 270;
    int brightness = 92;
    uint32_t time = 0;
    char notice[42]{};
    QuotaRow quota{};
};
void beginScreen();
void renderScreen(const ScreenState &state);
