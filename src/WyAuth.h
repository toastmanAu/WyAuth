/**
 * WyAuth.h — JoyID passkey authentication for embedded devices
 * Version: 1.0.0
 *
 * Enables JoyID mobile sign-in to authenticate and unlock embedded hardware
 * (ESP32, WyVault, kiosks, IoT devices) without a browser on the device.
 *
 * Based on the polling auth flow developed in:
 *   https://github.com/toastmanAu/joyid-sdk-js/tree/feat/embedded-polling-auth
 *
 * Architecture options:
 *   1. WYAUTH_BACKEND_WORKER   — Cloudflare Worker (default, easiest)
 *   2. WYAUTH_BACKEND_CKB      — On-chain via CKB cell (fully decentralized)
 *   3. WYAUTH_BACKEND_NOSTR    — Nostr relay (decentralized, no chain costs)
 *
 * Select backend by defining before including:
 *   #define WYAUTH_BACKEND_CKB
 *   #include "WyAuth.h"
 *
 * Usage (Worker backend):
 *   WyAuth auth("https://wyauth.wyltekindustries.workers.dev");
 *   String qrURL = auth.beginAuth("WyVault");
 *   display.drawQR(qrURL);
 *   WyAuthCredential cred;
 *   if (auth.poll(cred)) {
 *     if (auth.verify(cred)) {
 *       nvs.set("owner_pubkey", cred.pubkeyHex);
 *     }
 *   }
 */

#pragma once
#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/sha256.h"

// ── Backend selection ─────────────────────────────────────────────────────────

#if defined(WYAUTH_BACKEND_CKB)
  #define WYAUTH_BACKEND "ckb"
#elif defined(WYAUTH_BACKEND_NOSTR)
  #define WYAUTH_BACKEND "nostr"
#else
  #define WYAUTH_BACKEND_WORKER
  #define WYAUTH_BACKEND "worker"
#endif

// ── Credential ────────────────────────────────────────────────────────────────

struct WyAuthCredential {
  String address;     // CKB address (ckb1q...)
  String pubkeyHex;   // Uncompressed P-256 pubkey (04 + 64 bytes = 130 hex chars)
  String keyType;     // "main" or "sub"
  String signature;   // Hex-encoded DER signature
  String challenge;   // Challenge that was signed
  bool   valid = false;
};

// ── WyAuth ────────────────────────────────────────────────────────────────────

class WyAuth {
public:
  explicit WyAuth(const char* backendURL,
                  const char* joyidAppURL = "https://app.joyid.dev")
    : _backendURL(backendURL), _joyidAppURL(joyidAppURL) {}

  /**
   * Begin an auth session. Returns the JoyID URL to display as a QR code.
   * @param appName   Shown in the JoyID UI on the user's phone
   * @param logoURL   Optional logo shown in the JoyID UI
   */
  String beginAuth(const char* appName, const char* logoURL = "") {
    _sessionId = _generateSessionId();
    String callback = String(_backendURL) + "/callback?session=" + _sessionId;

    String payload = "{\"redirectURL\":\"" + callback + "\""
                   + ",\"title\":\"" + String(appName) + "\""
                   + (strlen(logoURL) ? String(",\"logo\":\"") + logoURL + "\"" : "")
                   + ",\"requestNetwork\":\"nervos\"}";

    return String(_joyidAppURL) + "/auth?type=redirect&_data_=" + _base64urlEncode(payload);
  }

  /**
   * Poll the backend for the credential.
   * Blocks until credential arrives or timeout.
   *
   * @param out         Populated with credential on success
   * @param timeoutMs   Max wait (default 5 min)
   * @param intervalMs  Poll interval (default 2s)
   * @param onTick      Optional callback each poll cycle (for UI updates)
   */
  bool poll(WyAuthCredential& out,
            uint32_t timeoutMs = 300000,
            uint32_t intervalMs = 2000,
            std::function<void(uint32_t elapsed)> onTick = nullptr) {

    String url = String(_backendURL) + "/session/" + _sessionId;
    uint32_t start = millis();

    while (millis() - start < timeoutMs) {
      if (onTick) onTick(millis() - start);

      HTTPClient http;
      WiFiClientSecure client;
      client.setInsecure(); // TODO: pin cert for production

      http.begin(client, url);
      int code = http.GET();

      if (code == 200) {
        bool ok = _parseCredential(http.getString(), out);
        http.end();
        return ok;
      }
      http.end();
      delay(intervalMs);
    }
    return false;
  }

  /**
   * Verify the P-256/secp256r1 signature in the credential.
   * Uses mbedTLS — available on all ESP32 variants via ESP-IDF.
   * No external libraries required.
   *
   * @returns true if signature is valid for the claimed pubkey
   */
  bool verify(const WyAuthCredential& cred) {
    if (cred.pubkeyHex.length() < 130) return false;

    uint8_t pubkey[65], sig[72], hash[32];
    _hexToBytes(cred.pubkeyHex.c_str(), pubkey, 65);
    size_t sigLen = _hexToBytes(cred.signature.c_str(), sig, sizeof(sig));

    // Hash the challenge (SHA-256)
    mbedtls_sha256((const uint8_t*)cred.challenge.c_str(), cred.challenge.length(), hash, 0);

    // Verify ECDSA on P-256
    mbedtls_ecdsa_context ctx;
    mbedtls_ecdsa_init(&ctx);
    mbedtls_ecp_group_load(&ctx.grp, MBEDTLS_ECP_DP_SECP256R1);

    if (mbedtls_ecp_point_read_binary(&ctx.grp, &ctx.Q, pubkey, 65) != 0) {
      mbedtls_ecdsa_free(&ctx); return false;
    }

    // Parse DER (r, s) from signature bytes
    mbedtls_mpi r, s;
    mbedtls_mpi_init(&r); mbedtls_mpi_init(&s);
    uint8_t rlen = sig[3];
    mbedtls_mpi_read_binary(&r, sig + 4, rlen);
    uint8_t slen = sig[4 + rlen + 1];
    mbedtls_mpi_read_binary(&s, sig + 4 + rlen + 2, slen);

    int ret = mbedtls_ecdsa_verify(&ctx.grp, hash, 32, &ctx.Q, &r, &s);
    mbedtls_mpi_free(&r); mbedtls_mpi_free(&s);
    mbedtls_ecdsa_free(&ctx);
    return ret == 0;
  }

  String sessionId() const { return _sessionId; }

private:
  const char* _backendURL;
  const char* _joyidAppURL;
  String _sessionId;

  String _generateSessionId() {
    String id;
    for (int i = 0; i < 16; i++) id += String(esp_random() & 0xFF, HEX);
    return id;
  }

  String _base64urlEncode(const String& in) {
    static const char* b64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    String out; const uint8_t* s = (const uint8_t*)in.c_str(); size_t len = in.length();
    for (size_t i = 0; i < len; i += 3) {
      uint32_t b = s[i] << 16;
      if (i+1 < len) b |= s[i+1] << 8;
      if (i+2 < len) b |= s[i+2];
      out += b64[(b>>18)&63]; out += b64[(b>>12)&63];
      if (i+1 < len) out += b64[(b>>6)&63];
      if (i+2 < len) out += b64[b&63];
    }
    return out;
  }

  size_t _hexToBytes(const char* hex, uint8_t* out, size_t maxLen) {
    size_t len = strlen(hex) / 2; if (len > maxLen) len = maxLen;
    for (size_t i = 0; i < len; i++) {
      auto n = [](char c){ return c>='a'?c-'a'+10:c>='A'?c-'A'+10:c-'0'; };
      out[i] = (n(hex[i*2]) << 4) | n(hex[i*2+1]);
    }
    return len;
  }

  bool _parseCredential(const String& body, WyAuthCredential& out) {
    JsonDocument doc;
    if (deserializeJson(doc, body) != DeserializationError::Ok) return false;
    out.address   = doc["address"]   | "";
    out.pubkeyHex = doc["pubkey"]    | "";
    out.keyType   = doc["keyType"]   | "";
    out.signature = doc["signature"] | "";
    out.challenge = doc["challenge"] | "";
    out.valid     = out.address.length() > 0 && out.pubkeyHex.length() > 0;
    return out.valid;
  }
};
