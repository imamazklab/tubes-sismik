#include "sensor.h"

#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME680.h>

#include "config.h"
#include "shared.h"

static Adafruit_BME680 bme(&Wire);
static bool bmeReady = false;

void sensorInit() {
  Wire.begin(SDA_PIN, SCL_PIN);
  if (bme.begin(BME680_ADDR)) {
    bmeReady = true;
    bme.setTemperatureOversampling(BME680_OS_8X);
    bme.setHumidityOversampling(BME680_OS_2X);
    bme.setPressureOversampling(BME680_OS_4X);
    bme.setIIRFilterSize(BME680_FILTER_SIZE_3);
    bme.setGasHeater(320, 150);
  }
}

void taskSensorControl(void *pvParameters) {
  (void)pvParameters;
  TickType_t lastWake = xTaskGetTickCount();

  for (;;) {
    uint32_t now = millis();

    if (bmeReady && bme.performReading()) {
      float t = bme.temperature;
      float h = bme.humidity;
      float p = bme.pressure / 100.0f;
      float g = bme.gas_resistance / 1000.0f;

      xSemaphoreTake(g_mutex, portMAX_DELAY);
      g_state.temp     = t;
      g_state.hum      = h;
      g_state.pressHpa = p;
      g_state.gasKohm  = g;
      g_state.sensorOk = true;

      float limit = (float)g_state.vocLimit;
      if (!g_state.vocAlarm) {
        if (g < limit) {
          g_state.vocAlarm = true;
          g_state.alarmCycleStart = now;
        }
      } else if (g >= limit + ALARM_CLEAR_MARGIN) {
        g_state.vocAlarm = false;
      }
      xSemaphoreGive(g_mutex);
    }

    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(TICK_SENSOR_MS));
  }
}
