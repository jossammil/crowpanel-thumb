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
// Whether the host listens to the consumer (media) or keyboard report on this link.
bool canSendMedia(Link link, bool keyboardStyle);
// Bluetooth reports the paired host subscribed to: bit 1 consumer, bit 2 keyboard.
uint8_t hostChannels();
bool sendMessage(Link link, const char *message);
