#include "settings.h"

#include <Preferences.h>

#include "config.h"
#include "shared.h"

static Preferences prefs;

void loadSettings() {
  g_state.mode       = prefs.getUChar("mode", 0);
  g_state.setpoint   = prefs.getUChar("setpoint", 60);
  g_state.hysteresis = prefs.getUChar("hyst", 3);
  g_state.vocLimit   = prefs.getUShort("voclim", 200);
  g_state.manualOn   = prefs.getBool("manual", false);
  g_state.buzzerEn   = prefs.getBool("buzz", true);

  g_savedSsid = prefs.getString("ssid", "");
  g_savedPass = prefs.getString("pass", "");

  // Migrasi sekali dari skema multi-WiFi lama (wifi0_*)
  if (g_savedSsid.length() == 0 && prefs.isKey("wifi0_ssid")) {
    String s = prefs.getString("wifi0_ssid", "");
    if (s.length() > 0) {
      g_savedSsid = s;
      g_savedPass = prefs.getString("wifi0_pass", "");
      prefs.putString("ssid", g_savedSsid);
      prefs.putString("pass", g_savedPass);
    }
  }

  if (g_state.mode > 1) g_state.mode = 0;
  g_state.setpoint   = (uint8_t)constrain(g_state.setpoint, 20, 90);
  g_state.hysteresis = (uint8_t)constrain(g_state.hysteresis, 1, 10);
  g_state.vocLimit   = (uint16_t)constrain(g_state.vocLimit, 50, 1000);

  // Humidifier selalu OFF saat boot; pulse pertama = ON
  g_state.manualOn = false;
}

void saveSettings() {
  uint8_t mode, setpoint, hysteresis;
  uint16_t vocLimit;
  bool manualOn, buzzerEn;

  xSemaphoreTake(g_mutex, portMAX_DELAY);
  mode       = g_state.mode;
  setpoint   = g_state.setpoint;
  hysteresis = g_state.hysteresis;
  vocLimit   = g_state.vocLimit;
  manualOn   = g_state.manualOn;
  buzzerEn   = g_state.buzzerEn;
  xSemaphoreGive(g_mutex);

  prefs.putUChar("mode", mode);
  prefs.putUChar("setpoint", setpoint);
  prefs.putUChar("hyst", hysteresis);
  prefs.putUShort("voclim", vocLimit);
  prefs.putBool("manual", manualOn);
  prefs.putBool("buzz", buzzerEn);
}

void saveWifiCredentials(const String &ssid, const String &pass) {
  g_savedSsid = ssid;
  g_savedPass = pass;
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
}

void notifyConfigChanged() {
  uint8_t evt = 1;
  xQueueSend(qConfigSync, &evt, 0);
}

void settingsInit() {
  prefs.begin("auramist", false);
  loadSettings();
}
