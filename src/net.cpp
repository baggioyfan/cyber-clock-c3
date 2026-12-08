#include "net.h"
#include "cfg.h"

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <esp_wifi.h>
#include <esp_netif.h>

// ---------------------------------------------------------------------------
// Credentials live in NVS, never in the repo. First boot (or a wiped NVS, or
// 120s of failing to associate) raises the setup AP; the page at
// http://192.168.4.1 takes an SSID and password and reboots.
//
// The clock keeps running while the network is away - the C3's own timer holds
// time well enough for a day - so nothing here is allowed to block.
// ---------------------------------------------------------------------------

namespace {

Preferences gPref;
WebServer*  gSrv     = nullptr;
NetState    gState   = NET_BOOT;
uint32_t    gT0      = 0;
uint32_t    gLastSync = 0;
bool        gResyncDue = true;

volatile int gLastReason = 0;      // last 802.11 disconnect code, 0 = clean
uint32_t     gNextTry    = 0;      // when the next retry is due
int          gRetry      = 0;      // retry counter inside one association phase

const uint32_t CONNECT_TIMEOUT_MS = 120UL * 1000UL;
const uint32_t RETRY_GAP_MS       = 9000UL;

const char HEAD[] PROGMEM =
  "<!DOCTYPE html><html><head><meta charset='utf-8'>"
  "<meta name='viewport' content='width=device-width,initial-scale=1'>"
  "<title>Cyber Clock</title><style>"
  "body{background:#111;color:#e8e4dc;font:16px/1.5 -apple-system,system-ui,sans-serif;"
  "margin:0;padding:28px 22px}"
  "h1{font-size:20px;letter-spacing:.14em;font-weight:600;margin:0 0 4px}"
  "p.sub{color:#8a8f99;font-size:13px;margin:0 0 26px}"
  "label{display:block;color:#9aa0aa;font-size:13px;margin:18px 0 6px}"
  "input{width:100%;box-sizing:border-box;background:#1b1e23;border:1px solid #2c3037;"
  "color:#e8e4dc;border-radius:8px;padding:11px 12px;font-size:16px}"
  "button{width:100%;margin-top:26px;background:#e8e4dc;color:#111;border:0;"
  "border-radius:8px;padding:13px;font-size:16px;font-weight:600}"
  "footer{margin-top:26px;color:#5f646d;font-size:12px}"
  "</style></head><body>"
  "<h1>CYBER CLOCK</h1>"
  "<p class='sub'>Taishun &middot; 240&times;240 prism clock</p>";

void startAp() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(SETUP_SSID);
  gState = NET_AP;

  if (!gSrv) {
    gSrv = new WebServer(80);
    gSrv->on("/", HTTP_GET, []() {
      String h;
      h.reserve(1400);
      h += FPSTR(HEAD);
      h += "<form method='post' action='/save'>"
           "<label>WiFi 名称 (SSID)</label>"
           "<input name='s' autocapitalize='none' autocomplete='off' placeholder='2.4GHz 网络'>"
           "<label>密码</label>"
           "<input name='p' type='password' autocomplete='off'>"
           "<button type='submit'>保存并重启</button>"
           "</form>"
           "<footer>只支持 2.4GHz。保存后设备会重启并尝试连接。</footer>"
           "</body></html>";
      gSrv->send(200, "text/html; charset=utf-8", h);
    });
    gSrv->on("/save", HTTP_POST, []() {
      String s = gSrv->arg("s");
      String p = gSrv->arg("p");
      s.trim();
      if (s.length() == 0) {
        gSrv->send(400, "text/html; charset=utf-8",
                   "<p style='font-family:sans-serif'>SSID 不能为空。</p>");
        return;
      }
      gPref.putString("ssid", s);
      gPref.putString("pass", p);
      gSrv->send(200, "text/html; charset=utf-8",
                 "<p style='font-family:sans-serif'>已保存，正在重启…</p>");
      delay(900);
      ESP.restart();
    });
    gSrv->begin();
  }
  Serial.printf("setup AP: %s  http://192.168.4.1\n", SETUP_SSID);
}

void goOnline() {
  gState = NET_ONLINE;
  gResyncDue = true;
  gLastReason = 0;
  gRetry = 0;
  // Whatever DNS the DHCP server handed out, keep a public resolver as the
  // primary: the AP this joins is a second-hop NAT and its own resolver was
  // answering nothing (hostByName failed on the first weather fetch).
  esp_netif_t* nif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (nif) {
    esp_netif_dns_info_t d = {};
    d.ip.type = ESP_IPADDR_TYPE_V4;
    d.ip.u_addr.ip4.addr = (uint32_t)IPAddress(223, 5, 5, 5);   // AliDNS
    esp_netif_set_dns_info(nif, ESP_NETIF_DNS_MAIN, &d);
    esp_netif_dns_info_t d2 = {};
    d2.ip.type = ESP_IPADDR_TYPE_V4;
    d2.ip.u_addr.ip4.addr = (uint32_t)IPAddress(119, 29, 29, 29); // DNSPod
    esp_netif_set_dns_info(nif, ESP_NETIF_DNS_BACKUP, &d2);
  }
  Serial.printf("wifi: %s  ip %s  ch=%d  rssi=%d  bssid=%s\n",
                WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(),
                WiFi.channel(), WiFi.RSSI(), WiFi.BSSIDstr().c_str());
}

// The plain start handed the association to the driver, which on a router that
// runs its 2.4GHz radio inside a multi-link device can land on a link address
// this chip cannot finish the handshake with (reason 204). If the first try
// fails we scan, pick the strongest BSSID that carries our SSID on channels
// 1-14, and pin the association to that exact address and channel.
void connectPinned()
{
  String ssid = gPref.getString("ssid", "");
  String pass = gPref.getString("pass", "");

  WiFi.disconnect(false, false);
  delay(60);
  WiFi.scanDelete();
  const int n = WiFi.scanNetworks(false, false, false, 300);
  int best = -1, bestRssi = -128;
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) != ssid) continue;
    const int c = WiFi.channel(i);
    if (c < 1 || c > 14) continue;                 // 2.4GHz links only
    if (WiFi.RSSI(i) > bestRssi) { best = i; bestRssi = WiFi.RSSI(i); }
  }
  if (best < 0) {
    Serial.println("wifi: ssid not visible on 2.4GHz, plain retry");
    WiFi.scanDelete();
    WiFi.begin(ssid.c_str(), pass.c_str());
    return;
  }
  const int ch = WiFi.channel(best);
  uint8_t bssid[6];
  memcpy(bssid, WiFi.BSSID(best), 6);
  Serial.printf("wifi: pinning ch=%d rssi=%d bssid=%02x:%02x:%02x:%02x:%02x:%02x\n",
                ch, bestRssi, bssid[0], bssid[1], bssid[2],
                bssid[3], bssid[4], bssid[5]);
  WiFi.begin(ssid.c_str(), pass.c_str(), ch, bssid, true);
  WiFi.scanDelete();
}

}  // namespace

// ---------------------------------------------------------------------------
void netBegin() {
  gPref.begin("clock", false);

  // The reason code is the only honest answer to "why can't it associate":
  // 15 = 4-way handshake timeout (wrong password), 200 = beacon timeout (weak
  // signal), 201 = no AP found, 202 = auth rejected, 205 = connection failed.
  WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
      gLastReason = (int)info.wifi_sta_disconnected.reason;
      Serial.printf("wifi: disconnect reason=%d\n", gLastReason);
    }
  });

  String ssid = gPref.getString("ssid", "");
  String pass = gPref.getString("pass", "");

  if (ssid.length() == 0) {
    startAp();
    return;
  }

  WiFi.mode(WIFI_STA);
  WiFi.setHostname("cyber-clock");
  WiFi.persistent(false);
  // Modem sleep parks the radio between beacons; on some APs the EAPOL frame
  // of the 4-way handshake lands in that gap and is simply lost, which is
  // reported as reason 204 (handshake timeout) even with the right password.
  WiFi.setSleep(false);
  // Retries are driven from netLoop, but gently: an aggressive
  // disconnect+begin loop makes the AP answer with reason 8 (ASSOC_LEAVE)
  // instead of letting us in.
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid.c_str(), pass.c_str());
  // Arduino's begin() writes a zeroed station config, so these have to be
  // applied afterwards and the association restarted.
  //
  // The AP is 802.11ax (HE20) while this chip tops out at 802.11n. The link
  // associates and gets a DHCP lease, then hostapd logs "deauthenticated due
  // to inactivity" every ten seconds - it never receives a frame back.
  // IDF has no station-side A-MPDU switch (the ampdu_* fields live on the AP
  // config, not on wifi_sta_config_t), so the one lever left here is
  // listen_interval: at 1 the station wakes for every beacon instead of every
  // third one, which keeps that inactivity timer from expiring.
  {
    wifi_config_t c;
    memset(&c, 0, sizeof(c));
    if (esp_wifi_get_config(WIFI_IF_STA, &c) == ESP_OK) {
      c.sta.listen_interval  = 1;
      esp_wifi_set_config(WIFI_IF_STA, &c);
      esp_wifi_connect();
    }
    esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);
  }
  gState = NET_CONNECTING;
  gT0      = millis();
  gNextTry = gT0 + RETRY_GAP_MS;
  gRetry   = 0;
  Serial.printf("wifi: trying %s\n", ssid.c_str());
}

void netLoop() {
  const uint32_t now = millis();

  switch (gState) {
    case NET_BOOT:
      break;

    case NET_AP:
      if (gSrv) gSrv->handleClient();
      break;

    case NET_CONNECTING: {
      // The status code is the diagnosis: 1 = the SSID is not on the air at all
      // (5GHz-only network, wrong name, too weak), 4 = wrong password.
      const wl_status_t st = WiFi.status();
      static int lastSt = -1;
      if ((int)st != lastSt) {
        lastSt = (int)st;
        Serial.printf("wifi: status %d  %s\n", lastSt,
                      lastSt == WL_NO_SSID_AVAIL   ? "SSID NOT FOUND"
                    : lastSt == WL_CONNECT_FAILED  ? "auth failed / wrong password"
                    : lastSt == WL_CONNECTION_LOST ? "connection lost"
                    : lastSt == WL_CONNECTED       ? "connected"
                    : lastSt == WL_IDLE_STATUS     ? "idle"
                                                   : "disconnected");
      }
      if (st == WL_CONNECTED) {
        goOnline();
      } else if ((uint32_t)(now - gT0) > CONNECT_TIMEOUT_MS) {
        // credentials are wrong, or the network is gone: let the user fix it
        Serial.println("wifi: giving up, raising setup AP");
        WiFi.disconnect(true);
        startAp();
      } else if ((int32_t)(now - gNextTry) >= 0) {
        gRetry++;
        if (gRetry == 2) {
          // Second retry: pin to the strongest matching BSSID once.
          gNextTry = now + 20000UL;
          connectPinned();
        } else {
          // Otherwise leave it to the driver - reconnect() reuses the stored
          // profile without tearing the association down first.
          gNextTry = now + 15000UL;
          WiFi.reconnect();
          Serial.printf("wifi: retry %d (driver)\n", gRetry);
        }
      }
      break;
    }

    case NET_ONLINE:
      if (WiFi.status() != WL_CONNECTED) {
        gState = NET_CONNECTING;
        gT0    = now;
        WiFi.reconnect();
        Serial.println("wifi: dropped");
        break;
      }
      // hourly re-sync keeps the RC clock honest; configTzTime() restarts SNTP
      if (gResyncDue || (uint32_t)(now - gLastSync) > NTP_RESYNC_MS) {
        configTzTime(TZ_STR, NTP_1, NTP_2, NTP_3);
        gResyncDue = false;
        gLastSync  = now;
      }
      break;
  }
}

NetState netState() { return gState; }
String   netApSsid() { return String(SETUP_SSID); }

String netIp() {
  if (gState == NET_AP)      return WiFi.softAPIP().toString();
  if (gState == NET_ONLINE)  return WiFi.localIP().toString();
  return String("-");
}

bool netTimeValid() {
  return time(nullptr) > 1700000000;      // 2023-11: anything later came from SNTP
}

void netGetLocalTm(struct tm* out) {
  time_t t = time(nullptr);
  localtime_r(&t, out);
}

uint32_t netLastSync() { return gLastSync; }

void netForget() {
  gPref.remove("ssid");
  gPref.remove("pass");
  Serial.println("wifi: credentials wiped");
}

// Which bytes actually reached NVS. Prints the length and a per-character
// class (A=alpha D=digit S=symbol), never the secret itself: enough to spot a
// truncated password, a mangled '&', or a trailing space from the web form.
void netShowCred() {
  String ssid = gPref.getString("ssid", "");
  String pass = gPref.getString("pass", "");
  char classes[72];
  const int n = pass.length();
  for (int i = 0; i < n && i < 64; i++) {
    const char c = pass[i];
    classes[i] = (c >= '0' && c <= '9') ? 'D'
               : (c >= 'a' && c <= 'z') ? 'a'
               : (c >= 'A' && c <= 'Z') ? 'A'
               : (c == ' ')            ? '_'     // a space is the usual suspect
               :                         'S';
  }
  classes[n < 64 ? n : 64] = 0;
  Serial.printf("cred: ssid=\"%s\" (%d)  pass len=%d  %s\n",
                ssid.c_str(), ssid.length(), n, classes);
}

// Blocking (~2-4 s). Prints what the 2.4GHz radio can actually hear, which is
// the fastest way to tell a 5GHz-only SSID from a wrong password.
int netScan() {
  const bool wasSta = (gState == NET_CONNECTING || gState == NET_ONLINE);
  Serial.printf("scan: heap=%u  mode=%d\n", (unsigned)ESP.getFreeHeap(), (int)WiFi.getMode());
  // A scan issued while the station is mid-association comes back -2, so drop
  // the association first and rebuild it afterwards.
  WiFi.disconnect();
  delay(400);
  WiFi.scanDelete();
  Serial.println("scan: looking around...");
  const int n = WiFi.scanNetworks();
  Serial.printf("scan: %d network(s)\n", n);
  for (int i = 0; i < n; i++) {
    Serial.printf("  %-24s rssi=%4d  ch=%2d  enc=%d\n",
                  WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.channel(i),
                  (int)WiFi.encryptionType(i));
  }
  WiFi.scanDelete();

  if (wasSta) {                       // resuming: restart the association
    String ssid = gPref.getString("ssid", "");
    String pass = gPref.getString("pass", "");
    WiFi.disconnect();
    delay(200);
    WiFi.begin(ssid.c_str(), pass.c_str());
    gState   = NET_CONNECTING;
    gT0      = millis();
    gNextTry = gT0 + RETRY_GAP_MS;
    gRetry   = 0;
    Serial.printf("wifi: retrying %s\n", ssid.c_str());
  }
  return n;
}

int netLastReason() { return gLastReason; }

String netTargetSsid() { return gPref.getString("ssid", ""); }
