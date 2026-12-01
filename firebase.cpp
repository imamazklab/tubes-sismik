#include "firebase.h"

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>

#include "config.h"
#include "shared.h"
#include "settings.h"

static WiFiClientSecure fbClient;
static bool     fbNtpStarted = false;
static bool     fbInitialGetPending = true;
static bool     fbConfigPushPending = false;
static uint32_t fbLocalLockUntil = 0;
static uint32_t fbLastLiveAt = 0;
static uint32_t fbLastConfigPollAt = 0;
static uint32_t fbLastHistoryAt = 0;

static bool fbConfigured() {
  return FB_AUTH[0] != '\0' && strncmp(FB_HOST, "xxxx", 4) != 0;
}

static void ensureFbClient() {
  static bool ready = false;
  if (!ready) {
    fbClient.setInsecure();   // demo: tanpa verifikasi sertifikat TLS
    ready = true;
  }
}

void firebaseOnConnected() {
  if (!fbConfigured()) return;
  if (!fbNtpStarted) {
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    fbNtpStarted = true;
  }
  fbInitialGetPending = true;   // GET config sekali setelah (re)connect
  fbLastConfigPollAt = 0;
}

static bool fbTimeSynced() {
  return time(nullptr) > 1700000000;
}

static bool fbRequest(const char *method, const String &path,
                      const String &body, String *out) {
  if (WiFi.status() != WL_CONNECTED) return false;

  ensureFbClient();

  String url = "https://" + String(FB_HOST) + path +
               ".json?auth=" + String(FB_AUTH);

  HTTPClient http;
  http.setReuse(true);
  if (!http.begin(fbClient, url)) return false;
  http.setTimeout(6000);
  http.addHeader("Content-Type", "application/json");

  int code;
  if (!strcmp(method, "GET"))        code = http.GET();
  else if (!strcmp(method, "PATCH")) code = http.sendRequest("PATCH", body);
  else if (!strcmp(method, "POST"))  code = http.sendRequest("POST", body);
  else                               code = -1;

  bool ok = (code >= 200 && code < 300);
  if (ok && out) *out = http.getString();

  http.end();
  return ok;
}

// Parser JSON minimal untuk schema config
static bool jsonGetNumber(const String &json, const char *key, double &out) {
  String pat = String("\"") + key + "\"";
  int i = json.indexOf(pat);
  if (i < 0) return false;
  int c = json.indexOf(':', i + pat.length());
  if (c < 0) return false;
  out = atof(json.c_str() + c + 1);
  return true;
}

static bool jsonGetBool(const String &json, const char *key, bool &out) {
  String pat = String("\"") + key + "\"";
  int i = json.indexOf(pat);
  if (i < 0) return false;
  int c = json.indexOf(':', i + pat.length());
  if (c < 0) return false;
  int t = json.indexOf("true", c);
  int f = json.indexOf("false", c);
  if (t < 0 && f < 0) return false;
  out = (t >= 0 && (f < 0 || t < f));
  return true;
}

static void applyCloudConfig(const String &json) {
  if ((int32_t)(millis() - fbLocalLockUntil) < 0) {
    return;
  }

  double d;
  bool b;
  bool any = false;

  xSemaphoreTake(g_mutex, portMAX_DELAY);
  if (jsonGetNumber(json, "mode", d)) {
    g_state.mode = (d > 0.5) ? 1 : 0;
    any = true;
  }
  if (jsonGetNumber(json, "setpoint", d)) {
    g_state.setpoint = (uint8_t)constrain((int)(d + 0.5), 20, 90);
    any = true;
  }
  if (jsonGetNumber(json, "hysteresis", d)) {
    g_state.hysteresis = (uint8_t)constrain((int)(d + 0.5), 1, 10);
    any = true;
  }
  if (jsonGetNumber(json, "voc_limit", d)) {
    g_state.vocLimit = (uint16_t)constrain((int)(d + 0.5), 50, 1000);
    any = true;
  }
  if (jsonGetBool(json, "manual_on", b)) {
    g_state.manualOn = b;
    any = true;
  }
  if (jsonGetBool(json, "buzzer_en", b)) {
    g_state.buzzerEn = b;
    any = true;
  }
  xSemaphoreGive(g_mutex);

  if (any) {
    saveSettings();
  }
}

static String fbLiveBody(const Snapshot &s) {
  char buf[192];
  snprintf(buf, sizeof(buf),
           "{\"temp\":%.2f,\"hum\":%.2f,\"press\":%.1f,\"voc\":%.1f,"
           "\"humidifier_on\":%s,\"last_sync\":%ld}",
           s.temp, s.hum, s.pressHpa, s.gasKohm,
           s.relayOn ? "true" : "false", (long)time(nullptr));
  return String(buf);
}

static String fbConfigBody(const Snapshot &s) {
  char buf[192];
  snprintf(buf, sizeof(buf),
           "{\"mode\":%u,\"setpoint\":%u,\"hysteresis\":%u,"
           "\"voc_limit\":%.1f,\"manual_on\":%s,\"buzzer_en\":%s}",
           (unsigned)s.mode, (unsigned)s.setpoint, (unsigned)s.hysteresis,
           (double)s.vocLimit,
           s.manualOn ? "true" : "false",
           s.buzzerEn ? "true" : "false");
  return String(buf);
}

static String fbHistoryBody(const Snapshot &s) {
  time_t now = time(nullptr);

  char buf[224];
  snprintf(buf, sizeof(buf),
           "{\"ts\":%ld,\"temp\":%.2f,\"hum\":%.2f,"
           "\"press\":%.1f,\"voc\":%.1f}",
           (long)now, s.temp, s.hum, s.pressHpa, s.gasKohm);
  return String(buf);
}

static void fbSyncTick(uint32_t now) {
  // 1) PATCH config hasil perubahan lokal (prioritas lokal)
  if (fbConfigPushPending) {
    fbConfigPushPending = false;
    Snapshot s = takeSnapshot();
    if (!fbRequest("PATCH", "/auramist/config", fbConfigBody(s), NULL)) {
      fbConfigPushPending = true;   // coba lagi tick berikutnya
    }
  }

  // 2) GET config: sekali setelah (re)connect, lalu polling
  bool pollDue = fbInitialGetPending ||
                 (now - fbLastConfigPollAt >= FB_CONFIG_MS);
  if (pollDue && (int32_t)(now - fbLocalLockUntil) >= 0) {
    Snapshot s = takeSnapshot();
    bool idleEnough = (now - s.lastBtnActivity) >= FB_IDLE_POLL_MS;
    if (fbInitialGetPending || (s.page == PAGE_HOME && idleEnough)) {
      fbLastConfigPollAt = now;
      String resp;
      if (fbRequest("GET", "/auramist/config", "", &resp)) {
        fbInitialGetPending = false;
        applyCloudConfig(resp);
      }
    }
  }

  // 3) Telemetri live
  if (now - fbLastLiveAt >= FB_LIVE_MS) {
    fbLastLiveAt = now;
    Snapshot s = takeSnapshot();
    if (s.sensorOk) {
      fbRequest("PATCH", "/auramist/live", fbLiveBody(s), NULL);
    }
  }

  // 4) History
  if (now - fbLastHistoryAt >= FB_HISTORY_MS) {
    fbLastHistoryAt = now;
    Snapshot s = takeSnapshot();
    if (s.sensorOk) {
      fbRequest("POST", "/auramist/history", fbHistoryBody(s), NULL);
    }
  }
}

void firebaseTick(uint32_t now) {
  // Perubahan config lokal: prioritas lokal + local lock
  uint8_t evt;
  while (xQueueReceive(qConfigSync, &evt, 0) == pdTRUE) {
    fbLocalLockUntil = now + FB_LOCAL_LOCK_MS;
    fbConfigPushPending = true;
  }

  if (!fbConfigured()) return;
  if (WiFi.status() != WL_CONNECTED) return;
  if (!fbTimeSynced()) return;

  fbSyncTick(now);
}
