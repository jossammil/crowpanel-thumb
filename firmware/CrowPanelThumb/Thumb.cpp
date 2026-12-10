#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <string.h>
#include "Link.h"
#include "PanelState.h"
#include "Remote.h"

namespace {
constexpr uint8_t touchAddress = 0x15, encoderA = 45, encoderB = 42, encoderSwitch = 41;
constexpr uint16_t playPause = 0xCD, rewind = 0xB4, fastForward = 0xB3;
constexpr uint16_t nextTrack = 0xB5, previousTrack = 0xB6, louder = 0xE9, quieter = 0xEA;
// Keyboard-page media keys, flagged for the keyboard report (Linux / Android Automotive mapping).
constexpr uint16_t keyFlag = 0x8000, keyPlay = 0xE8, keyPrevious = 0xEA, keyNext = 0xEB, keyLouder = 0xED, keyQuieter = 0xEE;
constexpr uint32_t sleepAfterMs = 180000;
Preferences storage;
int settings[SettingCount]{};
Profile profile = Profile::Mac;
Page page = Page::Home;
Link hostLink = Link::None, companion = Link::None;
TouchTracker touch;
QuotaRow quotas[maxQuotaRows]{}, incomingQuotas[maxQuotaRows]{};
bool quotaSeen[maxQuotaRows]{};
bool needNeutral = true, touchDown = false, waitForKnob = true, workspace = false;
bool carTest = false, musicPlaying = false, workspaceAvailable = false;
uint32_t companionAt = 0, mediaAt = 0, alertUntil = 0, noticeUntil = 0;
uint32_t wallClock = 0, clockAt = 0, deferredAlertUntil = 0;
int menuIndex = 0, settingsIndex = 0, editingValue = 0, quotaIndex = 0;
int editing = 0;
char notice[42]{};
uint16_t pendingMedia[20]{};
uint8_t mediaHead = 0, mediaCount = 0;
bool mediaHeld = false;
bool knobHeld = false, fineUsed = false;
uint32_t lastActivity = 0;

bool until(uint32_t deadline) { return deadline && static_cast<int32_t>(deadline - millis()) > 0; }
int wrap(int value, int count) { return (value + count) % count; }
uint8_t encoderState() { return (digitalRead(encoderA) << 1) | digitalRead(encoderB); }
bool hondaEnabled() { return settings[CarPlay] || settings[CarPrevious] || settings[CarNext] || settings[CarLouder] || settings[CarQuieter]; }
uint32_t nowEpoch() { return wallClock ? wallClock + (millis() - clockAt) / 1000 : 0; }
// The Honda can be driven with consumer-page or keyboard-page media keys.
uint16_t media(uint16_t consumer, uint16_t key) {
    return profile == Profile::Honda && settings[HondaKeys] ? (keyFlag | key) : consumer;
}
void configureTouch() {
    touch.configure(settings[North], settings[Pointer]);
    touch.configureGestures(settings[RightClick], settings[FineGain], settings[RimScroll],
                            settings[Scroll] * (settings[Reverse] ? -1 : 1));
}
void say(const char *text) {
    snprintf(notice, sizeof(notice), "%s", text);
    noticeUntil = millis() + 2300;
}

void clearInput() {
    if (hostLink != Link::None) {
        sendMouse(hostLink, {false, 0, 0, 0});
        if (mediaHeld && mediaCount) {
            if (pendingMedia[mediaHead] & keyFlag) sendKey(hostLink, 0);
            else sendConsumer(hostLink, 0);
        }
    }
    touch.reset(touchDown);
    needNeutral = true;
    mediaHead = mediaCount = 0;
    mediaHeld = false;
    waitForKnob = true;
}

void prepareTouch() {
    pinMode(1, OUTPUT); digitalWrite(1, HIGH);
    pinMode(40, OUTPUT); digitalWrite(40, LOW);
    pinMode(17, OUTPUT); digitalWrite(17, LOW);  // ring power, leave off
    rgbLedWrite(48, 0, 0, 0);
    pinMode(13, OUTPUT); digitalWrite(13, HIGH);
    delay(25); digitalWrite(13, LOW);
    delay(10); digitalWrite(13, HIGH); delay(60);
    Wire.begin(6, 7, 100000);
    Wire.setTimeOut(12);
    Wire.beginTransmission(touchAddress);
    Wire.write(0xFE); Wire.write(1); Wire.endTransmission();
}

bool readTouch(TouchPoint &point) {
    Wire.beginTransmission(touchAddress); Wire.write(0x02);
    if (Wire.endTransmission(false) || Wire.requestFrom(touchAddress, uint8_t{5}) != 5) return false;
    const uint8_t fingers = Wire.read() & 0x0F;
    const uint8_t xHigh = Wire.read(), xLow = Wire.read(), yHigh = Wire.read(), yLow = Wire.read();
    if (!fingers || (xHigh >> 6) == 1) { point = {}; return true; }
    const int16_t x = ((xHigh & 15) << 8) | xLow, y = ((yHigh & 15) << 8) | yLow;
    if (fingers != 1 || x > 360 || y > 360) return false;
    point = {true, x, y};
    return true;
}

void reportSetting(SettingID id) {
    char line[48];
    snprintf(line, sizeof(line), "CFG\t%s\t%d", settingsList[id].id, settings[id]);
    sendMessage(companion, line);
}

void storeSetting(SettingID id, int value) {
    if (settings[id] == value) return;
    settings[id] = value;
    storage.putInt(settingsList[id].id, value);
    if (id == North || id == Pointer || id == QuestKeys || id == Dark) clearInput();
    if (id == North || id == Pointer || id == Scroll || id == Reverse || id == RimScroll || id == RightClick || id == FineGain)
        configureTouch();
    if (id == Dark && !value && until(deferredAlertUntil)) {
        deferredAlertUntil = 0;
        alertUntil = millis() + 6500;
    }
    if (id == Aerospace && value != 1) workspace = false;
    reportSetting(id);
}

void choose(Profile target, bool test = false) {
    const bool testingPreviously = carTest;
    clearInput();
    if (profile != target) {
        companion = Link::None;
        companionAt = alertUntil = 0;
        workspaceAvailable = musicPlaying = false;
    }
    profile = target;
    carTest = test;
    workspace = false;
    if (!test) storage.putUChar("profile", static_cast<uint8_t>(target));
    page = Page::Home;
    selectTarget(target, test && !testingPreviously);
}

bool number(const char *str, long &value, long minimum, long maximum) {
    if (!str || !*str) return false;
    char *end = nullptr;
    value = strtol(str, &end, 10);
    return !*end && value >= minimum && value <= maximum;
}

void readMessage(Link port, char *line) {
    if (profile != Profile::Mac || (hostLink == Link::Usb && port != Link::Usb)) return;
    if (port == Link::Bluetooth && !pairedTarget()) return;
    char *save = nullptr;
    const char *version = strtok_r(line, "\t", &save);
    const char *verb = strtok_r(nullptr, "\t", &save);
    if (!version || strcmp(version, wireVersion) || !verb) return;
    if (!strcmp(verb, "HELLO")) {
        companion = port;
        companionAt = millis();
        sendMessage(port, "READY");
        for (int i = 0; i < SettingCount; ++i) reportSetting(static_cast<SettingID>(i));
        return;
    }
    if (port != companion) return;
    if (!strcmp(verb, "STATE")) {
        long epoch, aero, playing;
        const char *time = strtok_r(nullptr, "\t", &save);
        const char *available = strtok_r(nullptr, "\t", &save);
        const char *music = strtok_r(nullptr, "\t", &save);
        if (number(time, epoch, 0, 2147483647) && number(available, aero, 0, 1) && number(music, playing, 0, 1)) {
            wallClock = epoch; clockAt = companionAt = millis();
            workspaceAvailable = aero; musicPlaying = playing;
            if (!aero) workspace = false;
            sendMessage(port, "PONG");
        }
    } else if (!strcmp(verb, "SET")) {
        const char *key = strtok_r(nullptr, "\t", &save);
        const char *raw = strtok_r(nullptr, "\t", &save);
        if (!key) return;
        for (int i = 0; i < SettingCount; ++i) {
            const auto &item = settingsList[i];
            long value;
            if (!strcmp(key, item.id) && number(raw, value, item.low, item.high)) {
                if (settings[i] != value) storeSetting(static_cast<SettingID>(i), value);
                else reportSetting(static_cast<SettingID>(i));
                break;
            }
        }
    } else if (!strcmp(verb, "QBEGIN")) {
        for (bool &seen : quotaSeen) seen = false;
    } else if (!strcmp(verb, "Q")) {
        long index, percent, reset, observed, amount = -1;
        const char *rawIndex = strtok_r(nullptr, "\t", &save);
        const char *provider = strtok_r(nullptr, "\t", &save);
        const char *window = strtok_r(nullptr, "\t", &save);
        const char *rawPercent = strtok_r(nullptr, "\t", &save);
        const char *rawReset = strtok_r(nullptr, "\t", &save);
        const char *rawObserved = strtok_r(nullptr, "\t", &save);
        const char *rawAmount = strtok_r(nullptr, "\t", &save);
        if (rawAmount && !number(rawAmount, amount, 0, 2147483647)) amount = -1;
        if (provider && window && number(rawIndex, index, 0, maxQuotaRows - 1)
            && number(rawPercent, percent, -1, 100) && number(rawReset, reset, 0, 2147483647)
            && number(rawObserved, observed, 0, 2147483647)) {
            auto &q = incomingQuotas[index];
            snprintf(q.provider, sizeof(q.provider), "%s", provider);
            snprintf(q.window, sizeof(q.window), "%s", window);
            q.percent = percent; q.amount = amount; q.reset = reset; q.observed = observed;
            quotaSeen[index] = true;
        }
    } else if (!strcmp(verb, "QEND")) {
        for (int i = 0; i < maxQuotaRows; ++i) quotas[i] = quotaSeen[i] ? incomingQuotas[i] : QuotaRow{};
    } else if (!strcmp(verb, "ALERT")) {
        if (settings[Dark]) deferredAlertUntil = millis() + 900000;
        else alertUntil = millis() + 6500;
    } else if (!strcmp(verb, "WIFI")) {
        const char *ssid = strtok_r(nullptr, "\t", &save);
        const char *password = strtok_r(nullptr, "\t", &save);
        const bool saved = remoteSaveWifi(ssid, password ? password : "");
        sendMessage(port, saved ? "WIFI\tok" : "WIFI\tinvalid");
        say(saved ? "Wi-Fi saved" : "Wi-Fi not saved");
    } else if (!strcmp(verb, "AERO_OFF")) {
        workspace = false;
        say("AeroSpace unavailable; scrolling");
    }
}

void queueMedia(uint16_t code) {
    if (hostLink == Link::None || mediaCount >= std::size(pendingMedia)) return;
    pendingMedia[(mediaHead + mediaCount) % std::size(pendingMedia)] = code;
    ++mediaCount;
}

void flushMedia(uint32_t now) {
    if (!mediaCount || now - mediaAt < 22) return;
    const uint16_t code = pendingMedia[mediaHead];
    // A host that ignores this report style would otherwise hold up every key behind it.
    if (!mediaHeld && !canSendMedia(hostLink, code & keyFlag)) {
        --mediaCount; mediaHead = (mediaHead + 1) % std::size(pendingMedia);
        return;
    }
    const bool sent = code & keyFlag ? sendKey(hostLink, mediaHeld ? 0 : code & 0xFF)
                                    : sendConsumer(hostLink, mediaHeld ? 0 : code);
    if (!sent) return;
    if (mediaHeld) { --mediaCount; mediaHead = (mediaHead + 1) % std::size(pendingMedia); }
    mediaHeld = !mediaHeld;
    mediaAt = now;
}

void openMenu() {
    if (remoteBusy()) return;
    if (page == Page::Network) remoteStop();
    clearInput();
    page = Page::Menu;
    menuIndex = profile == Profile::Mac ? (settings[Dark] ? MenuDark : MenuMac)
        : profile == Profile::Quest ? MenuQuest : profile == Profile::Phone ? MenuPhone : MenuHonda;
}

void openNetwork(RemoteMode mode) {
    clearInput();
    page = Page::Network;
    remoteStart(mode);
}

void pressKnob() {
    if (page == Page::Menu) {
        switch (menuIndex) {
            case MenuMac: storeSetting(Dark, 0); choose(Profile::Mac); break;
            case MenuDark: storeSetting(Dark, 1); choose(Profile::Mac); break;
            case MenuQuotas: page = Page::Quotas; quotaIndex = 0; break;
            case MenuNorth: page = Page::North; break;
            case MenuSettings: page = Page::Settings; settingsIndex = 0; break;
            case MenuQuest: choose(Profile::Quest); break;
            case MenuPhone: choose(Profile::Phone); break;
            case MenuHonda: if (hondaEnabled()) choose(Profile::Honda); else say("Mark working Honda keys in Settings"); break;
            case MenuHondaTest: choose(Profile::Honda, true); say("Parked test only"); break;
            case MenuPair: clearInput(); selectTarget(profile, true); say("Pair CrowPanel Thumb now"); break;
            case MenuWifiSetup: openNetwork(RemoteMode::Portal); break;
            case MenuWebSettings: openNetwork(RemoteMode::Web); break;
            case MenuUpdate: openNetwork(RemoteMode::Update); break;
            case MenuReturn: page = Page::Home; clearInput(); break;
        }
        return;
    }
    if (page == Page::Settings) {
        if (settingsIndex == SettingCount) page = Page::Menu;
        else { editing = settingsIndex; editingValue = settings[editing]; page = Page::Edit; }
    } else if (page == Page::Edit) {
        storeSetting(static_cast<SettingID>(editing), editingValue); page = Page::Settings;
    } else if (page == Page::North || page == Page::Quotas) {
        page = Page::Menu;
    } else if (page == Page::Network) {
        if (remoteAwaitingConfirm()) remoteConfirm();
        else if (!remoteBusy()) { remoteStop(); page = Page::Menu; }
    } else if (profile == Profile::Mac) {
        if (settings[Aerospace] == 2) { queueMedia(playPause); return; }
        if (settings[Aerospace] == 1 && workspaceAvailable) {
            workspace = !workspace;
            say(workspace ? "AeroSpace workspaces" : "Scroll wheel");
        } else workspace = false;
    } else if (profile == Profile::Quest) {
        queueMedia(settings[QuestKeys] ? (0x8000 | 0x0E) : playPause);  // K
    } else if (profile == Profile::Phone || carTest || settings[CarPlay]) {
        queueMedia(media(playPause, keyPlay));
    }
}

void turnKnob(int shift, bool held, uint32_t interval) {
    if (page == Page::Menu) { menuIndex = wrap(menuIndex + shift, menuCount); return; }
    if (page == Page::Settings) { settingsIndex = wrap(settingsIndex + shift, SettingCount + 1); return; }
    if (page == Page::Edit) {
        const auto &s = settingsList[editing];
        editingValue = std::clamp(editingValue + shift * s.step, s.low, s.high);
        return;
    }
    if (page == Page::North) return;
    if (page == Page::Network) { remoteDecline(); return; }
    if (page == Page::Quotas) {
        for (int i = 0; i < maxQuotaRows; ++i) {
            quotaIndex = wrap(quotaIndex + shift, maxQuotaRows);
            if (quotas[quotaIndex].provider[0]) break;
        }
        return;
    }
    if (profile == Profile::Mac) {
        if (workspace && workspaceAvailable) {
            if (sendMessage(companion, shift > 0 ? "WORKSPACE\tnext" : "WORKSPACE\tprev")) return;
            workspace = false;
        }
        if (hostLink != Link::None && !needNeutral) touch.scroll(shift * (settings[Reverse] ? -1 : 1) * scrollStep(interval, settings[Scroll]));
    } else if (profile == Profile::Quest) {
        if (settings[QuestKeys]) queueMedia(0x8000 | (shift > 0 ? 0x0F : 0x0D));  // L/J
        else queueMedia(shift > 0 ? fastForward : rewind);
    } else if (held && (profile == Profile::Phone || carTest || settings[shift > 0 ? CarNext : CarPrevious])) {
        queueMedia(shift > 0 ? media(nextTrack, keyNext) : media(previousTrack, keyPrevious));
    } else if (!held && (profile == Profile::Phone || carTest || settings[shift > 0 ? CarLouder : CarQuieter])) {
        queueMedia(shift > 0 ? media(louder, keyLouder) : media(quieter, keyQuieter));
    }
}

void inspectTouch(uint32_t now) {
    static uint32_t sampleAt = 0, lastRead = 0;
    if (now - sampleAt < 8) return;
    sampleAt = now;
    TouchPoint point{};
    if (!readTouch(point)) {
        if (now - lastRead >= 120) touchDown = false;
        return;
    }
    lastRead = now;
    if (page == Page::North && point.down && !touchDown) {
        const int heading = headingFromTouch(point.x, point.y);
        if (heading >= 0) { storeSetting(North, heading); page = Page::Menu; say("North saved"); }
    }
    touchDown = point.down;
    if (point.down) lastActivity = now;
    if (profile == Profile::Mac && page == Page::Home && hostLink != Link::None && !needNeutral) {
        touch.update(point, now, knobHeld);
        if (knobHeld && touch.sliding()) fineUsed = true;  // knob was a precision modifier, not a press
    }
}

void pollKnob(uint32_t now) {
    static RotaryScroll encoder(encoderState());
    static bool raw = false, stable = false, consumed = false;
    static uint32_t edge = 0, pressedAt = 0, lastTurn = 0;
    const bool down = digitalRead(encoderSwitch) == LOW;
    knobHeld = stable && !waitForKnob;
    if (down) lastActivity = now;
    if (down != raw) { edge = now; raw = down; }
    if (now - edge >= 12 && stable != raw) {
        stable = raw;
        if (stable) { pressedAt = now; consumed = false; fineUsed = false; }
        else if (!waitForKnob && !consumed && !fineUsed) pressKnob();
    }
    if (!raw && !stable) waitForKnob = false;
    const int shift = encoder.update(encoderState());
    if (shift) {
        lastActivity = now;
        if (raw || stable) consumed = true;
        turnKnob(shift, raw || stable, now - lastTurn);
        lastTurn = now;
    }
    // Holding the knob opens the menu, thumb on the glass or not, unless it was
    // turned or used as the fine-pointer modifier.
    if (stable && !waitForKnob && !consumed && !fineUsed && now - pressedAt >= 680) {
        consumed = true;
        openMenu();
    }
}

void updateDisplay(uint32_t now) {
    static uint32_t drawnAt = 0;
    if (now - drawnAt < 70) return;
    drawnAt = now;
    ScreenState s{};
    s.page = page; s.profile = profile; s.north = settings[North];
    s.brightness = page == Page::Edit && editing == Bright ? editingValue : settings[Bright];
    s.pairing = isPairing(); s.linked = hostLink != Link::None;
    s.lit = page != Page::Home || s.pairing || carTest
        || (profile == Profile::Mac && !settings[Dark]) || profile == Profile::Quest || profile == Profile::Phone;
    s.workspace = workspace; s.playing = musicPlaying && companion != Link::None;
    s.alert = !settings[Dark] && until(alertUntil);
    s.time = nowEpoch();
    s.locked = touch.dragLocked();
    s.hondaKeys = settings[HondaKeys];
    s.testing = carTest;
    s.channels = hostChannels();
    s.sleepy = now - lastActivity > sleepAfterMs && !s.playing && !s.alert;
    for (const auto &q : quotas) {
        const bool current = !q.reset || !s.time || q.reset > s.time;
        if (q.provider[0] && current && q.percent >= 0 && q.percent <= 20) s.lowQuota = true;
    }
    if (page == Page::Network) remoteStatus(s.net, s.progress);
    s.index = page == Page::Menu ? menuIndex : page == Page::Edit ? editing : settingsIndex;
    s.value = editingValue;
    if (page == Page::Quotas) {
        s.quota = quotas[quotaIndex];
        if (s.quota.reset && s.time >= s.quota.reset) s.quota.percent = s.quota.amount = -1;
        if (!s.quota.provider[0]) snprintf(s.quota.provider, sizeof(s.quota.provider), "Mac companion");
    }
    if (until(noticeUntil)) snprintf(s.notice, sizeof(s.notice), "%s", notice);
    else if (s.locked && page == Page::Home) snprintf(s.notice, sizeof(s.notice), "Drag locked: tap to release");
    else if (pairedTarget() && hostLink == Link::None && profile != Profile::Mac)
        snprintf(s.notice, sizeof(s.notice), "Paired; host has no HID reports");
    renderScreen(s);
}
}

void setup() {
    storage.begin("thumb2", false);
    for (int i = 0; i < SettingCount; ++i) {
        const auto &setting = settingsList[i];
        settings[i] = std::clamp<int>(storage.getInt(setting.id, setting.initial), setting.low, setting.high);
    }
    profile = static_cast<Profile>(std::min<uint8_t>(storage.getUChar("profile", 0), profileCount - 1));
    if (profile == Profile::Honda && !hondaEnabled()) profile = Profile::Mac;
    pinMode(encoderA, INPUT_PULLUP); pinMode(encoderB, INPUT_PULLUP); pinMode(encoderSwitch, INPUT_PULLUP);
    configureTouch();
    prepareTouch();
    beginScreen();
    startLinks(storage, profile);
    remoteBegin({[](int i) { return settings[i]; },
                 [](int i, int value) { storeSetting(static_cast<SettingID>(i), value); }});
}

void loop() {
    pumpLinks(readMessage);
    const uint32_t now = millis();
    const Link desired = pointerLink(profile);
    if (desired != hostLink) {
        clearInput(); hostLink = desired;
        if (hostLink == Link::Usb && companion == Link::Bluetooth) { companion = Link::None; workspaceAvailable = false; workspace = false; }
    }
    if (companion != Link::None && now - companionAt > 7500) {
        companion = Link::None; workspace = workspaceAvailable = musicPlaying = false;
    }
    inspectTouch(now);
    pollKnob(now);
    touch.tick(now);
    static uint32_t sentAt = 0;
    if (profile == Profile::Mac && hostLink != Link::None && now - sentAt >= 10) {
        const auto report = needNeutral ? MouseFrame{false, 0, 0, 0} : touch.frame();
        if ((needNeutral || touch.pending()) && sendMouse(hostLink, report)) {
            sentAt = now;
            touch.delivered(report);
            if (needNeutral) { touch.reset(touchDown); needNeutral = false; }
        } else if (hostLink == Link::Usb) touch.dropMovement();
    }
    flushMedia(now);
    remoteLoop(now);
    updateDisplay(now);
    delay(1);
}
