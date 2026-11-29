// Google Calendar on an ESP32-2432S028R ("Cheap Yellow Display")
// WiFi + calendar link go in include/secrets.h (see secrets.example.h)

#include <Arduino.h>
#include <HTTPClient.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <time.h>

#include "ics_parser.h"
#include "secrets.h"

static const char* TZ_INFO = "EST5EDT,M3.2.0,M11.1.0";  // Toronto
static const uint32_t REFRESH_MS = 5UL * 60UL * 1000UL;  // 5 min
static const int DAYS_AHEAD = 7;
static const size_t MAX_EVENTS = 6;

#define C_BG      0x0861  // near black
#define C_PANEL   0x18E3
#define C_TEXT    TFT_WHITE
#define C_MUTED   0x9CF3
#define C_ACCENT  0x4F35  // mint green
#define C_SOON    0xFD20  // orange: within 24 h
#define C_NOW     0xF8A6  // red: within 1 h

TFT_eSPI tft;
std::vector<CalEvent> events;
String status = "";
uint32_t lastFetch = 0;
int lastMinuteDrawn = -1;

long long localToEpoch(int y, int mo, int d, int h, int mi, int s) {
  struct tm t = {};
  t.tm_year = y - 1900;
  t.tm_mon = mo - 1;
  t.tm_mday = d;
  t.tm_hour = h;
  t.tm_min = mi;
  t.tm_sec = s;
  t.tm_isdst = -1;  // figure out DST
  return static_cast<long long>(mktime(&t));
}

bool timeIsSet() { return time(nullptr) > 1700000000; }

String dayLabel(time_t when, time_t now) {
  struct tm a, b;
  localtime_r(&when, &a);
  localtime_r(&now, &b);
  long dayA = daysFromCivil(a.tm_year + 1900, a.tm_mon + 1, a.tm_mday);
  long dayB = daysFromCivil(b.tm_year + 1900, b.tm_mon + 1, b.tm_mday);
  if (dayA == dayB) return "Today";
  if (dayA == dayB + 1) return "Tmrw";
  char buf[12];
  strftime(buf, sizeof(buf), "%a %d", &a);
  return String(buf);
}

String countdown(long long seconds) {
  if (seconds <= 0) return "now";
  long mins = seconds / 60;
  if (mins < 60) return "in " + String(mins) + "m";
  long hrs = mins / 60;
  if (hrs < 24) return "in " + String(hrs) + "h " + String(mins % 60) + "m";
  return "in " + String(hrs / 24) + "d";
}

String fit(String text, int maxWidth) {
  if (tft.textWidth(text) <= maxWidth) return text;
  while (text.length() > 1 && tft.textWidth(text + "...") > maxWidth) text.remove(text.length() - 1);
  return text + "...";
}

void drawHeader() {
  time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  char date[24], clock[8];
  strftime(date, sizeof(date), "%A, %b %d", &t);
  strftime(clock, sizeof(clock), "%H:%M", &t);

  tft.fillRect(0, 0, tft.width(), 40, C_PANEL);
  tft.setTextColor(C_TEXT, C_PANEL);
  tft.setTextDatum(ML_DATUM);
  tft.drawString(date, 10, 20, 2);
  tft.setTextDatum(MR_DATUM);
  tft.setTextColor(C_ACCENT, C_PANEL);
  tft.drawString(clock, tft.width() - 10, 21, 4);
}

void drawEvents() {
  const int top = 44, rowH = 32;
  tft.fillRect(0, top, tft.width(), tft.height() - top, C_BG);
  time_t now = time(nullptr);

  if (events.empty()) {
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(C_MUTED, C_BG);
    tft.drawString(status.length() ? status : "Nothing in the next 7 days", tft.width() / 2, 140, 2);
    return;
  }

  for (size_t i = 0; i < events.size() && i < MAX_EVENTS; ++i) {
    const CalEvent& e = events[i];
    int y = top + i * rowH;
    long long left = e.start - now;
    uint16_t bar = C_ACCENT;
    if (!e.allDay && left < 3600) bar = C_NOW;
    else if (!e.allDay && left < 86400) bar = C_SOON;

    tft.fillRoundRect(6, y + 4, 5, rowH - 8, 2, bar);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(C_MUTED, C_BG);
    tft.drawString(dayLabel((time_t)e.start, now), 18, y + 3, 2);
    String when = "All day";
    if (!e.allDay) {
      char hm[6];
      time_t s = (time_t)e.start;
      struct tm st;
      localtime_r(&s, &st);
      strftime(hm, sizeof(hm), "%H:%M", &st);
      when = hm;
    }
    tft.drawString(when, 18, y + 17, 1);

    String cd = (i == 0 && !e.allDay) ? countdown(left) : "";
    int cdWidth = cd.length() ? tft.textWidth(cd, 2) + 10 : 0;
    tft.setTextColor(C_TEXT, C_BG);
    tft.setTextFont(2);
    tft.drawString(fit(String(e.title.c_str()), tft.width() - 78 - cdWidth - 8), 78, y + 8, 2);
    if (cdWidth) {
      tft.setTextDatum(TR_DATUM);
      tft.setTextColor(bar, C_BG);
      tft.drawString(cd, tft.width() - 8, y + 8, 2);
    }

    tft.drawFastHLine(18, y + rowH - 1, tft.width() - 26, C_PANEL);
  }
}

void showMessage(const String& msg) {
  tft.fillScreen(C_BG);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(C_TEXT, C_BG);
  tft.drawString(msg, tft.width() / 2, tft.height() / 2, 2);
}

void connectWifi() {
  if (WiFi.status() == WL_CONNECTED) return;
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) delay(250);
}

bool fetchCalendar() {
  connectWifi();
  if (WiFi.status() != WL_CONNECTED) {
    status = "WiFi not connected";
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();  // TODO: add root cert
  HTTPClient http;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(15000);
  if (!http.begin(client, CALENDAR_ICS_URL)) {
    status = "Bad calendar URL";
    return false;
  }

  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    status = "Calendar error " + String(code);
    http.end();
    return false;
  }

  time_t now = time(nullptr);
  IcsParser parser(now, now + DAYS_AHEAD * 86400LL, MAX_EVENTS, localToEpoch);
  WiFiClient* stream = http.getStreamPtr();
  int remaining = http.getSize();  // -1 if unknown
  std::string line;
  line.reserve(256);
  uint32_t lastData = millis();

  while (http.connected() && (remaining > 0 || remaining == -1) && millis() - lastData < 10000) {
    while (stream->available()) {
      char c = stream->read();
      lastData = millis();
      if (remaining > 0) remaining--;
      if (c == '\n') {
        parser.feed(line);
        line.clear();
      } else if (line.size() < 512) {
        line += c;
      }
    }
    delay(1);
  }
  if (!line.empty()) parser.feed(line);
  parser.finish();
  http.end();

  events = parser.events();
  status = "";
  return true;
}

void setup() {
  Serial.begin(115200);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
  tft.init();
  tft.setRotation(1);
  showMessage("Connecting to WiFi...");

  connectWifi();
  configTzTime(TZ_INFO, "pool.ntp.org", "time.nist.gov");
  showMessage("Getting the time...");
  uint32_t start = millis();
  while (!timeIsSet() && millis() - start < 15000) delay(200);

  tft.fillScreen(C_BG);
  drawHeader();
  showMessage("Loading calendar...");
  fetchCalendar();
  lastFetch = millis();
  tft.fillScreen(C_BG);
  drawHeader();
  drawEvents();
}

void loop() {
  if (millis() - lastFetch > REFRESH_MS) {
    fetchCalendar();
    lastFetch = millis();
    drawEvents();
  }

  time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  if (t.tm_min != lastMinuteDrawn) {
    lastMinuteDrawn = t.tm_min;
    // remove past events (all-day ones stay until midnight)
    events.erase(std::remove_if(events.begin(), events.end(),
                                [now](const CalEvent& e) {
                                  return e.allDay ? e.start + 86400 <= now : e.start + 600 < now;
                                }),
                 events.end());
    drawHeader();
    drawEvents();
  }
  delay(200);
}
