# calendar-display

Small WiFi screen for my desk that shows my Google Calendar for the next 7 days. It refreshes by itself every 5 minutes. Events less than 24 hours away turn orange, less than an hour turns red, and the next event has a countdown.

## Hardware

I'm using the ESP32-2432S028R (people call it the "Cheap Yellow Display"). It's an ESP32 with a 2.8" 320x240 screen already attached and it's about the size of a credit card. They're around $15 to $25 online. You just need a USB cable, there's no soldering.

## How it works

The board connects to WiFi, gets the time over NTP and downloads the calendar's private `.ics` link. Google calendars can be bigger than the ESP32's RAM, so the file gets parsed line by line and only the next few events are kept. The screen redraws every minute.

The parser is in `src/ics_parser.h`. It doesn't use any Arduino stuff so I could test it on my laptop.

## Setup

1. Install VS Code and the PlatformIO extension
2. Copy `include/secrets.example.h` to `include/secrets.h` and put in your WiFi name, password and calendar link (Google Calendar > Settings > your calendar > Integrate calendar > "Secret address in iCal format")
3. Plug in the board and hit Upload in PlatformIO, or run `pio run -t upload`

`secrets.h` is in `.gitignore` so it won't get committed.

## Tests

```bash
make -C test_host
```

## Known issues

- Repeating events (like weekly classes) only show up if the first one is within the next 7 days. Still need to handle RRULE properly.
- ESP32 only does 2.4 GHz WiFi.
- HTTPS certificate checking is turned off for now.

## TODO

- tap an event to see details
- dim the screen at night
