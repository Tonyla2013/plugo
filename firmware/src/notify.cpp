#include "notify.h"

#include <base64.h>

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

// Stav pro každý notify blok (max 8).
struct NotifyMem {
  String id;
  bool prev;
  uint32_t lastSentMs;
  bool everSent;
  int sent;
  volatile int lastCode;
};
static NotifyMem mem[8];
static int memCount = 0;

static NotifyMem *memOf(const String &id) {
  for (int i = 0; i < memCount; i++) if (mem[i].id == id) return &mem[i];
  int slot = -1;
  for (int i = 0; i < memCount && slot < 0; i++) if (!mem[i].id.length()) slot = i;
  if (slot < 0) {
    if (memCount >= 8) return nullptr;
    slot = memCount++;
  }
  NotifyMem &m = mem[slot];
  m.id = id;
  m.prev = false;
  m.lastSentMs = 0;
  m.everSent = false;
  m.sent = 0;
  m.lastCode = 0;
  return &m;
}

// Úloha pro odeslání — HTTPS trvá i sekundu, nesmí brzdit engine.
struct Job {
  String service;
  String target;
  String token;
  String title;
  String text;
  volatile int *code;
};

static String urlEncode(const String &s) {
  String out;
  const char *hex = "0123456789ABCDEF";
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = (uint8_t)s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
    else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

static String jsonEscape(const String &s) {
  String out;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if (c == '\n') out += "\\n";
    else if (c == '\r') out += "\\r";
    else if (c == '\t') out += "\\t";
    else if ((unsigned char)c < 0x20) { char u[7]; snprintf(u, sizeof u, "\\u%04x", (unsigned char)c); out += u; }
    else out += c;
  }
  return out;
}

// Najednou nejvýš 2 odesílání: každé je úloha s 8 kB zásobníkem + TLS (~40 kB) — dřív bez limitu,
// opakované „Zkusit“ nebo víc poplachů naráz shodilo desku na nedostatek paměti.
static volatile int sendRunning = 0;
static portMUX_TYPE sendMux = portMUX_INITIALIZER_UNLOCKED;

static void sendTask(void *arg) {
  Job *job = (Job *)arg;
  int code = -1;
  if (WiFi.status() == WL_CONNECTED) {
    WiFiClientSecure tls;
    tls.setInsecure();  // bez úložiště certifikátů; obsah zpráv není tajný
    WiFiClient plain;
    HTTPClient http;
    http.setTimeout(8000);
    bool ok = false;
    if (job->service == "telegram") {
      String url = "https://api.telegram.org/bot" + job->token + "/sendMessage?chat_id=" + urlEncode(job->target) +
                   "&text=" + urlEncode(job->title + "\n" + job->text);
      ok = http.begin(tls, url);
      if (ok) code = http.GET();
    } else if (job->service == "webhook") {
      String url = job->target;
      ok = url.startsWith("https://") ? http.begin(tls, url) : http.begin(plain, url);
      if (ok) {
        http.addHeader("Content-Type", "application/json");
        code = http.POST("{\"title\":\"" + jsonEscape(job->title) + "\",\"text\":\"" + jsonEscape(job->text) + "\"}");
      }
    } else {
      String server = job->token.length() ? job->token : String("https://ntfy.sh");
      if (server.endsWith("/")) server.remove(server.length() - 1);
      String url = server + "/" + urlEncode(job->target);
      ok = url.startsWith("https://") ? http.begin(tls, url) : http.begin(plain, url);
      if (ok) {
        String title = job->title;  // bez konců řádků (jinak by šlo podstrčit další hlavičku)
        title.replace("\r", " ");
        title.replace("\n", " ");
        bool ascii = true;
        for (size_t i = 0; i < title.length(); i++) if ((uint8_t)title[i] >= 0x80) ascii = false;
        http.addHeader("Title", ascii ? title : "=?UTF-8?B?" + base64::encode(title) + "?=");  // diakritika v hlavičce
        http.addHeader("Tags", "bell");
        code = http.POST(job->text);
      }
    }
    http.end();
  }
  if (job->code) *job->code = code;
  Serial.printf("Zprava (%s): %d\n", job->service.c_str(), code);
  delete job;
  portENTER_CRITICAL(&sendMux);
  sendRunning = sendRunning - 1;
  portEXIT_CRITICAL(&sendMux);
  vTaskDelete(nullptr);
}

void notifyForgetStale() {
  for (int i = 0; i < memCount; i++) {
    if (!mem[i].id.length()) continue;
    bool alive = false;
    for (auto &b : gCfg.blocks) if (b.id == mem[i].id && b.kind == Kind::Notify) alive = true;
    if (!alive) mem[i].id = "";  // místo se znovu použije (běžící odeslání do něj jen zapíše kód)
  }
}

bool notifyBusy() { return sendRunning >= 2; }

bool notifySendNow(const Block &b, const String &text) {
  if (!b.nTarget.length()) return false;
  if (b.source == "telegram" && !b.nToken.length()) return false;
  bool busy = false;
  portENTER_CRITICAL(&sendMux);
  if (busy || sendRunning >= 2) busy = true;
  else sendRunning = sendRunning + 1;
  portEXIT_CRITICAL(&sendMux);
  if (busy) {
    Serial.println("Zprava: odlozeno - uz se odesila nebo malo pameti");
    return false;
  }
  NotifyMem *m = memOf(b.id);
  Job *job = new Job();
  job->service = b.source;
  job->target = b.nTarget;
  job->token = b.nToken;
  job->title = b.name;
  job->text = text;
  job->code = m ? &m->lastCode : nullptr;
  if (m) m->lastCode = 0;
  if (xTaskCreate(sendTask, "notify", 8192, job, 1, nullptr) != pdPASS) {
    delete job;
    portENTER_CRITICAL(&sendMux);
    sendRunning = sendRunning - 1;
    portEXIT_CRITICAL(&sendMux);
    return false;  // nic neodešlo — bez pauzy mezi zprávami, příště se zkusí znovu
  }
  if (m) {
    m->sent++;
    m->lastSentMs = millis();
    m->everSent = true;
  }
  return true;
}

static String fillText(const Block &b, const String &valueText, const String &timeText) {
  String t = b.nText.length() ? b.nText : String("Pozor: {nazev}");
  t.replace("{nazev}", b.name);
  t.replace("{hodnota}", valueText.length() ? valueText : String("?"));
  t.replace("{cas}", timeText);
  return t;
}

void notifyEdge(const Block &b, bool on, const String &valueText, const String &timeText) {
  NotifyMem *m = memOf(b.id);
  if (!m) return;
  bool rising = on && !m->prev;
  m->prev = on;
  if (!rising) return;
  uint32_t cooldownMs = (uint32_t)b.nCooldown * 60000UL;
  if (m->everSent && millis() - m->lastSentMs < cooldownMs) return;  // ochrana proti zahlcení
  if (!notifySendNow(b, fillText(b, valueText, timeText)) && notifyBusy()) m->prev = false;  // zkusit v dalším kroku, nezahodit
}

int notifySentCount(const String &id) {
  for (int i = 0; i < memCount; i++) if (mem[i].id == id) return mem[i].sent;
  return 0;
}

int notifyLastCode(const String &id) {
  for (int i = 0; i < memCount; i++) if (mem[i].id == id) return mem[i].lastCode;
  return 0;
}
