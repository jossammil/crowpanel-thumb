#pragma once

#include <cstdint>

// Wi-Fi is off except while one of these pages is open.
enum class RemoteMode : uint8_t { Off, Portal, Web, Update };

struct SettingsAccess {
    int (*get)(int index);
    void (*set)(int index, int value);
};

void remoteBegin(SettingsAccess access);
void remoteLoop(uint32_t now);
void remoteStart(RemoteMode mode);
void remoteStop();
bool remoteBusy();            // an image is being written; leaving is not allowed
bool remoteAwaitingConfirm(); // an update was found and is waiting for a knob press
void remoteConfirm();
void remoteDecline();
bool remoteSaveWifi(const char *ssid, const char *password);
void remoteStatus(char lines[4][40], int &progress);
