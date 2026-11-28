#include "ws.h"

#include <WebSocketsServer.h>

#include "journal.h"

static WebSocketsServer *ws = nullptr;
static String lastState;
static uint32_t lastPush = 0;

void wsBegin() {
  if (ws) return;
  ws = new WebSocketsServer(81);
  ws->begin();
  ws->onEvent([](uint8_t num, WStype_t type, uint8_t *payload, size_t length) {
    if (type == WStype_CONNECTED) {
      if (lastState.length()) ws->sendTXT(num, lastState);
    }
    (void)payload;
    (void)length;
  });
}

void wsLoop() {
  if (!ws) return;
  ws->loop();
}

void wsBroadcastState(const String &json) {
  if (!ws) return;
  if (json == lastState) return;
  lastState = json;
  String payload = lastState;
  ws->broadcastTXT(payload);
  lastPush = millis();
}

void wsBroadcastJournal() {
  if (!ws) return;
  JsonDocument doc;
  doc["kind"] = "journal";
  journalWriteJson(doc["items"].to<JsonArray>(), 20);
  String out;
  serializeJson(doc, out);
  ws->broadcastTXT(out);
}