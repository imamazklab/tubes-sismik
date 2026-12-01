#include "network.h"

#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>

#include "config.h"
#include "shared.h"
#include "settings.h"
#include "firebase.h"

static WebServer webServer(80);
static DNSServer dnsServer;

static WifiState netState = NET_OFF;
static bool      netPortalActive = false;
static uint32_t  netPortalDeadline = 0;
static uint32_t  netWifiDeadline = 0;
static uint32_t  netLastReconnectAt = 0;

static void startSTA() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(g_savedSsid.c_str(), g_savedPass.c_str());
  netWifiDeadline = millis() + STA_TIMEOUT_MS;
  netState = NET_CONNECTING;
  setSharedWifiState(NET_CONNECTING);
  setSharedActiveSsid(g_savedSsid.c_str());
}

static void startPortal() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP);
  WiFi.softAP("Auramist-Setup");
  dnsServer.start(53, "*", WiFi.softAPIP());
  webServer.begin();

  netPortalActive = true;
  netState = NET_PORTAL;
  netPortalDeadline = millis() + PORTAL_TIMEOUT_MS;
  setSharedPortal(true);
  setSharedWifiState(NET_PORTAL);
}

static void stopPortal() {
  dnsServer.stop();
  webServer.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  netPortalActive = false;
  setSharedPortal(false);
}

static void exitPortal(bool trySta) {
  stopPortal();
  if (trySta && g_savedSsid.length() > 0) {
    startSTA();
  } else {
    netState = NET_OFF;
    setSharedWifiState(NET_OFF);
  }
}

static void handleNetCommands() {
  uint8_t cmd;
  while (xQueueReceive(qNetCmd, &cmd, 0) == pdTRUE) {
    if (cmd == NET_CMD_PORTAL_ENTER && !netPortalActive) {
      startPortal();
    } else if (cmd == NET_CMD_PORTAL_EXIT && netPortalActive) {
      exitPortal(g_savedSsid.length() > 0);
    }
  }
}

static void wifiStateMachine(uint32_t now) {
  switch (netState) {
    case NET_CONNECTING:
      if (WiFi.status() == WL_CONNECTED) {
        netState = NET_CONNECTED;
        setSharedWifiState(NET_CONNECTED);
        setSharedActiveSsid(g_savedSsid.c_str());
        firebaseOnConnected();
      } else if ((int32_t)(now - netWifiDeadline) >= 0) {
        netState = NET_RECONNECT;
        netLastReconnectAt = now;
        setSharedWifiState(NET_RECONNECT);
      }
      break;

    case NET_RECONNECT:
      if (WiFi.status() == WL_CONNECTED) {
        netState = NET_CONNECTED;
        setSharedWifiState(NET_CONNECTED);
        setSharedActiveSsid(g_savedSsid.c_str());
        firebaseOnConnected();
      } else if (now - netLastReconnectAt >= RECONNECT_MS) {
        netLastReconnectAt = now;
        WiFi.disconnect();
        WiFi.begin(g_savedSsid.c_str(), g_savedPass.c_str());
      }
      break;

    case NET_CONNECTED:
      if (WiFi.status() != WL_CONNECTED) {
        netState = NET_RECONNECT;
        netLastReconnectAt = now;
        setSharedWifiState(NET_RECONNECT);
      }
      break;

    default:
      break;
  }
}

static void handlePortalRoot() {
  String html = F("<!DOCTYPE html><html><head><meta charset='utf-8'>");
  html += F("<meta name='viewport' content='width=device-width,initial-scale=1'>");
  html += F("<title>Auramist Setup</title><style>");
  html += F("body{font-family:sans-serif;background:#111;color:#eee;margin:20px}");
  html += F("input{width:100%;padding:10px;margin:6px 0;font-size:15px;box-sizing:border-box}");
  html += F("button{width:100%;padding:12px;font-size:16px;background:#0a84ff;color:#fff;border:0;border-radius:8px}");
  html += F("</style></head><body><h2>Auramist Setup</h2>");

  html += F("<form method='POST' action='/save'>");
  html += F("<label>SSID WiFi:</label>");
  html += F("<input name='ssid' placeholder='Nama WiFi' autofocus>");
  html += F("<label>Password WiFi:</label>");
  html += F("<input type='password' name='password' placeholder='Password'>");
  html += F("<button type='submit'>Simpan &amp; Hubungkan</button>");
  html += F("</form></body></html>");

  webServer.send(200, "text/html", html);
}

static void handlePortalSave() {
  String ssid = webServer.arg("ssid");
  ssid.trim();
  String pass = webServer.arg("password");

  if (ssid.length() == 0) {
    webServer.send(400, "text/plain", "SSID kosong");
    return;
  }

  saveWifiCredentials(ssid, pass);

  webServer.send(200, "text/html",
                 "<html><body style='font-family:sans-serif'>"
                 "<h3>Tersimpan!</h3><p>Perangkat restart dan mencoba "
                 "terhubung ke WiFi baru.</p></body></html>");
  delay(1000);
  ESP.restart();
}

static void handlePortalNotFound() {
  webServer.sendHeader("Location",
                       String("http://") + WiFi.softAPIP().toString(), true);
  webServer.send(302, "text/plain", "");
}

void networkInit() {
  webServer.on("/", HTTP_GET, handlePortalRoot);
  webServer.on("/save", HTTP_POST, handlePortalSave);
  webServer.onNotFound(handlePortalNotFound);
}

void taskNetwork(void *pvParameters) {
  (void)pvParameters;
  TickType_t lastWake = xTaskGetTickCount();

  if (g_savedSsid.length() == 0) {
    startPortal();
  } else {
    startSTA();
  }

  for (;;) {
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(TICK_NETWORK_MS));
    uint32_t now = millis();

    handleNetCommands();

    if (netPortalActive) {
      dnsServer.processNextRequest();
      webServer.handleClient();
      if ((int32_t)(now - netPortalDeadline) >= 0) {
        exitPortal(g_savedSsid.length() > 0);
      }
      continue;
    }

    wifiStateMachine(now);

    // Sinkronisasi Firebase (live/config/history + NTP)
    firebaseTick(now);
  }
}
