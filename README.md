# WyAuth

**JoyID passkey authentication for embedded devices.**

Lets ESP32, WyVault, and other microcontrollers authenticate users via [JoyID](https://joy.id) — the CKB passkey wallet — without a browser on the device.

Built on the polling auth flow developed in [toastmanAu/joyid-sdk-js](https://github.com/toastmanAu/joyid-sdk-js/tree/feat/embedded-polling-auth).

---

## How it works

```
WyVault / ESP32
    │  displays QR code (JoyID auth URL)
    │  polls backend every 2s
    ▼
Backend (Worker / CKB cell / Nostr relay)
    │  receives JoyID redirect with signed credential
    │  stores it keyed by session ID
    ▼
User's phone
    │  scans QR → JoyID passkey auth → redirects to backend
    ▼
WyVault receives credential → verifies P-256 sig via mbedTLS → stores owner pubkey
```

No browser needed on the device. Verification is fully local (mbedTLS, bundled with ESP-IDF).

---

## Backends

WyAuth supports three backends — choose based on your decentralization requirements:

| Backend | Decentralized | Cost | Complexity | Best for |
|---------|--------------|------|------------|----------|
| **Cloudflare Worker** | ❌ (centralized) | Free tier | Easy | Fast prototyping, production with acceptable trust |
| **CKB On-chain** | ✅ Fully | ~1 CKB/session | Medium | Production, trustless, permanent record |
| **Nostr relay** | ✅ Mostly | Free | Easy | Decentralized without chain costs |

Select backend before including:
```cpp
// Default: Cloudflare Worker
#include "WyAuth.h"

// Fully decentralized: CKB cell
#define WYAUTH_BACKEND_CKB
#include "WyAuth.h"

// Decentralized, no chain costs: Nostr
#define WYAUTH_BACKEND_NOSTR
#include "WyAuth.h"
```

---

## Quick Start (Worker backend)

### 1. Deploy the Cloudflare Worker

```bash
cd worker/
wrangler deploy
```

Creates `https://wyauth.<your-subdomain>.workers.dev`

### 2. Wire into your firmware

```cpp
#include "WyAuth.h"

WyAuth auth("https://wyauth.wyltekindustries.workers.dev");

void setup() {
  // ... WiFi connect ...

  // Begin auth session
  String qrURL = auth.beginAuth("WyVault", "https://wyltek.io/logo.png");

  // Display QR code on your screen
  display.drawQR(qrURL);  // your QR renderer here

  // Poll for credential (blocks up to 5 min)
  WyAuthCredential cred;
  bool received = auth.poll(cred, 300000, 2000, [](uint32_t elapsed) {
    // Update countdown UI
    display.showCountdown(300 - elapsed / 1000);
  });

  if (received && auth.verify(cred)) {
    Serial.println("Owner authenticated: " + cred.address);

    // Store owner pubkey in NVS (persists across reboots)
    preferences.putString("owner_pubkey", cred.pubkeyHex);
  }
}
```

---

## On-chain backend (fully decentralized)

Instead of a Cloudflare Worker, the credential is stored in a **CKB cell** — a short-lived data cell on the Nervos blockchain.

Flow:
1. Device generates session ID, builds QR
2. JoyID redirects to a minimal web page (can be static/IPFS-hosted)
3. That page writes the credential into a CKB cell (output data = JSON credential, lock = session ID hash)
4. Device polls CKB Indexer: `get_cells` filtered by session lock script
5. Credential found → parse → verify → delete cell (reclaim CKB)

**Advantages:**
- No trusted server at all
- Credential stored on-chain = auditable, tamper-proof
- Cell is destroyed after retrieval — no data lingers

**Cost:** ~1 CKB per auth session (refunded on cell destruction, so net cost is tx fees only ~0.001 CKB)

See `docs/ckb-backend.md` for full implementation details.

---

## Nostr backend

Uses a Nostr relay as a decentralized message bus:

1. Device subscribes to events with `#session:<id>` tag
2. JoyID redirect page publishes credential as an encrypted Nostr event
3. Device receives event → decrypt → verify

**Advantages:** No chain costs, decentralized, WebSocket-native (works with ESP32 WebSocket client)

See `docs/nostr-backend.md`.

---

## P-256 Verification

JoyID uses **secp256r1 (P-256)** — different from CKB's secp256k1. WyAuth verifies signatures locally using **mbedTLS**, which ships with ESP-IDF on all ESP32 variants. No extra libraries needed.

```cpp
if (auth.verify(cred)) {
  // Signature is valid — this pubkey owns this JoyID identity
  // Safe to store as device owner
}
```

---

## Requirements

- ESP32 with ESP-IDF / Arduino core
- [ArduinoJson](https://arduinojson.org/) >= 7.x
- WiFi + HTTPS capability (standard on all ESP32)
- mbedTLS (bundled — no install needed)

---

## Roadmap

- [x] v1.0 — Worker backend + P-256 verification
- [ ] v1.1 — CKB on-chain backend
- [ ] v1.2 — Nostr backend
- [ ] v1.3 — Session key support (sub-key delegation for low-power devices)
- [ ] v2.0 — WyVault integration + hardware wallet signing

---

## Related

- [joyid-sdk-js fork](https://github.com/toastmanAu/joyid-sdk-js/tree/feat/embedded-polling-auth) — TypeScript SDK with `authWithPolling()` method
- [JoyID](https://joy.id) — Passkey wallet for CKB
- [WyVault](https://github.com/toastmanAu/WyVault) — Hardware wallet this was built for

---

## License

MIT
