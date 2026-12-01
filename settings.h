#pragma once

#include <Arduino.h>

void settingsInit();
void loadSettings();
void saveSettings();
void saveWifiCredentials(const String &ssid, const String &pass);
void notifyConfigChanged();
