# WyAuth

**Modular blockchain authentication for embedded devices.**

WyAuth is a platform-agnostic C++ library that lets microcontrollers (ESP32, RP2040, etc.) authenticate users via blockchain identity systems — JoyID, WalletConnect, and more — without a browser on the device.

Built for the cross-chain future. Add a new chain or wallet type by implementing two interfaces.

---

## Architecture

```
WyAuth<Provider, Transport>
      │
      ├── Provider  — who signs & what chain
      │   ├── JoyIDProvider       ✅ v1.0  — CKB passkey (secp256r1)
      │   ├── WalletConnectProvider 🔜 v1.2  — ETH/EVM (secp256k1)
      │   ├── SolanaProvider        🔜 v1.3  — Solana (ed25519)
      │   └── BitcoinProvider       🔜 v1.4  — Bitcoin (secp256k1 + Schnorr)
      │
      └── Transport — how credential reaches the device
          ├── WorkerTransport     ✅ v1.0  — Cloudflare Worker (easiest)
          ├── CKBCellTransport    🔜 v1.1  — On-chain cell (trustless)
          ├── NostrTransport      🔜 v1.2  — Nostr relay (decentralized)
          └── DirectTransport     🔜 v1.3  — Local WiFi/BLE (offline)
```

Mix and match freely:

```cpp
// JoyID auth via Worker (simplest)
WyAuth<JoyIDProvider, WorkerTransport> auth(providerCfg, transportCfg);

// JoyID auth trustlessly via CKB chain (zero servers)
WyAuth<JoyIDProvider, CKBCellTransport> auth(providerCfg, transportCfg);

// WalletConnect via Nostr relay (future)
WyAuth<WalletConnectProvider, NostrTransport> auth(providerCfg, transportCfg);
```

---

## How it works

```
Device (ESP32 / WyVault / RP2040)
    │  1. beginSession() → generates session ID + builds QR URL
    │  2. displays QR code
    │  3. polls transport every 2s
    ▼
Transport (Worker / CKB cell / Nostr relay / local)
    │  receives wallet redirect with signed credential
    │  stores keyed by session ID
    ▼
User's phone
    │  scans QR → opens wallet (JoyID, MetaMask, etc.)
    │  authenticates via passkey/biometric
    │  wallet redirects to transport callback with credential
    ▼
Device receives credential → verify() checks signature locally → done
```

**No browser on the device. Verification is always local.**

---

## Quick start

### 1. Include headers

```cpp
#include "WyAuth.h"
#include "providers/JoyIDProvider.h"
#include "transports/WorkerTransport.h"
```

### 2. Deploy the Worker (one-time)

```bash
cd worker/
wrangler deploy
```

### 3. Wire it up

```cpp
WyAuth<JoyIDProvider, WorkerTransport> auth(
  JoyIDProvider::Config{},
  WorkerTransport::Config{
    .workerURL = "https://wyauth.wyltekindustries.workers.dev"
  }
);

String qrURL = auth.beginSession("WyVault");
display.drawQR(qrURL);  // your QR renderer

WyAuthCredential cred;
WyAuthStatus result = auth.pollBlocking(cred, 300000, 2000,
  [](uint32_t elapsed, uint8_t pct) {
    display.showProgress(pct);
  }
);

if (result == WyAuthStatus::OK && auth.verify(cred)) {
  // store cred.pubkeyHex in NVS as device owner
}
```

---

## Transport comparison

| Transport | Decentralized | Chain costs | Complexity | Best for |
|-----------|:---:|:---:|:---:|---|
| **Worker** | ❌ | None | Low | Prototyping, production with acceptable trust |
| **CKBCell** | ✅ Fully | ~0.001 CKB | Medium | Trustless production, auditable |
| **Nostr** | ✅ Mostly | None | Low | Decentralized without chain costs |
| **Direct** | ✅ Fully | None | Medium | Offline / local network use |

---

## Adding a new provider

Implement two methods:

```cpp
class MyChainProvider : public IWyAuthProvider {
public:
  struct Config { /* your config */ };
  explicit MyChainProvider(const Config& cfg) : _cfg(cfg) {}

  const char* chain()     const override { return "mychain"; }
  const char* name()      const override { return "mywallet"; }
  const char* algorithm() const override { return "ed25519"; }  // or secp256k1, etc.

  String buildAuthURL(const String& sessionId, const String& callbackURL,
                      const char* appName, const char* logoURL) const override {
    // Return the URL your wallet opens (QR code target)
    return "mywallet://auth?session=" + sessionId + "&callback=" + callbackURL;
  }

  bool parseCredential(const String& json, WyAuthCredential& out) const override {
    // Parse wallet's response JSON into WyAuthCredential
  }

  bool verify(const WyAuthCredential& cred) const override {
    // Verify signature locally — use mbedTLS, TweetNaCl, or micro-ecc
  }
};
```

That's it. `WyAuth<MyChainProvider, WorkerTransport>` works immediately.

---

## Signature verification on embedded

| Algorithm | Curve | Embedded library | Chains |
|-----------|-------|-----------------|--------|
| `secp256r1` | P-256 | mbedTLS (ESP-IDF built-in) | CKB (JoyID) |
| `secp256k1` | K-256 | mbedTLS custom params / micro-ecc | ETH, BTC |
| `ed25519`   | 25519 | TweetNaCl / mbedTLS 3.x | Solana, Nostr |

All verification is **local** — no oracle, no RPC call needed after credential receipt.

---

## Requirements

- ESP32 or compatible (ARM port planned)
- ArduinoJson >= 7.x
- WiFi + HTTPS (all ESP32 have this)
- mbedTLS (bundled with ESP-IDF — no install needed)

---

## Roadmap

- [x] v1.0 — JoyIDProvider + WorkerTransport + P-256 verification
- [ ] v1.1 — CKBCellTransport (trustless on-chain relay)
- [ ] v1.2 — WalletConnectProvider + NostrTransport
- [ ] v1.3 — SolanaProvider (ed25519) + DirectTransport (local WiFi/BLE)
- [ ] v1.4 — BitcoinProvider (secp256k1 + Schnorr)
- [ ] v2.0 — WyVault integration + multi-sig device authorization

---

## Related

- [joyid-sdk-js fork](https://github.com/toastmanAu/joyid-sdk-js/tree/feat/embedded-polling-auth) — TS SDK with `authWithPolling()` (the JS side of this)
- [WyVault](https://github.com/toastmanAu/WyVault) — Hardware wallet this was built for
- [JoyID](https://joy.id) — CKB passkey wallet
- [Nervos CKB](https://nervos.org) — L1 blockchain powering the on-chain transport

---

## License

MIT
