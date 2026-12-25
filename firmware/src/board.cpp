#include "board.h"

#include <ArduinoJson.h>
#include <LittleFS.h>
#include <esp_ota_ops.h>

#include "ble_sensors.h"

/* Piny podle čipu. Vynechané: flash/PSRAM, USB, UART0 (konzole), tlačítko BOOT.
 * Shodné s BOARDS v shared/logic.mjs. */

#if defined(CONFIG_IDF_TARGET_ESP32S3)
static const char *kId = "esp32s3", *kName = "ESP32-S3";
static const int8_t kPins[] = {1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 21, 38, 39, 40, 41, 42, 47};
static const int8_t kInputOnly[] = {-1};
static const int8_t kAnalog[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
static const int8_t kRgb[] = {48, 38};
#elif defined(CONFIG_IDF_TARGET_ESP32S2)
static const char *kId = "esp32s2", *kName = "ESP32-S2";
static const int8_t kPins[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 21, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42};
static const int8_t kInputOnly[] = {-1};
static const int8_t kAnalog[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
static const int8_t kRgb[] = {18};
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
static const char *kId = "esp32c3", *kName = "ESP32-C3";
static const int8_t kPins[] = {0, 1, 2, 3, 4, 5, 6, 7, 10, 20, 21};
static const int8_t kInputOnly[] = {-1};
static const int8_t kAnalog[] = {0, 1, 2, 3, 4};
static const int8_t kRgb[] = {8};
#elif defined(CONFIG_IDF_TARGET_ESP32)
static const char *kId = "esp32", *kName = "ESP32";
static const int8_t kPins[] = {2, 4, 5, 12, 13, 14, 15, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33, 34, 35, 36, 39};
static const int8_t kInputOnly[] = {34, 35, 36, 39};
static const int8_t kAnalog[] = {32, 33, 34, 35, 36, 39};
static const int8_t kRgb[] = {-1};
#else
#error ESP OS: neznamy cip (podporovane ESP32, ESP32-S2, ESP32-S3, ESP32-C3)
#endif

template <size_t N>
static bool inList(const int8_t (&list)[N], int pin) {
  if (pin < 0) return false;
  for (int8_t p : list) if (p == pin) return true;
  return false;
}

const char *boardId() { return kId; }
const char *boardChipName() { return kName; }
bool boardPinOk(int pin) { return inList(kPins, pin); }
bool boardPinInputOnly(int pin) { return inList(kInputOnly, pin); }
bool boardPinAnalog(int pin) { return inList(kAnalog, pin); }
bool boardRgbPinOk(int pin) { return inList(kRgb, pin); }
int boardRgbDefault() { return kRgb[0]; }
int boardLedcChannels() {
#ifdef SOC_LEDC_SUPPORT_HS_MODE
  return SOC_LEDC_CHANNEL_NUM * 2;  // ESP32: vysokorychlostní + pomalá skupina
#else
  return SOC_LEDC_CHANNEL_NUM;
#endif
}

String boardPinsText() {
  String s;
  int n = sizeof(kPins) / sizeof(kPins[0]);
  for (int i = 0; i < n;) {
    int j = i;
    while (j + 1 < n && kPins[j + 1] == kPins[j] + 1) j++;
    if (s.length()) s += ", ";
    s += String(kPins[i]);
    if (j > i) s += (j == i + 1 ? ", " : "–") + String(kPins[j]);
    i = j + 1;
  }
  return s;
}

// Spočítá místa na program (oddíly app). esp_ota_get_next_update_partition() při jediném
// oddílu vrací ten běžící, takže se na ni spolehnout nedá.
bool boardHasOtaSlot() {
  static int apps = -1;
  if (apps < 0) {
    apps = 0;
    esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, nullptr);
    for (; it; it = esp_partition_next(it)) apps++;
  }
  return apps >= 2;
}

void boardCapacity(JsonObject out) {
  out["heap"] = ESP.getFreeHeap();
  out["heapMin"] = ESP.getMinFreeHeap();      // nejméně od zapnutí — ukáže, jak blízko to bylo
  out["heapMaxBlock"] = ESP.getMaxAllocHeap();
  out["heapTotal"] = ESP.getHeapSize();
  out["fsTotal"] = LittleFS.totalBytes();
  out["fsUsed"] = LittleFS.usedBytes();
  out["app"] = ESP.getSketchSize();
  const esp_partition_t *run = esp_ota_get_running_partition();
  out["appMax"] = run ? run->size : 0;
  out["ota"] = boardHasOtaSlot();
  out["ble"] = bleSensorsAvailable();  // firmware umí Bluetooth (na 4 MB deskách jen varianta „s Bluetooth“)
}
