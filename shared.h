#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>

#include "config.h"

// State global + sinkronisasi antar-task
extern SharedState g_state;
extern SemaphoreHandle_t g_mutex;
extern QueueHandle_t qBuzzer;
extern QueueHandle_t qConfigSync;
extern QueueHandle_t qNetCmd;

// Kredensial WiFi (satu jaringan)
extern String g_savedSsid;
extern String g_savedPass;

void sharedInit();

Snapshot takeSnapshot();
InputView takeInputView();

void setSharedWifiState(uint8_t st);
void setSharedPortal(bool active);
void setSharedRelay(bool on);
void setSharedActiveSsid(const char *ssid);
