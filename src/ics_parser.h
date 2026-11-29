// Streaming .ics parser. No Arduino deps so it builds on a PC for tests.
// Feed it one line at a time, it only keeps events inside the window.
#pragma once

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

struct CalEvent {
  std::string title;
  long long start = 0;  // Unix time (seconds)
  bool allDay = false;
};

// local time -> unix time (mktime on the ESP32, fake offset in tests)
typedef long long (*LocalToEpochFn)(int y, int mo, int d, int h, int mi, int s);

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm).
inline long long daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return static_cast<long long>(era) * 146097 + static_cast<long long>(doe) - 719468;
}

inline long long utcToEpoch(int y, int mo, int d, int h, int mi, int s) {
  return daysFromCivil(y, mo, d) * 86400LL + h * 3600LL + mi * 60LL + s;
}

class IcsParser {
 public:
  IcsParser(long long windowStart, long long windowEnd, size_t maxEvents, LocalToEpochFn localToEpoch)
      : from_(windowStart), to_(windowEnd), max_(maxEvents), local_(localToEpoch) {}

  // lines starting with a space/tab continue the previous one (RFC 5545 folding)
  void feed(std::string line) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!line.empty() && (line[0] == ' ' || line[0] == '\t')) {
      pending_ += line.substr(1);
      return;
    }
    if (!pending_.empty()) process(pending_);
    pending_ = line;
  }

  void finish() {
    if (!pending_.empty()) process(pending_);
    pending_.clear();
    sortAndTrim();
  }

  const std::vector<CalEvent>& events() const { return events_; }

 private:
  long long from_, to_;
  size_t max_;
  LocalToEpochFn local_;
  std::string pending_;
  std::vector<CalEvent> events_;

  bool inEvent_ = false;
  bool hasStart_ = false;
  bool recurring_ = false;
  CalEvent cur_;

  static int num(const std::string& s, size_t pos, size_t len) {
    if (pos + len > s.size()) return 0;
    return std::atoi(s.substr(pos, len).c_str());
  }

  static std::string unescape(const std::string& v) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
      if (v[i] == '\\' && i + 1 < v.size()) {
        char n = v[++i];
        out += (n == 'n' || n == 'N') ? ' ' : n;
      } else {
        out += v[i];
      }
    }
    return out;
  }

  void parseStart(const std::string& params, const std::string& value) {
    if (value.size() < 8) return;
    int y = num(value, 0, 4), mo = num(value, 4, 2), d = num(value, 6, 2);
    bool dateOnly = params.find("VALUE=DATE") != std::string::npos && params.find("VALUE=DATE-TIME") == std::string::npos;
    if (dateOnly || value.size() < 15) {
      cur_.allDay = true;
      cur_.start = local_(y, mo, d, 0, 0, 0);
    } else {
      int h = num(value, 9, 2), mi = num(value, 11, 2), s = num(value, 13, 2);
      bool utc = value.back() == 'Z';
      cur_.start = utc ? utcToEpoch(y, mo, d, h, mi, s) : local_(y, mo, d, h, mi, s);
    }
    hasStart_ = true;
  }

  void process(const std::string& line) {
    if (line == "BEGIN:VEVENT") {
      inEvent_ = true;
      hasStart_ = recurring_ = false;
      cur_ = CalEvent();
      return;
    }
    if (!inEvent_) return;
    if (line == "END:VEVENT") {
      inEvent_ = false;
      if (hasStart_) keep();
      return;
    }
    size_t colon = line.find(':');
    if (colon == std::string::npos) return;
    std::string key = line.substr(0, colon);
    std::string value = line.substr(colon + 1);
    size_t semi = key.find(';');
    std::string name = key.substr(0, semi);
    std::string params = semi == std::string::npos ? "" : key.substr(semi + 1);

    if (name == "SUMMARY") cur_.title = unescape(value);
    else if (name == "DTSTART") parseStart(params, value);
    else if (name == "RRULE") recurring_ = true;
  }

  void keep() {
    long long end = cur_.allDay ? cur_.start + 86400 : cur_.start;
    if (end <= from_ || cur_.start > to_) return;  // RRULE not expanded yet
    if (cur_.title.empty()) cur_.title = "(no title)";
    events_.push_back(cur_);
    if (events_.size() > max_ * 2) sortAndTrim();  // save RAM
  }

  void sortAndTrim() {
    std::sort(events_.begin(), events_.end(),
              [](const CalEvent& a, const CalEvent& b) { return a.start < b.start; });
    if (events_.size() > max_) events_.resize(max_);
  }
};
