#include "OtaManifest.h"
#include <cassert>
#include <string>

int main() {
    const std::string body = "CROWPANEL-OTA 1\nversion 0.3.1\nsize 812345\n"
        "sha256 00112233445566778899aabbccddeeff00112233445566778899AABBCCDDEEFF\n"
        "file CrowPanelThumb-0.3.1.bin\n";
    const std::string text = body + "sig 3045022100ff\n";
    Manifest m;
    assert(parseManifest(text.data(), text.size(), m));
    assert(std::string(m.version) == "0.3.1" && m.size == 812345 && m.sha256[1] == 0x11 && m.sha256[31] == 0xff);
    assert(std::string(m.file) == "CrowPanelThumb-0.3.1.bin" && m.signedLength == body.size());
    assert(m.signatureLength == 6 && m.signature[0] == 0x30 && m.signature[5] == 0xff);
    auto rejects = [](std::string bad) { Manifest out; return !parseManifest(bad.data(), bad.size(), out); };
    assert(rejects(body));                                   // unsigned
    assert(rejects(text.substr(0, text.size() - 1)));        // no final newline
    assert(rejects(text + "extra 1\n"));                     // trailing unsigned lines
    assert(rejects("CROWPANEL-OTA 2\n" + text.substr(16)));  // unknown format
    std::string path = text; path.replace(path.find("CrowPanelThumb-"), 3, "../");
    assert(rejects(path));
    std::string odd = text; odd.replace(odd.find("version 0.3.1"), 13, "version 0.3.1x");
    assert(rejects(odd));
    std::string shortHash = text; shortHash.erase(shortHash.find("EEFF"), 2);
    assert(rejects(shortHash));
    std::string unknown = text; unknown.insert(body.size(), "url http://x\n");
    assert(rejects(unknown));
    assert(compareVersions("0.3.1", "0.3.0") > 0 && compareVersions("0.10.0", "0.9.9") > 0);
    assert(compareVersions("0.3.0", "0.3.0") == 0 && compareVersions("0.2.9", "0.3.0") < 0);
    assert(compareVersions("1.0", "0.3.0") == 0 && compareVersions("0.3.0-test", "0.2.0") == 0);
    assert(compareVersions("1.0.0.0", "0.3.0") == 0 && compareVersions("1000.0.0", "0.3.0") == 0);
}
