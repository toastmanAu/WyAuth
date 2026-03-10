/**
 * WyVault basic auth example
 *
 * Demonstrates JoyID auth via Cloudflare Worker transport.
 * Replace display.drawQR() with your actual QR renderer.
 */

#include <Arduino.h>
#include <WiFi.h>
#include "WyAuth.h"
#include "providers/JoyIDProvider.h"
#include "transports/WorkerTransport.h"

// Configure and compose
WyAuth<JoyIDProvider, WorkerTransport> auth(
  JoyIDProvider::Config{
    .joyidAppURL = "https://app.joyid.dev",
    .network     = "nervos",
  },
  WorkerTransport::Config{
    .workerURL = "https://wyauth.wyltekindustries.workers.dev",
  }
);

void setup() {
  Serial.begin(115200);
  WiFi.begin("SSID", "PASSWORD");
  while (WiFi.status() != WL_CONNECTED) delay(500);

  // Start auth session
  String qrURL = auth.beginSession("WyVault", "https://wyltekindustries.com/logo.png");
  Serial.println("QR URL: " + qrURL);

  // TODO: display.drawQR(qrURL);

  // Poll for credential (blocks up to 5 min, updates every 2s)
  WyAuthCredential cred;
  WyAuthStatus status = auth.pollBlocking(
    cred, 300000, 2000,
    [](uint32_t elapsed, uint8_t pct) {
      Serial.printf("Waiting... %ds (%d%%)\n", elapsed/1000, pct);
      // TODO: display.showCountdown(pct);
    }
  );

  if (status == WyAuthStatus::OK) {
    if (auth.verify(cred)) {
      Serial.println("✅ Authenticated!");
      Serial.println("Chain:   " + cred.chain);
      Serial.println("Address: " + cred.address);
      Serial.println("Pubkey:  " + cred.pubkeyHex.substring(0, 20) + "...");

      // Store owner pubkey in NVS
      // Preferences prefs;
      // prefs.begin("wyauth");
      // prefs.putString("owner_pubkey", cred.pubkeyHex);
      // prefs.putString("owner_address", cred.address);
    } else {
      Serial.println("❌ Signature verification failed!");
    }
  } else {
    Serial.println("Auth failed, status: " + String((int)status));
  }
}

void loop() {}
