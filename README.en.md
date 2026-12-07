**English** · [简体中文](README.md)

# Feeding Assistant

An offline feeding log and reminder for FoloToy AI Passport. Home shows today's
feed count, the next reminder countdown, the last feed, and the battery level.
One press saves a feed, and its type and amount can be filled in later.

![Home screens for a countdown, an active reminder, and a next-day reminder in dark mode](docs/assets/feeding-assistant/home-screens.png)

## Quick start

1. At boot, join the `Passport-WN-…` hotspot shown on the display to sync the clock.
   When Home prompts for clock confirmation, Center opens manual setup.
2. Press Center on the lit home screen to save a feeding time. Press Down while
   the bottom-right shortcut shows Edit to open that entry. Duplicate protection
   starts enabled and shows when another feed can be logged.
3. Use Up for the seven-day trend and hourly charts. Hold Center for reminders,
   feeding references, and record export.

[Illustrated user guide](docs/assets/feeding-assistant-guide.md) · [Development prompt](docs/assets/feeding-assistant-prompt.md)

## Firmware

Run `./tools/validate.sh` with ESP-IDF 5.5.3. The verified merged firmware is
`build/FoloToy-AI-Passport-full.bin` at `0x0`. To upgrade an existing device,
verify its partition layout and follow the guide for updating only the application.
[Build, flash, and device acceptance](docs/assets/feeding-assistant-guide.md#build-and-flash)
