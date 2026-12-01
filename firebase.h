#pragma once

#include <Arduino.h>

// Dipanggil saat WiFi STA berhasil terhubung
void firebaseOnConnected();

// Dipanggil tiap tick task network:
// - drain perubahan config lokal
// - sinkron live/config/history jika WiFi + NTP siap
void firebaseTick(uint32_t now);
