#pragma once

// Signed update manifest, published as manifest.txt beside each release:
//
//   CROWPANEL-OTA 1
//   version 0.3.1
//   size 1234567
//   sha256 <64 hex digits of the application image>
//   file CrowPanelThumb-0.3.1.bin
//   sig <hex DER ECDSA P-256 signature over every byte above this line>
//
// The signature covers the version, so an old release cannot be replayed as new.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

struct Manifest {
    char version[16]{};
    uint32_t size = 0;
    uint8_t sha256[32]{};
    char file[64]{};
    size_t signedLength = 0;  // bytes of the text covered by the signature
    uint8_t signature[80]{};
    size_t signatureLength = 0;
};

inline int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

inline bool parseHex(const char *text, size_t length, uint8_t *out, size_t capacity, size_t &written) {
    if (length % 2 || length / 2 > capacity) return false;
    for (size_t i = 0; i < length; i += 2) {
        const int high = hexNibble(text[i]), low = hexNibble(text[i + 1]);
        if (high < 0 || low < 0) return false;
        out[i / 2] = static_cast<uint8_t>(high << 4 | low);
    }
    written = length / 2;
    return true;
}

// Accepts only digits and dots, three numeric parts, each below 1000.
inline bool versionParts(const char *text, int parts[3]) {
    int index = 0, value = 0, digits = 0;
    for (const char *c = text;; ++c) {
        if (*c >= '0' && *c <= '9') {
            value = value * 10 + (*c - '0');
            if (++digits > 3) return false;
        } else if ((*c == '.' || !*c) && digits && index < 3) {
            parts[index++] = value;
            value = digits = 0;
            if (!*c) break;
        } else {
            return false;
        }
    }
    return index == 3;
}

// Positive when a is newer than b. Unparseable versions never compare as newer.
inline int compareVersions(const char *a, const char *b) {
    int left[3], right[3];
    if (!versionParts(a, left) || !versionParts(b, right)) return 0;
    for (int i = 0; i < 3; ++i) {
        if (left[i] != right[i]) return left[i] > right[i] ? 1 : -1;
    }
    return 0;
}

inline bool parseManifest(const char *text, size_t length, Manifest &out) {
    out = {};
    bool header = false, haveSize = false, haveHash = false;
    size_t position = 0;
    while (position < length) {
        const char *line = text + position;
        const char *end = static_cast<const char *>(std::memchr(line, '\n', length - position));
        if (!end) return false;  // every line, including sig, ends with a newline
        const size_t lineLength = end - line;
        const char *space = static_cast<const char *>(std::memchr(line, ' ', lineLength));
        if (!space) return false;
        const size_t keyLength = space - line;
        const char *value = space + 1;
        const size_t valueLength = end - value;
        auto is = [&](const char *key) { return keyLength == std::strlen(key) && !std::memcmp(line, key, keyLength); };
        if (!header) {
            if (!is("CROWPANEL-OTA") || valueLength != 1 || *value != '1') return false;
            header = true;
        } else if (is("version")) {
            if (valueLength >= sizeof(out.version)) return false;
            std::memcpy(out.version, value, valueLength);
            int parts[3];
            if (!versionParts(out.version, parts)) return false;
        } else if (is("size")) {
            if (!valueLength || valueLength > 7) return false;
            uint32_t size = 0;
            for (size_t i = 0; i < valueLength; ++i) {
                if (value[i] < '0' || value[i] > '9') return false;
                size = size * 10 + (value[i] - '0');
            }
            out.size = size;
            haveSize = size > 0;
        } else if (is("sha256")) {
            size_t written = 0;
            haveHash = valueLength == 64 && parseHex(value, valueLength, out.sha256, sizeof(out.sha256), written);
            if (!haveHash) return false;
        } else if (is("file")) {
            if (!valueLength || valueLength >= sizeof(out.file)) return false;
            for (size_t i = 0; i < valueLength; ++i) {
                const char c = value[i];
                const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
                if (!safe) return false;
            }
            std::memcpy(out.file, value, valueLength);
        } else if (is("sig")) {
            out.signedLength = position;
            if (!parseHex(value, valueLength, out.signature, sizeof(out.signature), out.signatureLength)) return false;
            return end + 1 == text + length && out.version[0] && haveSize && haveHash && out.file[0] && out.signatureLength;
        } else {
            return false;
        }
        position += lineLength + 1;
    }
    return false;
}
