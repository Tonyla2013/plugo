#include "ws.h"

#include <WebSocketsServer.h>

#include "journal.h"
#include "web.h"

static WebSocketsServer *ws = nullptr;
static String lastState;
static uint32_t lastPush = 0;

void wsBegin() {
  if (ws) return;
  ws = new WebSocketsServer(81);
  // Prohlížeč u WebSocketu nehlídá „stejný původ“ — cizí web by jinak četl stav desky.
  // Povolený původ: stránka z desky (IP, plugo.local…) nebo bez Origin (nástroje).
  static const char *need[] = {"Origin"};
  (void)need;
  ws->onValidateHttpHeader([](String name, String value) {
    if (!name.equalsIgnoreCase("Origin")) return true;
    int s = value.indexOf("://");
    String h = s >= 0 ? value.substring(s + 3) : value;
    int slash = h.indexOf('/');
    if (slash >= 0) h = h.substring(0, slash);
    return value != "null" && webOriginAllowed(h);
  }, nullptr, 0);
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