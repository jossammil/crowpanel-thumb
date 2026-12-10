#pragma once

// Public half of the release signing key. The private key never enters this repository;
// it lives in the OTA_SIGNING_KEY GitHub Actions secret and offline with the owner.
constexpr char otaPublicKey[] =
    "-----BEGIN PUBLIC KEY-----\n"
    "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEjBMkBjkgq1Lif3mSrquc1XlYCy4M\n"
    "+YITJ2+/Mv1W5ngAy/DU8/hJFTDU5rtGMaHK447bOarpSLkPgY4G/0QHWQ==\n"
    "-----END PUBLIC KEY-----\n"
    ;
