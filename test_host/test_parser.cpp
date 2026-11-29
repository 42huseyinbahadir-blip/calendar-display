// Host-side tests for the ICS parser. Build and run with:  make -C test_host
#include <cassert>
#include <cstdio>
#include <sstream>

#include "../src/ics_parser.h"

// Pretend local time is UTC-5 (Toronto in winter)
static long long fakeLocal(int y, int mo, int d, int h, int mi, int s) {
  return utcToEpoch(y, mo, d, h, mi, s) + 5 * 3600;
}

static std::vector<CalEvent> parse(const std::string& ics, long long from, long long to, size_t max = 8) {
  IcsParser p(from, to, max, fakeLocal);
  std::istringstream in(ics);
  std::string line;
  while (std::getline(in, line)) p.feed(line);
  p.finish();
  return p.events();
}

int main() {
  const long long now = utcToEpoch(2026, 12, 1, 14, 0, 0);  // Dec 1, 09:00 Toronto
  const long long week = now + 7 * 86400;

  const std::string ics =
      "BEGIN:VCALENDAR\r\n"
      "BEGIN:VEVENT\r\nDTSTART:20261201T170000Z\r\nSUMMARY:Lab report due\r\nEND:VEVENT\r\n"
      "BEGIN:VEVENT\r\nDTSTART;TZID=America/Toronto:20261202T090000\r\nSUMMARY:Midterm\\, room 101\r\nEND:VEVENT\r\n"
      "BEGIN:VEVENT\r\nDTSTART;VALUE=DATE:20261201\r\nSUMMARY:All day today\r\nEND:VEVENT\r\n"
      "BEGIN:VEVENT\r\nDTSTART:20261120T170000Z\r\nSUMMARY:Already over\r\nEND:VEVENT\r\n"
      "BEGIN:VEVENT\r\nDTSTART:20270115T170000Z\r\nSUMMARY:Too far away\r\nEND:VEVENT\r\n"
      "BEGIN:VEVENT\r\nDTSTART:20261203T170000Z\r\nSUMMARY:A very long title that is\r\n  folded onto two lines\r\nEND:VEVENT\r\n"
      "END:VCALENDAR\r\n";

  auto ev = parse(ics, now, week);
  assert(ev.size() == 4);
  assert(ev[0].title == "All day today" && ev[0].allDay);
  assert(ev[1].title == "Lab report due");
  assert(ev[1].start == utcToEpoch(2026, 12, 1, 17, 0, 0));
  assert(ev[2].title == "Midterm, room 101");
  assert(ev[2].start == utcToEpoch(2026, 12, 2, 14, 0, 0));  // 09:00 local = 14:00 UTC
  assert(ev[3].title == "A very long title that is folded onto two lines");

  // Max events limit keeps the earliest ones
  auto two = parse(ics, now, week, 2);
  assert(two.size() == 2 && two[1].title == "Lab report due");

  assert(daysFromCivil(1970, 1, 1) == 0);
  assert(utcToEpoch(2000, 1, 1, 0, 0, 0) == 946684800LL);

  std::puts("All parser tests passed");
  return 0;
}
