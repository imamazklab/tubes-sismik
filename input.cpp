#include "input.h"

#include "config.h"
#include "shared.h"
#include "settings.h"

static ButtonState buttons[BTN_COUNT] = {
  {BTN_MODE_PIN, false, false, 0, 0, false},
  {BTN_DOWN_PIN, false, false, 0, 0, false},
  {BTN_UP_PIN,   false, false, 0, 0, false}
};

static uint32_t gSnoozeUntil = 0;
static bool     gHumidifierOn = false;      // state logis (hasil pulse tombol)
static bool     gRelayPulseActive = false;
static uint32_t gRelayPulseEnd = 0;

static void requestBeep(uint16_t durMs) {
  BuzzerEvent ev = { durMs };
  xQueueSend(qBuzzer, &ev, 0);
}

static void sendNetCmd(uint8_t cmd) {
  xQueueSend(qNetCmd, &cmd, 0);
}

static void nextPage() {
  uint8_t pg;
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  pg = g_state.page;
  xSemaphoreGive(g_mutex);

  uint8_t np;
  switch (pg) {
    case PAGE_HOME:     np = PAGE_SETPOINT; break;
    case PAGE_SETPOINT: np = PAGE_HYST;     break;
    case PAGE_HYST:     np = PAGE_VOCLIMIT; break;
    case PAGE_VOCLIMIT: np = PAGE_MODE;     break;
    case PAGE_MODE:     np = PAGE_BUZZER;   break;
    case PAGE_BUZZER:   np = PAGE_WIFI;     break;
    case PAGE_WIFI:     np = PAGE_HOME;     break;
    default:            np = PAGE_HOME;     break;
  }

  // Simpan otomatis saat keluar dari halaman Buzzer
  if (pg == PAGE_BUZZER) {
    saveSettings();
    notifyConfigChanged();
  }

  xSemaphoreTake(g_mutex, portMAX_DELAY);
  g_state.page = np;
  xSemaphoreGive(g_mutex);
}

static void applyAdjust(int dir) {
  bool changed = false;

  xSemaphoreTake(g_mutex, portMAX_DELAY);
  uint8_t pg = g_state.page;

  if (pg == PAGE_HOME) {
    // DOWN saat alarm aktif = snooze (prioritas di atas kontrol manual)
    if (dir < 0 && g_state.vocAlarm) {
      xSemaphoreGive(g_mutex);
      gSnoozeUntil = millis() + SNOOZE_MS;
      return;
    }
    if (g_state.mode == 1) {
      bool ns = (dir > 0);
      if (g_state.manualOn != ns) {
        g_state.manualOn = ns;
        changed = true;
      }
    }
  } else {
    switch (pg) {
      case PAGE_SETPOINT: {
        int v = (int)g_state.setpoint + ((dir > 0) ? 1 : -1);
        g_state.setpoint = (uint8_t)constrain(v, 20, 90);
        changed = true;
        break;
      }
      case PAGE_HYST: {
        int v = (int)g_state.hysteresis + ((dir > 0) ? 1 : -1);
        g_state.hysteresis = (uint8_t)constrain(v, 1, 10);
        changed = true;
        break;
      }
      case PAGE_VOCLIMIT: {
        int v = (int)g_state.vocLimit + ((dir > 0) ? 10 : -10);
        g_state.vocLimit = (uint16_t)constrain(v, 50, 1000);
        changed = true;
        break;
      }
      case PAGE_MODE:
        g_state.mode = (dir > 0) ? 1 : 0;
        changed = true;
        break;
      case PAGE_BUZZER:
        g_state.buzzerEn = (dir > 0);
        changed = true;
        break;
      default:
        break;
    }
  }
  xSemaphoreGive(g_mutex);

  if (changed) {
    saveSettings();
    notifyConfigChanged();
  }
}

static void handleShortPress(uint8_t id) {
  bool inPortal;
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  inPortal = g_state.portalActive;
  g_state.lastBtnActivity = millis();
  xSemaphoreGive(g_mutex);
  if (inPortal) return;

  if (id == BTN_MODE) {
    requestBeep(BEEP_MODE_MS);
    nextPage();
    return;
  }
  applyAdjust(id == BTN_UP ? +1 : -1);
}

static void handleLongPress(uint8_t id) {
  if (id != BTN_MODE) return;

  bool inPortal;
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  inPortal = g_state.portalActive;
  g_state.lastBtnActivity = millis();
  if (!inPortal) g_state.page = PAGE_HOME;
  xSemaphoreGive(g_mutex);

  sendNetCmd(inPortal ? NET_CMD_PORTAL_EXIT : NET_CMD_PORTAL_ENTER);
}

static void buttonsTick(uint32_t now) {
  for (uint8_t i = 0; i < BTN_COUNT; i++) {
    ButtonState &b = buttons[i];
    bool reading = (digitalRead(b.pin) == HIGH);  // active-high: ditekan = HIGH

    if (reading != b.raw) {
      b.raw = reading;
      b.rawChangedAt = now;
    }
    if ((now - b.rawChangedAt) < DEBOUNCE_MS) continue;

    if (reading && !b.stablePressed) {
      b.stablePressed = true;
      b.pressedAt = now;
      b.longFired = false;
    } else if (!reading && b.stablePressed) {
      b.stablePressed = false;
      if (!b.longFired) handleShortPress(i);
    }

    if (b.stablePressed && !b.longFired &&
        (now - b.pressedAt) >= LONGPRESS_MS) {
      b.longFired = true;
      handleLongPress(i);
    }
  }
}

void inputInit() {
  // Relay: latch HIGH dulu agar tidak aktif saat boot
  digitalWrite(RELAY_PIN, HIGH);
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, HIGH);

  // Buzzer active-low: latch HIGH agar diam saat boot
  digitalWrite(BUZZER_PIN, HIGH);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, HIGH);

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  // Modul tombol 3-pin (VCC/GND/OUT), active-high
  for (uint8_t i = 0; i < BTN_COUNT; i++) {
    pinMode(buttons[i].pin, INPUT_PULLDOWN);
  }
}

void taskInputActuator(void *pvParameters) {
  (void)pvParameters;
  TickType_t lastWake = xTaskGetTickCount();
  uint32_t beepUntil = 0;

  for (;;) {
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(TICK_INPUT_MS));
    uint32_t now = millis();

    InputView v = takeInputView();

    buttonsTick(now);

    // Timeout menu: kembali ke Home setelah 20 dtk tanpa aktivitas.
    // Berlaku untuk semua halaman (setting maupun WiFi).
    xSemaphoreTake(g_mutex, portMAX_DELAY);
    if (g_state.page != PAGE_HOME && !g_state.portalActive &&
        (now - g_state.lastBtnActivity) >= MENU_IDLE_TIMEOUT_MS) {
      g_state.page = PAGE_HOME;
    }
    xSemaphoreGive(g_mutex);

    // Relay: emulasi tekan tombol humidifier.
    // Idle HIGH; "tekan" = LOW selama RELAY_PULSE_MS lalu kembali HIGH.
    if (gRelayPulseActive) {
      if ((int32_t)(now - gRelayPulseEnd) >= 0) {
        digitalWrite(RELAY_PIN, HIGH);   // pulse selesai
        gRelayPulseActive = false;
      }
    } else {
      bool desired;
      if (v.mode == 1) {
        desired = v.manualOn;
      } else if (!v.sensorOk) {
        desired = gHumidifierOn;         // tunggu data sensor valid
      } else if (v.hum < (float)v.setpoint - (float)v.hysteresis) {
        desired = true;
      } else if (v.hum >= (float)v.setpoint) {
        desired = false;
      } else {
        desired = gHumidifierOn;         // dalam band hysteresis: tahan
      }

      if (desired != gHumidifierOn) {
        bool newState = !gHumidifierOn;
        gHumidifierOn = newState;
        setSharedRelay(newState);
        requestBeep(newState ? BEEP_ON_MS : BEEP_OFF_MS);

        digitalWrite(RELAY_PIN, LOW);             // tekan tombol
        gRelayPulseActive = true;
        gRelayPulseEnd = now + RELAY_PULSE_MS;
      }
    }

    // Buzzer queue -> timer beep
    BuzzerEvent ev;
    while (xQueueReceive(qBuzzer, &ev, 0) == pdTRUE) {
      beepUntil = now + ev.durMs;
    }

    bool out = false;
    if (v.buzzerEn) {
      if ((int32_t)(now - beepUntil) < 0) {
        out = true;
      } else if (v.vocAlarm && (int32_t)(now - gSnoozeUntil) >= 0) {
        uint32_t phase = (now - v.alarmCycleStart) % ALARM_PERIOD_MS;
        out = (phase < ALARM_ON_MS);
      }
    }
    digitalWrite(BUZZER_PIN, out ? LOW : HIGH);  // active-low

    // LED status WiFi
    bool led;
    switch (v.wifiState) {
      case NET_CONNECTED: led = true; break;
      case NET_PORTAL:    led = (now % 200) < 100; break;
      default:            led = (now % 1000) < 500; break;
    }
    digitalWrite(LED_PIN, led ? HIGH : LOW);
  }
}
