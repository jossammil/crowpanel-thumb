#pragma once
#include "PanelState.h"
#include "PointerInput.h"

#include <Arduino.h>
#include <Preferences.h>

enum class Link : uint8_t { None, Usb, Bluetooth };
using LineHandler = void (*)(Link, char *);

void startLinks(Preferences &storage, Profile profile);
void selectTarget(Profile profile, bool pairing);
void pumpLinks(LineHandler handler);
Link pointerLink(Profile profile);
bool isPairing();
bool pairedTarget();
bool sendMouse(Link link, MouseFrame frame);
bool sendConsumer(Link link, uint16_t action);
bool sendKey(Link link, uint8_t usage);
bool sendMessage(Link link, const char *message);
