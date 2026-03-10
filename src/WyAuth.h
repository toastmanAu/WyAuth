/**
 * WyAuth.h — Main entry point (template composition)
 *
 * Composes a Provider + Transport into a usable auth instance.
 *
 * Example:
 *   #include "WyAuth.h"
 *   #include "providers/JoyIDProvider.h"
 *   #include "transports/WorkerTransport.h"
 *
 *   WyAuth<JoyIDProvider, WorkerTransport> auth(
 *     JoyIDProvider::Config{},
 *     WorkerTransport::Config{ .workerURL = "https://wyauth.wyltekindustries.workers.dev" }
 *   );
 *
 *   String qrURL = auth.beginSession("WyVault");
 *   WyAuthCredential cred;
 *   WyAuthStatus status = auth.pollBlocking(cred, 300000);
 */

#pragma once
#include "core/WyAuthTypes.h"

// ── Convenience includes — pull in what you need ──────────────────────────────
// #include "providers/JoyIDProvider.h"      // JoyID / CKB passkey
// #include "providers/WalletConnectProvider.h" // WalletConnect v2 (ETH, etc.)
// #include "transports/WorkerTransport.h"   // Cloudflare Worker relay
// #include "transports/CKBCellTransport.h"  // On-chain CKB cell (trustless)
// #include "transports/NostrTransport.h"    // Nostr relay (decentralized)
// #include "transports/DirectTransport.h"   // Local WiFi/BLE (offline)

// ── WyAuth<Provider, Transport> ───────────────────────────────────────────────

template<typename Provider, typename Transport>
class WyAuth {
public:
  using ProviderConfig   = typename Provider::Config;
  using TransportConfig  = typename Transport::Config;

  WyAuth(const ProviderConfig& pc, const TransportConfig& tc)
    : _provider(pc), _transport(tc) {}

  /**
   * Start an auth session. Returns the URL to display as a QR code.
   */
  String beginSession(const char* appName, const char* logoURL = "") {
    _sessionId  = _generateSessionId();
    _sessionActive = true;
    String cb   = _transport.callbackURL(_sessionId);
    return _provider.buildAuthURL(_sessionId, cb, appName, logoURL);
  }

  /**
   * Single poll cycle. Call in your main loop.
   * Returns PENDING while waiting, OK when credential received.
   */
  WyAuthStatus poll(WyAuthCredential& out) {
    if (!_sessionActive) return WyAuthStatus::NOT_INITIALIZED;

    String rawJson;
    WyAuthStatus s = _transport.poll(_sessionId, rawJson);
    if (s != WyAuthStatus::OK) return s;

    if (!_provider.parseCredential(rawJson, out)) return WyAuthStatus::PARSE_ERROR;
    _transport.cleanup(_sessionId);
    _sessionActive = false;
    return WyAuthStatus::OK;
  }

  /**
   * Blocking poll — waits until credential arrives or timeout.
   * Supply onTick callback for UI updates (countdown, spinner, etc.)
   */
  WyAuthStatus pollBlocking(
    WyAuthCredential& out,
    uint32_t timeoutMs = 300000,
    uint32_t intervalMs = 2000,
    WyAuthPollCallback onTick = nullptr
  ) {
    uint32_t start = millis();
    while (millis() - start < timeoutMs) {
      uint32_t elapsed = millis() - start;
      if (onTick) onTick(elapsed, (uint8_t)(elapsed * 100 / timeoutMs));

      WyAuthStatus s = poll(out);
      if (s == WyAuthStatus::OK)      return WyAuthStatus::OK;
      if (s == WyAuthStatus::PENDING) { delay(intervalMs); continue; }
      return s;  // real error
    }
    return WyAuthStatus::TIMEOUT;
  }

  /**
   * Verify a credential's signature.
   * Call after a successful poll() to confirm authenticity.
   */
  bool verify(const WyAuthCredential& cred) const {
    return _provider.verify(cred);
  }

  /** Current session ID (embed in QR if needed for debugging) */
  const String& sessionId() const { return _sessionId; }

  /** Provider info */
  const char* chain()    const { return _provider.chain(); }
  const char* provider() const { return _provider.name(); }
  const char* transport()const { return _transport.name(); }

private:
  Provider   _provider;
  Transport  _transport;
  String     _sessionId;
  bool       _sessionActive = false;

  static String _generateSessionId() {
    String id;
    for (int i = 0; i < 16; i++) {
      uint8_t b = esp_random() & 0xFF;
      if (b < 16) id += '0';
      id += String(b, HEX);
    }
    return id;
  }
};
