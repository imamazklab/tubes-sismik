#include "display_ui.h"

#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>

#include "config.h"
#include "shared.h"

static Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);

void displayInit() {
  SPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.init(240, 240, SPI_MODE3);
  tft.setSPISpeed(20000000);
  tft.invertDisplay(true);
  tft.setRotation(2);
}

static void drawCentered(const char *text, int16_t y, uint8_t size, uint16_t color) {
  tft.setTextSize(size);
  tft.setTextColor(color);
  int16_t w = (int16_t)(strlen(text) * 6 * size);
  tft.setCursor((240 - w) / 2, y);
  tft.print(text);
}

static void drawValueAt(int16_t x, int16_t y, const char *text, uint16_t color) {
  tft.fillRect(x, y, 112, 16, ST77XX_BLACK);
  tft.setTextSize(2);
  tft.setTextColor(color);
  tft.setCursor(x, y);
  tft.print(text);
}

static void drawHomeStatic() {
  tft.fillScreen(ST77XX_BLACK);

  tft.setTextSize(2);
  tft.setTextColor(ST77XX_CYAN);
  tft.setCursor(6, 2);
  tft.print("AURAMIST");
  tft.drawFastHLine(0, 22, 240, DKGRAY);

  tft.setTextSize(1);
  tft.setTextColor(GRAY);
  tft.setCursor(8, 28);   tft.print("SUHU");
  tft.setCursor(128, 28); tft.print("KELEMBAPAN");
  tft.setCursor(8, 70);   tft.print("TEKANAN");
  tft.setCursor(128, 70); tft.print("VOC (GAS)");

  tft.drawFastHLine(0, 108, 240, DKGRAY);
  drawCentered("MODE: menu  |  MODE 3dtk: WiFi", 214, 1, DKGRAY);
}

static void drawHomeDynamic(const Snapshot &s) {
  char buf[24];

  const char *tag;
  uint16_t tagColor;
  switch (s.wifiState) {
    case NET_CONNECTED: tag = "STA"; tagColor = ST77XX_GREEN;  break;
    case NET_PORTAL:    tag = "AP";  tagColor = ST77XX_CYAN;   break;
    case NET_CONNECTING:
    case NET_RECONNECT: tag = "REC"; tagColor = ST77XX_YELLOW; break;
    default:             tag = "OFF"; tagColor = ST77XX_RED;    break;
  }
  tft.fillRect(150, 2, 88, 16, ST77XX_BLACK);
  tft.setTextSize(2);
  tft.setTextColor(tagColor);
  tft.setCursor(240 - 6 - (int16_t)(strlen(tag) * 12), 2);
  tft.print(tag);

  if (s.sensorOk) {
    snprintf(buf, sizeof(buf), "%.2f C", s.temp);
    drawValueAt(8, 40, buf, ST77XX_YELLOW);
    snprintf(buf, sizeof(buf), "%.1f %%RH", s.hum);
    drawValueAt(128, 40, buf, ST77XX_CYAN);
    snprintf(buf, sizeof(buf), "%.0f hPa", s.pressHpa);
    drawValueAt(8, 82, buf, ST77XX_GREEN);
    snprintf(buf, sizeof(buf), "%.0f kOhm", s.gasKohm);
    drawValueAt(128, 82, buf, ST77XX_MAGENTA);
  } else {
    drawValueAt(8, 40, "--", GRAY);
    drawValueAt(128, 40, "--", GRAY);
    drawValueAt(8, 82, "--", GRAY);
    drawValueAt(128, 82, "--", GRAY);
  }

  tft.fillRect(6, 116, 228, 16, ST77XX_BLACK);
  tft.setTextSize(2);
  tft.setTextColor(s.relayOn ? ST77XX_GREEN : GRAY);
  tft.setCursor(6, 116);
  tft.printf("Humidifier: %s", s.relayOn ? "ON" : "OFF");

  tft.fillRect(6, 136, 228, 16, ST77XX_BLACK);
  tft.setTextColor(ST77XX_WHITE);
  tft.setCursor(6, 136);
  tft.printf("Mode: %s", s.mode == 1 ? "MANUAL" : "AUTO");

  tft.fillRect(6, 156, 228, 16, ST77XX_BLACK);
  tft.setTextColor(s.buzzerEn ? ST77XX_GREEN : GRAY);
  tft.setCursor(6, 156);
  tft.printf("Buzzer: %s", s.buzzerEn ? "ON" : "OFF");

  tft.fillRect(6, 178, 228, 16, ST77XX_BLACK);
  const char *udara;
  uint16_t udaraColor;
  if (!s.sensorOk)     { udara = "--";    udaraColor = GRAY; }
  else if (s.vocAlarm) { udara = "BURUK"; udaraColor = ST77XX_RED; }
  else                 { udara = "BAIK";  udaraColor = ST77XX_GREEN; }
  tft.setTextColor(udaraColor);
  tft.setCursor(6, 178);
  tft.printf("Udara: %s", udara);
}

static void settingText(const Snapshot &s, const char **title,
                        char *value, size_t vlen) {
  switch (s.page) {
    case PAGE_SETPOINT:
      *title = "SETPOINT";
      snprintf(value, vlen, "%u %%RH", (unsigned)s.setpoint);
      break;
    case PAGE_HYST:
      *title = "HISTERESIS";
      snprintf(value, vlen, "%u %%", (unsigned)s.hysteresis);
      break;
    case PAGE_VOCLIMIT:
      *title = "VOC LIMIT";
      snprintf(value, vlen, "%u kOhm", (unsigned)s.vocLimit);
      break;
    case PAGE_MODE:
      *title = "MODE";
      snprintf(value, vlen, "%s", (s.mode == 1) ? "MANUAL" : "AUTO");
      break;
    case PAGE_BUZZER:
      *title = "BUZZER";
      snprintf(value, vlen, "%s", s.buzzerEn ? "ON" : "OFF");
      break;
    default:
      *title = "";
      value[0] = '\0';
      break;
  }
}

static void drawSettingsPage(const Snapshot &s) {
  tft.fillScreen(ST77XX_BLACK);

  const char *title;
  char val[24];
  settingText(s, &title, val, sizeof(val));

  drawCentered(title, 30, 2, ST77XX_CYAN);
  drawCentered(val, 86, 4, ST77XX_YELLOW);
  drawCentered("UP/DOWN: ubah", 170, 1, GRAY);
  drawCentered("MODE: lanjut", 186, 1, GRAY);

  char idx[8];
  snprintf(idx, sizeof(idx), "%d/5", (int)s.page);
  tft.setTextSize(1);
  tft.setTextColor(GRAY);
  tft.setCursor(220, 4);
  tft.print(idx);
}

static void drawSettingsValue(const Snapshot &s) {
  const char *title;
  char val[24];
  settingText(s, &title, val, sizeof(val));

  tft.fillRect(0, 78, 240, 44, ST77XX_BLACK);
  drawCentered(val, 86, 4, ST77XX_YELLOW);
}

static void drawPortalPage() {
  tft.fillScreen(ST77XX_BLACK);
  drawCentered("SETUP WIFI", 24, 3, ST77XX_CYAN);
  drawCentered("Hubungkan HP ke:", 92, 2, ST77XX_WHITE);
  drawCentered("Auramist-Setup", 114, 2, ST77XX_YELLOW);
  drawCentered("Buka 192.168.4.1", 148, 2, ST77XX_GREEN);
  drawCentered("Tahan MODE 3 dtk untuk batal", 192, 1, GRAY);
  drawCentered("Portal tertutup otomatis 3 menit", 208, 1, GRAY);
}

static void drawWifiPage(const Snapshot &s) {
  tft.fillScreen(ST77XX_BLACK);

  tft.setTextSize(2);
  tft.setTextColor(ST77XX_CYAN);
  tft.setCursor(6, 2);
  tft.print("WIFI");

  tft.drawFastHLine(0, 28, 240, DKGRAY);

  tft.setTextSize(1);
  tft.setTextColor(GRAY);
  tft.setCursor(6, 44);
  tft.print("Nama WiFi:");

  tft.setTextSize(2);
  tft.setTextColor(ST77XX_WHITE);
  tft.setCursor(6, 60);
  tft.printf("%.18s", s.activeSsid[0] ? s.activeSsid : "-");

  tft.setTextSize(1);
  tft.setTextColor(GRAY);
  tft.setCursor(6, 110);
  tft.print("Status:");

  tft.setTextSize(2);
  tft.setTextColor(s.wifiState == NET_CONNECTED ? ST77XX_GREEN : GRAY);
  tft.setCursor(6, 126);
  tft.print(s.wifiState == NET_CONNECTED ? "Terhubung" : "Tidak terhubung");

  tft.setTextSize(1);
  tft.setTextColor(DKGRAY);
  tft.setCursor(4, 210);
  tft.print("Kelola WiFi via portal (MODE 3 dtk)");
}

static void homeKeys(const Snapshot &s, char keys[6][20]) {
  if (s.sensorOk) {
    snprintf(keys[0], 20, "%.2f C", s.temp);
    snprintf(keys[1], 20, "%.1f %%RH", s.hum);
    snprintf(keys[2], 20, "%.0f hPa", s.pressHpa);
    snprintf(keys[3], 20, "%.0f kOhm", s.gasKohm);
  } else {
    strcpy(keys[0], "--"); strcpy(keys[1], "--");
    strcpy(keys[2], "--"); strcpy(keys[3], "--");
  }
  snprintf(keys[4], 20, "%d|%d|%d",
           s.relayOn ? 1 : 0, s.mode, s.buzzerEn ? 1 : 0);
  snprintf(keys[5], 20, "%d|%d", s.wifiState, s.vocAlarm ? 1 : 0);
}

void taskDisplayUI(void *pvParameters) {
  (void)pvParameters;
  TickType_t lastWake = xTaskGetTickCount();

  bool lastPortal = false;
  int  lastPage = -1;
  char lastKeys[6][20];
  char lastVal[24] = "";
  char lastWifiKey[256] = "";
  memset(lastKeys, 0, sizeof(lastKeys));
  memset(lastVal, 0, sizeof(lastVal));

  for (;;) {
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(TICK_DISPLAY_MS));

    Snapshot s = takeSnapshot();

    if (s.portalActive != lastPortal) {
      lastPortal = s.portalActive;
      if (lastPortal) {
        drawPortalPage();
      } else {
        drawHomeStatic();
        lastPage = -1;
        memset(lastKeys, 0, sizeof(lastKeys));
        lastVal[0] = '\0';
        lastWifiKey[0] = '\0';
      }
    }
    if (s.portalActive) continue;

    if ((int)s.page != lastPage) {
      lastPage = s.page;
      if (s.page == PAGE_HOME) {
        drawHomeStatic();
      } else if (s.page != PAGE_WIFI) {
        drawSettingsPage(s);
      }
      memset(lastKeys, 0, sizeof(lastKeys));
      lastVal[0] = '\0';
      lastWifiKey[0] = '\0';
    }

    if (s.page == PAGE_HOME) {
      char keys[6][20];
      homeKeys(s, keys);

      bool changed = false;
      for (int i = 0; i < 6; i++) {
        if (strcmp(keys[i], lastKeys[i]) != 0) { changed = true; break; }
      }
      if (changed) {
        drawHomeDynamic(s);
        for (int i = 0; i < 6; i++) {
          strncpy(lastKeys[i], keys[i], sizeof(lastKeys[i]) - 1);
          lastKeys[i][sizeof(lastKeys[i]) - 1] = '\0';
        }
      }
    } else if (s.page == PAGE_WIFI) {
      char key[96];
      snprintf(key, sizeof(key), "w%u|a%s",
               (unsigned)s.wifiState, s.activeSsid);
      if (strcmp(key, lastWifiKey) != 0) {
        strncpy(lastWifiKey, key, sizeof(lastWifiKey) - 1);
        lastWifiKey[sizeof(lastWifiKey) - 1] = '\0';
        drawWifiPage(s);
      }
    } else {
      const char *title;
      char val[24];
      settingText(s, &title, val, sizeof(val));
      if (strcmp(val, lastVal) != 0) {
        drawSettingsValue(s);
        strncpy(lastVal, val, sizeof(lastVal) - 1);
        lastVal[sizeof(lastVal) - 1] = '\0';
      }
    }
  }
}
