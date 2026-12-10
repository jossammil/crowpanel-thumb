#include "Link.h"

#include <atomic>
#include <cstring>
#include <BLEDevice.h>
#include <BLEHIDDevice.h>
#include <host/ble_hs_mbuf.h>
#include <BLESecurity.h>
#include <USB.h>
#include <USBCDC.h>
#include <USBHIDConsumerControl.h>
#include <USBHIDKeyboard.h>
#include <USBHIDMouse.h>

namespace {
constexpr uint16_t noConnection = UINT16_MAX;
constexpr size_t lineCapacity = 192;
constexpr size_t sliceSize = 20;  // fits the default ATT MTU
constexpr char deviceName[] = "CrowPanel Thumb";
constexpr const char *bondKeys[] = {"macPeer", "questPeer", "hondaPeer", "phonePeer"};
uint8_t reportMap[] = {
    // Relative mouse, three buttons, X/Y and wheel.
    0x05,1,0x09,2,0xA1,1,0x85,1,0x09,1,0xA1,0,
    0x05,9,0x19,1,0x29,3,0x15,0,0x25,1,0x75,1,0x95,3,0x81,2,
    0x75,5,0x95,1,0x81,3,0x05,1,0x09,0x30,0x09,0x31,0x09,0x38,
    0x15,0x81,0x25,0x7f,0x75,8,0x95,3,0x81,6,0xC0,0xC0,
    // Consumer control, single usage.
    0x05,0x0c,0x09,1,0xA1,1,0x85,2,0x15,0,0x26,0xff,3,
    0x19,0,0x2a,0xff,3,0x75,16,0x95,1,0x81,0,0xC0,
    // Boot-format keyboard report carried over the report characteristic. The key
    // array covers 0x00-0xFF so the media keys at 0xE8-0xEE (mapped by Linux and
    // Android Automotive) can be sent for head units that only accept keyboards.
    0x05,1,0x09,6,0xA1,1,0x85,3,0x05,7,0x19,0xe0,0x29,0xe7,
    0x15,0,0x25,1,0x75,1,0x95,8,0x81,2,0x75,8,0x95,1,0x81,3,
    0x19,0,0x29,0xff,0x15,0,0x26,0xff,0,0x75,8,0x95,6,0x81,0,0xC0,
};

USBCDC serialLink;
USBHIDMouse mouse;
USBHIDConsumerControl consumer;
USBHIDKeyboard keyboard;
USBHID endpoint;
BLEServer *server = nullptr;
BLECharacteristic *reports[3]{}, *tx = nullptr;
QueueHandle_t incoming = nullptr, events = nullptr, outgoing[2]{};
struct Chunk { uint8_t count; uint8_t bytes[sliceSize]; };
struct Event { enum Kind { Connect, Auth, Disconnect } kind; ble_gap_conn_desc connection; int status; };
struct Line { char chars[lineCapacity]; };
struct Pipe { Line line{}; size_t position = 0; bool discard = false; };
Pipe receive[2], transmit[2];
std::atomic<uint16_t> allowedHandle{noConnection};
std::atomic<uint8_t> subscriptions{0};
uint16_t connecting = noConnection;
uint32_t pairUntil = 0, connectionSince = 0;
Profile selected = Profile::Mac;
Preferences *prefs = nullptr;
bool startAdvertise = false;
BLEUUID hidUuid;

class ServerCallbacks : public BLEServerCallbacks {
    void onConnect(BLEServer *, ble_gap_conn_desc *connection) override {
        const Event event{Event::Connect, *connection, 0};
        xQueueSend(events, &event, 0);
    }
    void onDisconnect(BLEServer *, ble_gap_conn_desc *connection) override {
        const Event event{Event::Disconnect, *connection, 0};
        allowedHandle = noConnection;
        subscriptions = 0;
        xQueueSend(events, &event, 0);
    }
};
class SecurityCallbacks : public BLESecurityCallbacks {
    void onAuthenticationComplete(ble_gap_conn_desc *connection, int status) override {
        if (!connection) return;
        const Event event{Event::Auth, *connection, status};
        xQueueSend(events, &event, 0);
    }
};
class CharacteristicCallbacks : public BLECharacteristicCallbacks {
    void onSubscribe(BLECharacteristic *item, ble_gap_conn_desc *, uint16_t value) override {
        for (size_t i = 0; i < 4; ++i) {
            if (item != (i == 3 ? tx : reports[i])) continue;
            if (value & 1) subscriptions.fetch_or(1u << i);
            else subscriptions.fetch_and(~(1u << i));
            break;
        }
    }
    void onWrite(BLECharacteristic *item, ble_gap_conn_desc *connection) override {
        if (!connection || connection->conn_handle != allowedHandle || !connection->sec_state.encrypted) return;
        const auto value = item->getValue();
        if (value.length() > sliceSize) return;
        Chunk chunk{};
        chunk.count = value.length();
        std::memcpy(chunk.bytes, value.c_str(), chunk.count);
        xQueueSend(incoming, &chunk, 0);
    }
};
ServerCallbacks serverCallbacks;
SecurityCallbacks securityCallbacks;
CharacteristicCallbacks characteristicCallbacks;

constexpr int index(Link link) { return link == Link::Usb ? 0 : 1; }

void ingest(Link link, char c, LineHandler handler) {
    auto &pipe = receive[index(link)];
    if (c == '\r') return;
    if (c == '\n') {
        if (!pipe.discard && pipe.position) {
            pipe.line.chars[pipe.position] = '\0';
            handler(link, pipe.line.chars);
        }
        pipe.position = 0;
        pipe.discard = false;
    } else if (pipe.position < lineCapacity - 1 && (c == '\t' || (c >= 32 && c <= 126))) {
        pipe.line.chars[pipe.position++] = c;
    } else {
        pipe.discard = true;
    }
}

bool btOutput(int bit) {
    return allowedHandle != noConnection && (subscriptions.load() & (1 << bit));
}

bool notifyActive(BLECharacteristic *characteristic, const void *data, size_t length) {
    const uint16_t connection = allowedHandle;
    if (connection == noConnection || !characteristic) return false;
    auto *packet = ble_hs_mbuf_from_flat(data, length);
    if (!packet) return false;
    // NimBLE owns the buffer on both success and failure. Only advance the
    // message or gesture after the stack has accepted the notification.
    return ble_gatts_notify_custom(connection, characteristic->getHandle(), packet) == 0;
}

void flush(Link link) {
    const int i = index(link);
    auto &pipe = transmit[i];
    if (link == Link::Usb && !static_cast<bool>(serialLink)) return;
    if (link == Link::Bluetooth && !btOutput(3)) return;
    if (!pipe.position && !pipe.line.chars[0]) xQueueReceive(outgoing[i], &pipe.line, 0);
    const char *data = pipe.line.chars + pipe.position;
    const size_t bytes = std::min(sliceSize, std::strlen(data));
    if (!bytes) return;
    if (link == Link::Usb) {
        if (serialLink.availableForWrite() < static_cast<int>(bytes)) return;
        pipe.position += serialLink.write(reinterpret_cast<const uint8_t *>(data), bytes);
    } else if (notifyActive(tx, data, bytes)) {
        pipe.position += bytes;
    }
    if (!pipe.line.chars[pipe.position]) pipe = {};
}

void startBluetooth() {
    if (!BLEDevice::init(deviceName)) return;
    BLESecurity::setCapability(BLE_HS_IO_NO_INPUT_OUTPUT);
    BLESecurity::setAuthenticationMode(ESP_LE_AUTH_REQ_SC_BOND);
    BLESecurity::setForceAuthentication(true);
    BLEDevice::setSecurityCallbacks(&securityCallbacks);
    server = BLEDevice::createServer();
    server->setCallbacks(&serverCallbacks);
    static BLEHIDDevice hid(server);
    for (size_t i = 0; i < 3; ++i) {
        const uint8_t zeros[8]{};
        reports[i] = hid.inputReport(i + 1);
        reports[i]->setCallbacks(&characteristicCallbacks);
        reports[i]->setValue(zeros, i == 0 ? 4 : i == 1 ? 2 : 8);
    }
    if (auto *manufacturer = hid.manufacturer()) manufacturer->setValue(deviceName);
    hid.hidInfo(0, 0x02);
    hid.reportMap(reportMap, sizeof(reportMap));
    auto *service = server->createService(companionService);
    auto *rx = service->createCharacteristic(companionWrite, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_ENC);
    rx->setCallbacks(&characteristicCallbacks);
    tx = service->createCharacteristic(companionNotify, BLECharacteristic::PROPERTY_NOTIFY);
    tx->setCallbacks(&characteristicCallbacks);
    service->start();
    hid.startServices();
    hidUuid = hid.hidService()->getUUID();
    startAdvertise = true;
}

// Car and phone hosts see a keyboard; the Mac and Quest see a mouse.
void describeAdvertising(Profile profile) {
    auto *advertising = BLEDevice::getAdvertising();
    BLEAdvertisementData primary, response;
    primary.setFlags(0x06);
    primary.setAppearance(profile == Profile::Honda || profile == Profile::Phone ? HID_KEYBOARD : HID_MOUSE);
    primary.setCompleteServices(hidUuid);
    primary.setCompleteServices(BLEUUID(companionService));
    response.setName(deviceName);
    advertising->setAdvertisementData(primary);
    advertising->setScanResponseData(response);
    advertising->setScanResponse(true);
}

void pumpBluetooth() {
    if (!server) return;
    const uint32_t now = millis();
    if (pairUntil && static_cast<int32_t>(now - pairUntil) >= 0) {
        pairUntil = 0;
        if (connecting == noConnection) { BLEDevice::getAdvertising()->stop(); startAdvertise = true; }
    }
    Event event{};
    while (xQueueReceive(events, &event, 0)) {
        const auto &peer = event.connection;
        if (event.kind == Event::Disconnect) {
            if (connecting == peer.conn_handle) connecting = noConnection;
            xQueueReset(incoming);
            xQueueReset(outgoing[1]);
            receive[1] = transmit[1] = {};
            startAdvertise = true;
        } else if (event.kind == Event::Connect) {
            connecting = peer.conn_handle;
            connectionSince = now;
        } else if (connecting == peer.conn_handle && event.status != 0) {
            server->disconnect(connecting);
        }
    }
    if (connecting != noConnection && allowedHandle == noConnection) {
        ble_gap_conn_desc peer{};
        // Pairing can notify encryption before NimBLE has persisted the bond.
        if (ble_gap_conn_find(connecting, &peer) == 0 && peer.sec_state.encrypted && peer.sec_state.bonded) {
            const auto key = bondKeys[static_cast<int>(selected)];
            ble_addr_t stored{};
            const bool matched = prefs->getBytesLength(key) == sizeof(stored)
                && prefs->getBytes(key, &stored, sizeof(stored)) == sizeof(stored)
                && ble_addr_cmp(&stored, &peer.peer_id_addr) == 0;
            const bool accepted = matched || (pairUntil
                && prefs->putBytes(key, &peer.peer_id_addr, sizeof(peer.peer_id_addr)) == sizeof(peer.peer_id_addr));
            if (accepted) { allowedHandle = peer.conn_handle; pairUntil = 0; }
            else server->disconnect(connecting);
        }
    }
    if (connecting != noConnection && allowedHandle == noConnection && now - connectionSince > 8000) {
        server->disconnect(connecting);
        connectionSince = now;
    }
    if (startAdvertise && connecting == noConnection) {
        auto *advertising = BLEDevice::getAdvertising();
        describeAdvertising(selected);
        const auto key = bondKeys[static_cast<int>(selected)];
        ble_addr_t peer{};
        const bool saved = prefs->getBytesLength(key) == sizeof(peer)
            && prefs->getBytes(key, &peer, sizeof(peer)) == sizeof(peer);
        if (pairUntil) {
            advertising->setScanFilter(false, false);
            advertising->start();
        } else if (saved) {
            const bool filtered = ble_gap_wl_set(&peer, 1) == 0;
            advertising->setScanFilter(false, filtered);
            advertising->start();
        }
        startAdvertise = false;
    }
}

bool notifyReport(size_t n, const uint8_t *data, size_t length) {
    if (!btOutput(n)) return false;
    return notifyActive(reports[n], data, length);
}
}

void startLinks(Preferences &storage, Profile profile) {
    prefs = &storage;
    selected = profile;
    incoming = xQueueCreate(16, sizeof(Chunk));
    events = xQueueCreate(12, sizeof(Event));
    for (auto &queue : outgoing) queue = xQueueCreate(18, sizeof(Line));
    USB.productName(deviceName);
    USB.usbPower(500);
    serialLink.begin(115200);
    serialLink.setTxTimeoutMs(0);
    serialLink.enableReboot(false);
    mouse.begin(); consumer.begin(); keyboard.begin();
    USB.begin();
    startBluetooth();
}

void selectTarget(Profile profile, bool pairing) {
    if (profile == selected && !pairing) return;
    selected = profile;
    pairUntil = pairing ? millis() + 60000 : 0;
    allowedHandle = noConnection;
    subscriptions = 0;
    if (server && connecting != noConnection) server->disconnect(connecting);
    else if (server) { BLEDevice::getAdvertising()->stop(); startAdvertise = true; }
}

void pumpLinks(LineHandler handler) {
    pumpBluetooth();
    Chunk chunk{};
    while (xQueueReceive(incoming, &chunk, 0)) {
        for (uint8_t i = 0; i < chunk.count; ++i) ingest(Link::Bluetooth, chunk.bytes[i], handler);
    }
    for (int i = 0; i < 192 && serialLink.available(); ++i) ingest(Link::Usb, serialLink.read(), handler);
    static uint32_t lastFlush = 0;
    if (millis() - lastFlush >= 8) {
        flush(Link::Usb); flush(Link::Bluetooth);
        lastFlush = millis();
    }
}

Link pointerLink(Profile profile) {
    if (profile == Profile::Mac && USB) return Link::Usb;
    if (profile == Profile::Mac) return btOutput(0) ? Link::Bluetooth : Link::None;
    return btOutput(1) || btOutput(2) ? Link::Bluetooth : Link::None;
}
bool isPairing() { return pairUntil != 0; }
bool canSendMedia(Link link, bool keyboardStyle) {
    if (link == Link::Usb) return endpoint.ready();
    return link == Link::Bluetooth && btOutput(keyboardStyle ? 2 : 1);
}
uint8_t hostChannels() { return allowedHandle != noConnection ? (subscriptions.load() & 7) : 0; }
bool pairedTarget() { return allowedHandle != noConnection; }

bool sendMouse(Link link, MouseFrame frame) {
    const uint8_t button = frame.buttons & 7;
    if (link == Link::Usb && endpoint.ready()) {
        const hid_mouse_report_t report{button, frame.x, frame.y, frame.wheel, 0};
        return mouse.sendReport(report);
    }
    const uint8_t report[]{button, static_cast<uint8_t>(frame.x), static_cast<uint8_t>(frame.y), static_cast<uint8_t>(frame.wheel)};
    return link == Link::Bluetooth && notifyReport(0, report, sizeof(report));
}
bool sendConsumer(Link link, uint16_t action) {
    if (link == Link::Usb && endpoint.ready()) return action ? consumer.press(action) : consumer.release();
    const uint8_t report[]{static_cast<uint8_t>(action), static_cast<uint8_t>(action >> 8)};
    return link == Link::Bluetooth && notifyReport(1, report, sizeof(report));
}
bool sendKey(Link link, uint8_t usage) {
    if (link == Link::Usb && endpoint.ready()) {
        if (usage) return keyboard.pressRaw(usage) != 0;
        keyboard.releaseAll();
        return true;
    }
    const uint8_t report[8]{0, 0, usage};
    return link == Link::Bluetooth && notifyReport(2, report, sizeof(report));
}
bool sendMessage(Link link, const char *message) {
    if (link == Link::None || (link == Link::Usb && !serialLink) || (link == Link::Bluetooth && !btOutput(3))) return false;
    Line line{};
    const int written = snprintf(line.chars, sizeof(line.chars), "%s\t%s\n", wireVersion, message);
    return written > 0 && written < static_cast<int>(sizeof(line.chars)) && xQueueSend(outgoing[index(link)], &line, 0);
}
