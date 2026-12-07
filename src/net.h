#ifndef CLOCK_NET_H
#define CLOCK_NET_H
// WiFi (credentials in NVS, entered once through the setup AP page) and SNTP.
#include <Arduino.h>
#include <time.h>

enum NetState : uint8_t {
  NET_BOOT,        // nothing tried yet
  NET_AP,          // no usable credentials: serving Clock-Setup
  NET_CONNECTING,  // credentials loaded, associating
  NET_ONLINE
};

void     netBegin();
void     netLoop();                 // non-blocking; call every loop
NetState netState();
String   netApSsid();
String   netIp();

bool     netTimeValid();            // has SNTP ever landed
void     netGetLocalTm(struct tm* out);
uint32_t netLastSync();

void     netForget();               // wipe credentials (serial console)
int      netScan();                 // list visible APs, then resume connecting
void     netShowCred();             // length + char classes of the stored pair

// Last 802.11 disconnect reason (0 = none since the last success). 204 is the
// 4-way handshake timeout, 15/2 show up when the AP rejects the exchange.
// Shown on the boot screen so the diagnosis needs no serial console.
int      netLastReason();
String   netTargetSsid();           // the SSID we are trying to join

#endif // CLOCK_NET_H
