#pragma once

#include <Arduino.h>

// =====================================================
//  Konfigurasi global AURAMIST
//  Pin, konstanta waktu, kredensial Firebase, tipe data
// =====================================================

// ---------------- Pin ----------------
#define TFT_SCLK 2
#define TFT_MOSI 3
#define TFT_RST  4
#define TFT_DC   5
#define TFT_CS  -1

#define SDA_PIN     6
#define SCL_PIN     7
#define BME680_ADDR 0x77

#define RELAY_PIN  22   // pulse HIGH-LOW-HIGH (emulasi tombol)
#define BUZZER_PIN 1    // active-low: LOW = bunyi
#define LED_PIN    23

#define BTN_MODE_PIN 19
#define BTN_DOWN_PIN 20
#define BTN_UP_PIN   21

// ---------------- Waktu (ms) ----------------
const uint32_t TICK_INPUT_MS      = 20;
const uint32_t TICK_SENSOR_MS     = 1000;
const uint32_t TICK_DISPLAY_MS    = 100;
const uint32_t TICK_NETWORK_MS    = 20;

const uint32_t DEBOUNCE_MS        = 50;
const uint32_t LONGPRESS_MS       = 3000;
const uint32_t STA_TIMEOUT_MS     = 15000;
const uint32_t RECONNECT_MS       = 10000;
const uint32_t PORTAL_TIMEOUT_MS  = 180000UL;
const uint32_t SNOOZE_MS          = 60000UL;
const uint32_t MENU_IDLE_TIMEOUT_MS = 20000;   // kembali ke Home

const uint32_t BEEP_MODE_MS       = 60;
const uint32_t BEEP_OFF_MS        = 200;
const uint32_t BEEP_ON_MS         = 200;
const uint32_t ALARM_ON_MS        = 200;
const uint32_t ALARM_PERIOD_MS    = 2200;
const float    ALARM_CLEAR_MARGIN = 10.0f;
const uint32_t RELAY_PULSE_MS     = 100;

#define GRAY   0x8410
#define DKGRAY 0x4208

// ---------------- FreeRTOS ----------------
#define STACK_INPUT   3072
#define STACK_SENSOR  4096
#define STACK_DISPLAY 4096
#define STACK_NETWORK 8192

#define PRIO_INPUT    3
#define PRIO_SENSOR   2
#define PRIO_DISPLAY  2
#define PRIO_NETWORK  1

// ---------------- Firebase Realtime Database ----------------
//   FB_HOST : host RTDB tanpa "https://"
//   FB_AUTH : database secret / ID token
#define FB_HOST "auramist-el3012-default-rtdb.asia-southeast1.firebasedatabase.app"
#define FB_AUTH "5xUeXkux0NiEAbkgPpHzhfLjzq2RBCxmJTttW2Xg"

const uint32_t FB_LIVE_MS       = 2000;
const uint32_t FB_CONFIG_MS     = 5000;
const uint32_t FB_HISTORY_MS    = 300000UL;
const uint32_t FB_LOCAL_LOCK_MS = 5000;
const uint32_t FB_IDLE_POLL_MS  = 2000;

// =====================================================
//  Tipe data
// =====================================================
enum Page : uint8_t {
  PAGE_HOME = 0,
  PAGE_SETPOINT,
  PAGE_HYST,
  PAGE_VOCLIMIT,
  PAGE_MODE,
  PAGE_BUZZER,
  PAGE_WIFI
};

enum WifiState : uint8_t {
  NET_OFF = 0,
  NET_CONNECTING,
  NET_CONNECTED,
  NET_RECONNECT,
  NET_PORTAL
};

enum BtnId : uint8_t { BTN_MODE = 0, BTN_DOWN, BTN_UP, BTN_COUNT };

enum NetCmd : uint8_t {
  NET_CMD_PORTAL_ENTER = 1,
  NET_CMD_PORTAL_EXIT
};

struct SharedState {
  // Sensor
  float    temp, hum, pressHpa, gasKohm;
  bool     sensorOk;
  bool     vocAlarm;
  bool     relayOn;             // state logis humidifier (hasil pulse)
  uint32_t alarmCycleStart;
  // Config
  uint8_t  mode;                // 0 = AUTO, 1 = MANUAL
  uint8_t  setpoint;
  uint8_t  hysteresis;
  uint16_t vocLimit;
  bool     manualOn;
  bool     buzzerEn;
  // UI & jaringan
  uint8_t  page;
  uint8_t  wifiState;
  bool     portalActive;
  uint32_t lastBtnActivity;
  char     activeSsid[33];
};

// Salinan untuk task display
struct Snapshot {
  float    temp, hum, pressHpa, gasKohm;
  bool     sensorOk, vocAlarm, relayOn;
  uint8_t  mode, page, wifiState;
  uint8_t  setpoint, hysteresis;
  uint16_t vocLimit;
  bool     manualOn, buzzerEn, portalActive;
  uint32_t lastBtnActivity;
  char     activeSsid[33];
};

// Salinan untuk task input
struct InputView {
  uint8_t  mode;
  bool     manualOn, vocAlarm, buzzerEn, portalActive;
  uint8_t  wifiState;
  uint32_t alarmCycleStart;
  float    hum;
  uint8_t  setpoint, hysteresis;
  bool     sensorOk;
};

struct BuzzerEvent {
  uint16_t durMs;
};

struct ButtonState {
  uint8_t  pin;
  bool     raw;
  bool     stablePressed;
  uint32_t rawChangedAt;
  uint32_t pressedAt;
  bool     longFired;
};
