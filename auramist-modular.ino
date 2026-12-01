// =====================================================
//  auramist-modular.ino - AURAMIST versi modular
//  Board: ESP32-C6
//
//  Struktur:
//   config.h        pin, konstanta, tipe data
//   shared.*        state global + mutex/queue
//   settings.*      Preferences (config + WiFi)
//   display_ui.*    LCD ST7789
//   sensor.*        BME680
//   input.*         tombol, menu, relay pulse, buzzer, LED
//   network.*       WiFi STA + captive portal
//   firebase.*      NTP, live/config/history (REST)
// =====================================================

#include "config.h"
#include "shared.h"
#include "settings.h"
#include "display_ui.h"
#include "sensor.h"
#include "input.h"
#include "network.h"

void setup() {
  sharedInit();
  settingsInit();
  inputInit();
  displayInit();
  sensorInit();
  networkInit();

  xTaskCreate(taskInputActuator, "Task_Input_Actuator",   STACK_INPUT,   NULL, PRIO_INPUT,   NULL);
  xTaskCreate(taskSensorControl, "Task_Sensor_Control",   STACK_SENSOR,  NULL, PRIO_SENSOR,  NULL);
  xTaskCreate(taskDisplayUI,     "Task_Display_UI",       STACK_DISPLAY, NULL, PRIO_DISPLAY, NULL);
  xTaskCreate(taskNetwork,       "Task_Network_Firebase", STACK_NETWORK, NULL, PRIO_NETWORK, NULL);
}

void loop() {
  // Seluruh pekerjaan ditangani task FreeRTOS
  delay(1000);
}
