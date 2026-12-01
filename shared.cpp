#include "shared.h"

SharedState g_state;
SemaphoreHandle_t g_mutex = NULL;
QueueHandle_t qBuzzer = NULL;
QueueHandle_t qConfigSync = NULL;
QueueHandle_t qNetCmd = NULL;

String g_savedSsid, g_savedPass;

void sharedInit() {
  g_mutex     = xSemaphoreCreateMutex();
  qBuzzer     = xQueueCreate(8, sizeof(BuzzerEvent));
  qConfigSync = xQueueCreate(8, sizeof(uint8_t));
  qNetCmd     = xQueueCreate(4, sizeof(uint8_t));
}

Snapshot takeSnapshot() {
  Snapshot s;
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  s.temp      = g_state.temp;
  s.hum       = g_state.hum;
  s.pressHpa  = g_state.pressHpa;
  s.gasKohm   = g_state.gasKohm;
  s.sensorOk  = g_state.sensorOk;
  s.vocAlarm  = g_state.vocAlarm;
  s.relayOn   = g_state.relayOn;
  s.mode      = g_state.mode;
  s.page      = g_state.page;
  s.wifiState = g_state.wifiState;
  s.setpoint  = g_state.setpoint;
  s.hysteresis = g_state.hysteresis;
  s.vocLimit  = g_state.vocLimit;
  s.manualOn  = g_state.manualOn;
  s.buzzerEn  = g_state.buzzerEn;
  s.portalActive = g_state.portalActive;
  s.lastBtnActivity = g_state.lastBtnActivity;
  strncpy(s.activeSsid, g_state.activeSsid, sizeof(s.activeSsid) - 1);
  s.activeSsid[sizeof(s.activeSsid) - 1] = '\0';
  xSemaphoreGive(g_mutex);
  return s;
}

InputView takeInputView() {
  InputView v;
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  v.mode            = g_state.mode;
  v.manualOn        = g_state.manualOn;
  v.vocAlarm        = g_state.vocAlarm;
  v.buzzerEn        = g_state.buzzerEn;
  v.portalActive    = g_state.portalActive;
  v.wifiState       = g_state.wifiState;
  v.alarmCycleStart = g_state.alarmCycleStart;
  v.hum             = g_state.hum;
  v.setpoint        = g_state.setpoint;
  v.hysteresis      = g_state.hysteresis;
  v.sensorOk        = g_state.sensorOk;
  xSemaphoreGive(g_mutex);
  return v;
}

void setSharedWifiState(uint8_t st) {
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  g_state.wifiState = st;
  xSemaphoreGive(g_mutex);
}

void setSharedPortal(bool active) {
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  g_state.portalActive = active;
  xSemaphoreGive(g_mutex);
}

void setSharedRelay(bool on) {
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  g_state.relayOn = on;
  xSemaphoreGive(g_mutex);
}

void setSharedActiveSsid(const char *ssid) {
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  if (ssid) {
    strncpy(g_state.activeSsid, ssid, sizeof(g_state.activeSsid) - 1);
    g_state.activeSsid[sizeof(g_state.activeSsid) - 1] = '\0';
  } else {
    g_state.activeSsid[0] = '\0';
  }
  xSemaphoreGive(g_mutex);
}
