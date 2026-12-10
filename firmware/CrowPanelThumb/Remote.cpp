#include "Remote.h"

#include <Arduino.h>
#include <algorithm>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include "OtaKey.h"
#include "OtaManifest.h"
#include "PanelState.h"

// Keep a freshly installed image on probation until it has run for a while. If it
// resets first, the bootloader returns to the previous image.
extern "C" bool verifyRollbackLater() { return true; }

namespace {
constexpr char releases[] = "https://github.com/jossammil/crowpanel-thumb/releases";
constexpr uint32_t probationMs = 30000, confirmMs = 120000;

Preferences wifiStore;
WebServer *server = nullptr;
SettingsAccess settings{};
RemoteMode mode = RemoteMode::Off;
SemaphoreHandle_t guard = nullptr;
TaskHandle_t worker = nullptr;
char lines[4][40]{};
int progress = -1;
char code[9]{};
int failures = 0;
uint32_t startedAt = 0;
bool probation = false, serving = false;
volatile bool askConfirm = false, confirmed = false, declined = false, writing = false, stopRequested = false;

void show(const char *a, const char *b = "", const char *c = "", const char *d = "") {
    xSemaphoreTake(guard, portMAX_DELAY);
    const char *text[] = {a, b, c, d};
    for (int i = 0; i < 4; ++i) snprintf(lines[i], sizeof(lines[i]), "%s", text[i]);
    xSemaphoreGive(guard);
}

void setProgress(int value) {
    xSemaphoreTake(guard, portMAX_DELAY);
    progress = value;
    xSemaphoreGive(guard);
}

// Two saved networks, for example home Wi-Fi and a phone hotspot. Slot 0 keeps the
// keys used by 0.3.0 so an existing network carries over.
constexpr int networkSlots = 2;
constexpr const char *ssidKeys[networkSlots] = {"ssid", "ssid2"};
constexpr const char *passKeys[networkSlots] = {"pass", "pass2"};

String readKey(const char *key) { return wifiStore.isKey(key) ? wifiStore.getString(key, "") : String(); }

bool storedNetwork(int slot, String &ssid, String &password) {
    ssid = readKey(ssidKeys[slot]);
    password = readKey(passKeys[slot]);
    return ssid.length() > 0;
}

bool anyNetwork() {
    String ssid, password;
    for (int i = 0; i < networkSlots; ++i) if (storedNetwork(i, ssid, password)) return true;
    return false;
}

bool validNetwork(const char *ssid, const char *password) {
    return ssid && *ssid && strlen(ssid) <= 32 && password && strlen(password) <= 63;
}

bool storeNetwork(int slot, const char *ssid, const char *password) {
    if (!ssid || !*ssid) {
        wifiStore.remove(ssidKeys[slot]);
        wifiStore.remove(passKeys[slot]);
        return true;
    }
    if (!validNetwork(ssid, password) || !wifiStore.putString(ssidKeys[slot], ssid)) return false;
    if (!*password) return wifiStore.remove(passKeys[slot]) || !wifiStore.isKey(passKeys[slot]);
    return wifiStore.putString(passKeys[slot], password) > 0;
}

enum class Join : uint8_t { Joined, NoneSaved, Failed };

// Scan first and try the saved networks that are on the air, strongest first. A
// network missing from the scan still gets a short try: an iPhone hotspot often
// stops advertising until its settings screen is open.
Join joinNetwork() {
    String ssid[networkSlots], password[networkSlots];
    bool saved[networkSlots];
    for (int i = 0; i < networkSlots; ++i) saved[i] = storedNetwork(i, ssid[i], password[i]);
    if (!saved[0] && !saved[1]) return Join::NoneSaved;
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(true);  // shares the radio with Bluetooth
    int rssi[networkSlots] = {INT16_MIN, INT16_MIN};
    const int found = WiFi.scanNetworks(false, true);
    for (int n = 0; n < found; ++n) {
        for (int i = 0; i < networkSlots; ++i) {
            if (saved[i] && WiFi.SSID(n) == ssid[i]) rssi[i] = std::max<int>(rssi[i], WiFi.RSSI(n));
        }
    }
    WiFi.scanDelete();
    int order[networkSlots] = {0, 1};
    if (rssi[1] > rssi[0]) std::swap(order[0], order[1]);
    for (int slot : order) {
        if (!saved[slot] || stopRequested) continue;
        show("Connecting to Wi-Fi", ssid[slot].c_str());
        WiFi.begin(ssid[slot].c_str(), password[slot].c_str());
        const uint32_t start = millis(), limit = rssi[slot] > INT16_MIN ? 15000 : 8000;
        while (WiFi.status() != WL_CONNECTED && millis() - start < limit && !stopRequested) delay(100);
        if (WiFi.status() == WL_CONNECTED) return Join::Joined;
        WiFi.disconnect();
        delay(200);
    }
    return Join::Failed;
}

void showJoinFailure(Join result) {
    if (result == Join::NoneSaved) show("No Wi-Fi saved", "Run Wi-Fi setup", "from the menu first");
    else show("Wi-Fi unavailable", "Saved networks not found", "Open Personal Hotspot", "and try again");
}

void radioOff() {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
}

String escape(const String &text) {
    String out;
    for (char c : text) {
        if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '&') out += "&amp;";
        else if (c == '"') out += "&quot;";
        else out += c;
    }
    return out;
}

bool authorized() {
    if (mode == RemoteMode::Portal) return true;  // the access-point password is the code
    if (failures >= 5) return false;
    if (server->arg("pin") == code) return true;
    if (server->hasArg("pin")) ++failures;
    return false;
}

void sendPage(const char *message = nullptr) {
    String page = F("<!doctype html><html><head><meta name=viewport content='width=device-width,initial-scale=1'>"
                    "<title>CrowPanel Thumb</title><style>body{font:16px -apple-system,sans-serif;margin:20px;max-width:520px}"
                    "label{display:flex;justify-content:space-between;align-items:center;margin:10px 0;gap:12px}"
                    "input,select{font-size:16px;padding:6px;width:150px}button{font-size:17px;padding:10px 18px;margin-top:12px}"
                    "h2{margin-top:28px}.note{color:#666}</style></head><body><h1>CrowPanel Thumb</h1>");
    page += "<p class=note>Firmware " + String(firmwareVersion) + "</p>";
    if (message) page += "<p><b>" + escape(message) + "</b></p>";
    if (!authorized()) {
        page += failures >= 5 ? F("<p>Too many wrong codes. Close and reopen Web settings on the dial.</p>")
                              : F("<form method=post action=/><label>Code on the dial <input name=pin inputmode=numeric autocomplete=off></label><button>Open</button></form>");
        page += F("</body></html>");
        server->send(200, "text/html", page);
        return;
    }
    page += F("<form method=post action=/save>");
    page += "<input type=hidden name=pin value='" + String(code) + "'>";
    if (mode == RemoteMode::Portal) {
        page += F("<h2>Wi-Fi</h2><p class=note>Used only while you check for updates or open Web settings. "
                  "The dial tries whichever saved network it can see, for example home Wi-Fi or your phone's hotspot.</p>");
        for (int i = 0; i < networkSlots; ++i) {
            String ssid, password;
            storedNetwork(i, ssid, password);
            const String n(i);
            page += "<h3>Network " + String(i + 1) + "</h3>";
            page += "<label>Name <input name=ssid" + n + " autocapitalize=off autocorrect=off value=\"" + escape(ssid) + "\"></label>";
            page += "<label>Password <input name=pass" + n + " type=password placeholder='"
                + String(ssid.length() ? "unchanged if blank" : "") + "'></label>";
            if (ssid.length()) page += "<label>Forget this network <input type=checkbox name=forget" + n + " value=1 style='width:auto'></label>";
        }
    }
    page += F("<h2>Controls</h2>");
    for (int i = 0; i < SettingCount; ++i) {
        const auto &s = settingsList[i];
        const int value = settings.get(i);
        page += "<label>" + String(s.label) + " ";
        if (s.high == 1 || i == Aerospace) {
            const char *names[3] = {"Off", "On", ""};
            if (i == Aerospace) { names[1] = "AeroSpace"; names[2] = "Play / pause"; }
            if (i == HondaKeys) { names[0] = "Media keys"; names[1] = "Keyboard keys"; }
            page += "<select name=" + String(s.id) + ">";
            for (int option = s.low; option <= s.high; ++option) {
                page += "<option value=" + String(option) + (option == value ? " selected>" : ">") + names[option] + "</option>";
            }
            page += "</select>";
        } else {
            page += "<input type=number name=" + String(s.id) + " min=" + String(s.low) + " max=" + String(s.high)
                + " step=" + String(s.step) + " value=" + String(value) + ">";
        }
        page += "</label>";
    }
    page += F("<button>Save</button></form></body></html>");
    server->send(200, "text/html", page);
}

void handleSave() {
    if (!authorized()) { sendPage("Enter the code shown on the dial."); return; }
    int changed = 0;
    for (int i = 0; i < SettingCount; ++i) {
        const auto &s = settingsList[i];
        if (!server->hasArg(s.id)) continue;
        const long value = server->arg(s.id).toInt();
        if (value < s.low || value > s.high) continue;
        if (settings.get(i) != value) { settings.set(i, value); ++changed; }
    }
    String message = String(changed) + (changed == 1 ? " setting saved." : " settings saved.");
    for (int i = 0; mode == RemoteMode::Portal && i < networkSlots; ++i) {
        const String n(i);
        const String ssid = server->arg("ssid" + n), password = server->arg("pass" + n);
        String oldSsid, oldPassword;
        storedNetwork(i, oldSsid, oldPassword);
        if (server->hasArg("forget" + n)) {
            if (oldSsid.length() && storeNetwork(i, "", "")) message += " Network " + String(i + 1) + " forgotten.";
        } else if (ssid.length() && (password.length() || ssid != oldSsid)) {
            message += storeNetwork(i, ssid.c_str(), password.c_str()) ? " Network " + String(i + 1) + " saved."
                                                                       : " Network " + String(i + 1) + " not saved.";
        }
    }
    sendPage(message.c_str());
}

void startServer() {
    if (server) return;
    server = new WebServer(80);
    server->on("/", [] { sendPage(); });
    server->on("/save", HTTP_POST, handleSave);
    server->onNotFound([] { server->send(404, "text/plain", "Not found"); });
    server->begin();
    serving = true;
}

void stopServer() {
    if (!server) return;
    server->stop();
    delete server;
    server = nullptr;
    serving = false;
}

void newCode() { snprintf(code, sizeof(code), "%08lu", static_cast<unsigned long>(esp_random() % 100000000UL)); }

bool signatureValid(const char *text, const Manifest &manifest) {
    uint8_t digest[32];
    if (mbedtls_sha256(reinterpret_cast<const unsigned char *>(text), manifest.signedLength, digest, 0)) return false;
    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    int result = mbedtls_pk_parse_public_key(&key, reinterpret_cast<const unsigned char *>(otaPublicKey), sizeof(otaPublicKey));
    if (!result) result = mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, digest, sizeof(digest), manifest.signature, manifest.signatureLength);
    mbedtls_pk_free(&key);
    return result == 0;
}

String hostOf(const String &url) {
    const int start = url.indexOf("://") + 3, end = url.indexOf('/', start);
    return url.substring(start, end < 0 ? url.length() : end);
}

// The HTTP client goes first: its destructor stops the TLS client it points at.
void release(HTTPClient *&http, NetworkClientSecure *&tls) {
    if (http) http->end();
    delete http;
    http = nullptr;
    delete tls;
    tls = nullptr;
}

// Opens url and follows redirects one hop at a time. Each hop gets a fresh TLS client
// and one retry: GitHub sends release files to a second host, and a client reused
// across hosts either asks the wrong server or fails to reconnect. On failure, detail
// names the host and what went wrong, and ram the largest free internal RAM block,
// which every TLS handshake needs about 40 KB of.
int fetch(String url, HTTPClient *&http, NetworkClientSecure *&tls, char detail[40], char ram[40]) {
    int status = HTTPC_ERROR_CONNECTION_REFUSED;
    for (int hop = 0; hop < 5 && !stopRequested; ++hop) {
        String host = hostOf(url);
        const String label = host.startsWith("release-assets") ? String("release-assets") : host;
        for (int attempt = 0; attempt < 2 && !stopRequested; ++attempt) {
            release(http, tls);
            if (attempt) delay(1500);
            snprintf(ram, 40, "Free RAM block %uk",
                     static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
            IPAddress address;
            if (!Network.hostByName(host.c_str(), address)) {
                snprintf(detail, 40, "%s: DNS failed", label.c_str());
                status = HTTPC_ERROR_CONNECTION_REFUSED;
                continue;
            }
            tls = new NetworkClientSecure;
            tls->setInsecure();
            tls->setHandshakeTimeout(30);
            http = new HTTPClient;
            http->setReuse(false);
            http->setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
            http->setConnectTimeout(15000);
            http->setTimeout(15000);
            http->setUserAgent("CrowPanelThumb");
            status = http->begin(*tls, url) ? http->GET() : HTTPC_ERROR_CONNECTION_REFUSED;
            if (status > 0) break;
            char reason[48]{};
            const int tlsError = tls->lastError(reason, sizeof(reason));
            if (tlsError) snprintf(detail, 40, "%s: TLS -0x%04X", label.c_str(), static_cast<unsigned>(-tlsError));
            else snprintf(detail, 40, "%s: error %d", label.c_str(), status);
        }
        if (status <= 0) return status;
        if (status < 300 || status >= 400) {
            if (status != HTTP_CODE_OK) snprintf(detail, 40, "%s answered %d", label.c_str(), status);
            return status;
        }
        String next = http->getLocation();
        if (next.startsWith("/")) next = "https://" + host + next;
        if (!next.startsWith("https://")) {
            snprintf(detail, 40, "%s: bad redirect", label.c_str());
            return HTTPC_ERROR_CONNECTION_REFUSED;
        }
        url = next;
    }
    snprintf(detail, 40, "Too many redirects");
    return HTTPC_ERROR_CONNECTION_REFUSED;
}

void finish() {
    radioOff();
    askConfirm = writing = false;
    worker = nullptr;
    vTaskDelete(nullptr);
}

// Transport security is a convenience here. Authenticity comes from the signed manifest
// and the image hash, so a certificate change on GitHub cannot strand the dial.
void webJoinTask(void *) {
    const Join joined = joinNetwork();
    if (joined != Join::Joined || stopRequested) {
        if (!stopRequested) showJoinFailure(joined);
        radioOff();
        mode = RemoteMode::Off;
    }
    worker = nullptr;
    vTaskDelete(nullptr);
}

void updateTask(void *) {
    show("Connecting to Wi-Fi");
    const Join joined = joinNetwork();
    if (joined != Join::Joined) {
        showJoinFailure(joined);
        finish();
    }
    show("Checking GitHub", "for a new release");
    HTTPClient *http = nullptr;  // heap objects: the task ends with vTaskDelete, not a return
    NetworkClientSecure *tls = nullptr;
    char detail[40]{}, ram[40]{};
    String url = String(releases) + "/latest/download/manifest.txt";
    Manifest manifest;
    String text;
    int status = fetch(url, http, tls, detail, ram);
    if (status != HTTP_CODE_OK || http->getSize() > 2048) {
        if (status == HTTP_CODE_OK) snprintf(detail, sizeof(detail), "Manifest too large");
        release(http, tls);
        show("No release found", detail, "Try again", ram);
        finish();
    }
    text = http->getString();
    release(http, tls);
    if (!parseManifest(text.c_str(), text.length(), manifest) || !signatureValid(text.c_str(), manifest)) {
        show("Release rejected", "Signature or format", "did not verify");
        finish();
    }
    if (compareVersions(manifest.version, firmwareVersion) <= 0) {
        char current[40];
        snprintf(current, sizeof(current), "Running %s", firmwareVersion);
        show("Up to date", current, "Press to return");
        finish();
    }
    char offer[40];
    snprintf(offer, sizeof(offer), "%s  >  %s", firmwareVersion, manifest.version);
    show("Update available", offer, "Press to install", "Turn to cancel");
    askConfirm = true;
    const uint32_t asked = millis();
    while (!confirmed && !declined && !stopRequested && millis() - asked < confirmMs) delay(50);
    askConfirm = false;
    if (!confirmed) {
        show("Update skipped", "Press to return");
        finish();
    }
    writing = true;
    show("Downloading", manifest.version, "Keep the dial powered");
    setProgress(0);
    url = String(releases) + "/download/v" + manifest.version + "/" + manifest.file;
    status = fetch(url, http, tls, detail, ram);
    if (status != HTTP_CODE_OK || http->getSize() != static_cast<int>(manifest.size)) {
        if (status == HTTP_CODE_OK) snprintf(detail, sizeof(detail), "Unexpected file size");
        release(http, tls);
        setProgress(-1);
        show("Download failed", detail, "Nothing changed", ram);
        finish();
    }
    if (!Update.begin(manifest.size, U_FLASH)) {
        release(http, tls);
        setProgress(-1);
        show("Not enough room", "Nothing was changed");
        finish();
    }
    mbedtls_sha256_context hash;
    mbedtls_sha256_init(&hash);
    mbedtls_sha256_starts(&hash, 0);
    auto *stream = http->getStreamPtr();
    static uint8_t chunk[4096];
    uint32_t received = 0, lastData = millis();
    bool failed = false;
    while (received < manifest.size && !failed) {
        const size_t ready = stream->available();
        if (!ready) {
            if (!http->connected() || millis() - lastData > 15000) failed = true;
            delay(5);
            continue;
        }
        const size_t want = std::min<size_t>({ready, sizeof(chunk), manifest.size - received});
        const int got = stream->readBytes(chunk, want);
        if (got <= 0) continue;
        lastData = millis();
        mbedtls_sha256_update(&hash, chunk, got);
        if (Update.write(chunk, got) != static_cast<size_t>(got)) failed = true;
        received += got;
        setProgress(received * 100ULL / manifest.size);
    }
    release(http, tls);
    uint8_t digest[32];
    mbedtls_sha256_finish(&hash, digest);
    mbedtls_sha256_free(&hash);
    if (failed || received != manifest.size || memcmp(digest, manifest.sha256, sizeof(digest))) {
        Update.abort();
        setProgress(-1);
        show("Update failed", failed ? "Download interrupted" : "Image hash mismatch", "Still running", firmwareVersion);
        finish();
    }
    if (!Update.end()) {
        setProgress(-1);
        show("Update failed", "Could not finish", "Still running", firmwareVersion);
        finish();
    }
    setProgress(100);
    show("Installed", manifest.version, "Restarting");
    delay(1500);
    ESP.restart();
}
}

void remoteBegin(SettingsAccess access) {
    settings = access;
    guard = xSemaphoreCreateMutex();
    wifiStore.begin("wifi", false);
    WiFi.mode(WIFI_OFF);
    esp_ota_img_states_t state;
    probation = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK
        && state == ESP_OTA_IMG_PENDING_VERIFY;
}

void remoteLoop(uint32_t now) {
    if (probation && now >= probationMs) {
        esp_ota_mark_app_valid_cancel_rollback();
        probation = false;
    }
    if (mode == RemoteMode::Web && !serving && !worker && WiFi.status() == WL_CONNECTED) {
        startServer();
        char address[40];
        snprintf(address, sizeof(address), "http://%s", WiFi.localIP().toString().c_str());
        char pin[40];
        snprintf(pin, sizeof(pin), "Code %s", code);
        show("Open in Safari", address, pin, "Press to stop");
    }
    if (server) server->handleClient();
}

void remoteStart(RemoteMode next) {
    remoteStop();
    while (worker) delay(10);  // a stopped check exits within one connection timeout
    stopRequested = confirmed = declined = false;
    failures = 0;
    setProgress(-1);
    newCode();
    startedAt = millis();
    mode = next;
    if (next == RemoteMode::Portal) {
        uint8_t mac[6];
        WiFi.macAddress(mac);
        char ssid[24], password[40], name[40];
        snprintf(ssid, sizeof(ssid), "CrowPanel-%02X%02X", mac[4], mac[5]);
        WiFi.mode(WIFI_AP);
        WiFi.softAP(ssid, code);
        snprintf(name, sizeof(name), "Join %s", ssid);
        snprintf(password, sizeof(password), "Password %s", code);
        show(name, password, "Open 192.168.4.1", "Press to stop");
        startServer();
    } else if (next == RemoteMode::Web) {
        if (!anyNetwork()) {
            showJoinFailure(Join::NoneSaved);
            mode = RemoteMode::Off;
            return;
        }
        show("Connecting to Wi-Fi");
        if (xTaskCreatePinnedToCore(webJoinTask, "wifi", 8192, nullptr, 1, &worker, 1) != pdPASS) {
            worker = nullptr;
            mode = RemoteMode::Off;
            show("Web settings unavailable", "Out of memory");
        }
    } else if (next == RemoteMode::Update) {
        if (xTaskCreatePinnedToCore(updateTask, "ota", 16384, nullptr, 1, &worker, 1) != pdPASS) {
            worker = nullptr;
            show("Update unavailable", "Out of memory");
        }
    }
}

void remoteStop() {
    if (writing) return;
    stopRequested = true;  // a running check turns the radio off itself
    stopServer();
    if (!worker && mode != RemoteMode::Off) radioOff();
    mode = RemoteMode::Off;
}

bool remoteBusy() { return writing; }
bool remoteAwaitingConfirm() { return askConfirm; }
void remoteConfirm() { if (askConfirm) confirmed = true; }
void remoteDecline() { if (askConfirm) declined = true; }

// Updates the slot that already has this name, else fills an empty slot, else
// replaces network 2 so network 1 stays put.
bool remoteSaveWifi(const char *ssid, const char *password) {
    if (!validNetwork(ssid, password)) return false;
    int target = -1, empty = -1;
    for (int i = 0; i < networkSlots; ++i) {
        String name, secret;
        if (!storedNetwork(i, name, secret)) { if (empty < 0) empty = i; }
        else if (name == ssid) target = i;
    }
    if (target < 0) target = empty >= 0 ? empty : 1;
    return storeNetwork(target, ssid, password);
}

void remoteStatus(char out[4][40], int &percent) {
    xSemaphoreTake(guard, portMAX_DELAY);
    memcpy(out, lines, sizeof(lines));
    percent = progress;
    xSemaphoreGive(guard);
}
