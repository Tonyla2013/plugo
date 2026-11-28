#include <Arduino.h>
#include <sdkconfig.h>

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error ESP OS se preklada jen pro ESP32-S3
#endif

#include "app.h"
#include "config.h"
#include "engine.h"
#include "mqtt.h"
#include "net.h"
#include "web.h"

void setup() {
  Serial.begin(115200);
  delay(400);
  Serial.println();
  Serial.println("ESP OS " ESP_OS_VERSION);
  bootConfig();
  engineBegin();
  netBegin();
  mqttBegin();
  webBegin();
  Serial.print("Wi-Fi ");
  Serial.println(netApName());
  Serial.println("http://192.168.4.1");
}

void loop() {
  webLoop();
  netLoop();
  mqttLoop();
  engineTick();
  storeLoop();
}
