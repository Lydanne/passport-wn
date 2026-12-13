**English** · [简体中文](README.md)

# Feeding Assistant

An offline feeding log and reminder for FoloToy AI Passport. Each Home button can log a specific feeding type or follow your default entry type. Home emphasizes the countdown when reminders are
on and the time since the last feed when they are off. Both layouts show the last feeding method and today’s count. Prefilled volumes are marked for confirmation. Saving the birth time
updates the baby's age and feeding references. Under Settings → Baby and Records → Age Reference, compare [recent habits with age ranges](docs/assets/feeding-assistant-guide.md#age-reference-and-recent-habits).

![Home screens for a countdown, reminders off, and a feed across midnight in dark mode](docs/assets/feeding-assistant/home-screens.png)

## Quick start

1. At boot, join the `Passport-WN-…` hotspot shown on the display to sync the clock.
   OK opens Clock Setup. After the first clock setup, enter the baby's birth
   time for age and feeding references, or choose to fill it in later.
2. Reminders and duplicate protection start enabled. On the lit home screen,
   Up logs nursing, OK follows the default entry type (initially powdered formula), and Down logs powdered formula.
   Under Settings → Baby and Records, customize [feeding mode, Home buttons and volume prefills](docs/assets/feeding-assistant-guide.md#saving-settings). Within a minute of saving, tap the same button on Home to review the entry, adjust the volume and press OK to confirm. You can also open the log from Today's Trend.
3. At the deadline, a four-note chime repeats. Press OK once to stop it,
   release the button, and press again to log a feed. [See the reminder screens](docs/assets/feeding-assistant-guide.md#reminders)
4. On Home, hold Up for Seven Days. Press Up or Down to choose a day, or hold
   either to switch weeks. Press OK for the selected day's hourly chart,
   then press OK again for its records, six per page. Hold Down on Home to
   go directly to Today's Trend. On a daily chart, tap Up or Down to cycle
   through feeding types, or hold to change dates. Gold steps show cumulative
   totals and dashes show estimates. Without confirmed volumes, feeds still
   count. Each hour uses one bar. Gold shows the selected day's count
   and a short gray line marks the previous day's count. Today compares
   through the current time. The filter carries through to the log. Hold OK on Home to open the menu. Under
   Settings → Device and Data → Clock Setup, Auto Sync saves the phone's local time without confirmation.
   A yellow dot beside the title marks unsaved settings. Hold OK to save or discard changes.
5. Choose Data Management from the main menu. Join the open hotspot shown on
   the device and use the sign-in page or the [device page](http://192.168.4.1)
   to add, filter, edit or delete entries, or transfer `.wnbak` backups. The Data
   API tab opens the records as JSON and shows request examples. Hold OK
   to turn off the hotspot when done.
6. Hold OK on Home and choose White Noise. Select Volume or Timer, press OK to edit, adjust with Up or Down and press OK to finish. Adjusting volume during playback keeps the countdown running. Select Stop and press OK to stop.

Under Settings → Device and Data, adjust brightness and screen timeout or enable [Power Saving](docs/assets/feeding-assistant-guide.md#display-and-power-saving) to adjust both automatically. After one minute with the screen off, the device returns Home without lighting the screen. If there are unsaved changes, the device asks about them when you wake it.

[Illustrated user guide](docs/assets/feeding-assistant-guide.md) · [Development prompt](docs/assets/feeding-assistant-prompt.md)

## Firmware

Run `./tools/validate.sh` with ESP-IDF 5.5.3. The verified merged firmware is
`build/FoloToy-AI-Passport-full.bin` at `0x0`. An application-only update on the
same partition layout preserves records from v0.1.0 through v0.4.0. The current
version also imports `.wnbak` files exported by v0.1.0.
[Build, flash, and device acceptance](docs/assets/feeding-assistant-guide.md#build-and-flash)
