**English** · [简体中文](README.md)

# Feeding Assistant

An offline feeding log and reminder for FoloToy AI Passport. One press saves
an entry with the usual feeding type and volume. Open its details to confirm or
correct the actual amount. Home emphasizes either the countdown or the last
feed. Saving the birth time updates the baby's age and feeding references.

![Home screens for a countdown, reminders off, and a next-day reminder in dark mode](docs/assets/feeding-assistant/home-screens.png)

## Quick start

1. At boot, join the `Passport-WN-…` hotspot shown on the display to sync the clock.
   Center opens manual setup. After the first clock setup, enter the baby's birth
   time for age and feeding references, or choose to fill it in later.
2. A new device starts with powdered formula and reminders enabled. Press Center
   on the lit home screen to log a feed and start the next countdown. Press Down
   while the shortcut shows Details to open that entry. Duplicate protection
   starts enabled.
3. At the deadline, a four-note chime repeats. Press Center once to stop it,
   release the button, and press again to log a feed. [See the reminder screens](docs/assets/feeding-assistant-guide.md#reminders)
4. Press Down to view records and hold Up or Down to change the date. Press Up
   from Home for trends and hourly charts. Hold Center to open the menu, then
   choose Settings for Baby and Records, Reminders, or Device and Data.

[Illustrated user guide](docs/assets/feeding-assistant-guide.md) · [Development prompt](docs/assets/feeding-assistant-prompt.md)

## Firmware

Run `./tools/validate.sh` with ESP-IDF 5.5.3. The verified merged firmware is
`build/FoloToy-AI-Passport-full.bin` at `0x0`. To update from v0.2.0 or v0.3.0,
an application-only write on the same partition layout preserves records.
Upgrading from older snapshot formats, such as v0.1.0, resets feeding records
and settings on the first boot.
[Build, flash, and device acceptance](docs/assets/feeding-assistant-guide.md#build-and-flash)
