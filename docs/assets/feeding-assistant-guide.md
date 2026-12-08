**English** · [简体中文](feeding-assistant-guide.zh_CN.md)

# Feeding Assistant User Guide

Feeding Assistant runs on the ESP32-C3 FoloToy AI Passport. Records, reminders,
statistics, and feeding references stay on the device. The phone connects to
the device hotspot for clock sync or file transfer.

## First use

1. At boot, open Wi-Fi settings on the phone and join the on-screen
   `Passport-WN-…` hotspot. It is available for about 60 seconds. The sign-in
   page sends the phone's local time. Open `http://192.168.4.1` if it does not appear automatically.
2. The hotspot closes after sync. After the first clock setup, enter the birth
   time, check the date including the year and time, and choose Confirm Save.
   This sets the age, feeding references, and default volume. You can fill it
   in later under Settings → Baby and Records. Hold Up on Home to reopen the
   hotspot, or use Center to confirm the clock manually.
3. New devices start with formula feeding, powdered formula, and reminders
   enabled. Press Center on Home to log a feed and start the next countdown.
   Hold Center to open the menu and press Up from the first item to reach Settings.

## Screen legend

![Home during a countdown, with reminders off, and a reminder due the next day in dark mode](feeding-assistant/home-screens.png)

From left to right, the screens show a countdown, reminders off, and a
reminder due the next day in dark mode. The app's LVGL
interface rendered these examples with sample records.

| Screen area | How to read it |
| --- | --- |
| Status line | Today's saved feed count, the baby's age, the date, and the battery level. After you save the birth time and set the clock, Home shows minutes in the first hour, hours until 24 hours have passed, then completed days and eventually completed months. |
| Reminder card | The upper-right corner gives the scheduled time, including the date when needed. The countdown emphasizes hours and minutes, with smaller seconds. When a reminder is based on the last feed, the bar fills as the interval elapses. |
| Last feed | The last feeding time, elapsed time, and recorded volume. These move into the main card when reminders are off. |
| Center action and shortcuts | Press Center to log a feed or acknowledge an active reminder. During duplicate protection, this area shows how many seconds until another feed can be logged. Press Down while the bottom-right shortcut shows Details to open the just-saved entry. |

![Settings groups, Baby and Records, age-based reminders, and the fallback interval](feeding-assistant/feeding-settings.png)

These screens are rendered from the app with an example birth time.

## Buttons, records, and statistics

| Button on Home | Action |
| --- | --- |
| Press Center | Save the current feeding time and available defaults for type and volume. During an alert, press once to stop the sound. Release and press again to log. |
| Press Up | Open the seven-day trend. Use Up or Down to choose a date, hold either to jump seven days, and press Center for its hourly distribution. |
| Press Down | Open the just-saved entry while the details prompt is visible. Otherwise open today's log. |
| Hold Up | Open the temporary phone clock hotspot. |
| Hold Center | Open the menu. Undo Latest Feed is first. Press Up to jump to Settings at the end. |

On subpages, hold Center for about half a second and release to go back. Hold
it for 1.5 seconds to go home. If Settings has unsaved changes, the device asks
whether to save, continue editing, or discard them first.

```mermaid
flowchart TD
    H["Home"] -->|"Press Center"| R["Save feed"]
    R -->|"Press Down while the prompt is visible"| E["Edit the just-saved record"]
    H -->|"Press Down otherwise"| T["Today's log"]
    T -->|"Select a row and press Center"| E
    H -->|"Press Up"| W["Seven-day trend"]
    W -->|"Select a date and press Center"| D["Hourly distribution"]
    T -->|"Hold Up or Down to change date"| L
    D -->|"Press Center"| L["Entries for the selected date"]
    L -->|"Select a row and press Center"| E
```

![An entry with defaults, separate volume totals, and the record dots in dark mode](feeding-assistant/record-status.png)

- One press saves the usual feeding type and volume. Fields without an applicable
  default stay blank. The log shows the time, type, and known volume on one line,
  with a dot for the entry's status. Press Center to check or adjust the details,
  then choose Confirm and Save to confirm all filled values together. Details
  shows the last time an entry value was changed.
- Press Down to open today's records. Press Up or Down to select an entry, or
  hold either to switch to another recorded date or return to today. An outlined
  dot marks an entry that needs review, and a solid dot marks a confirmed entry.
  Yellow marks unedited entries and green marks manual edits. The log and trend
  show separate totals for confirmed and unconfirmed amounts. Feeds without a
  volume still count toward the number of feeds. The device keeps the last 1,024
  saved entries.
- The hourly chart counts feeds during each of the day's 24 hours. It highlights
  a peak only when one hour has the highest count. Paginated views show the
  current and total page numbers.
- Duplicate protection starts enabled. After a save, Home shows how many
  seconds remain in the one-minute protection window. Pressing Center during
  that window shows that the attempt was blocked and plays two short descending notes.
  The details shortcut remains available for its full eight seconds.
  The record sound setting controls both the success and rejection sounds.
- Undo Latest Feed removes the most recently saved or imported entry. Check
  its time before confirming. In Settings → Device and Data, Clear Records shows the total
  before confirmation. Clearing the log cancels scheduled reminders and keeps
  settings such as the date of birth and feeding preferences.

## Saving settings

Under Settings, choose Baby and Records, Reminders, or Device and Data.
Each row shows its current value on the right. Open Birth Time to see and edit
the full date and time. Once entered, the baby's age appears on Home.

1. In Baby and Records → Birth Time, enter the year, month, day, hour, and
   minute. Choose Review Birth Time to check the full timestamp, then Confirm
   Save to apply it immediately. The same group lets you adjust the usual
   feeding method and formula type.
2. Choose Age-Based or Fixed Volume. Age-Based shows the volume currently
   available to prefill and leaves the field blank when no single-feed amount
   applies. Enter your preferred volume when using Fixed Volume.
3. With changes pending, hold Center on the current settings page and choose
   Save and Apply. You can also continue editing or discard the changes. Clock
   sync, record backup, theme, and duplicate protection are under Device and Data.

## Reminders

Feeding reminders are enabled by default. The switch, interval, and volume are
in Settings → Reminders. When the log is empty, the same screen offers a first
reminder. Once there is an entry, the latest feeding time plus the configured
interval determines the next reminder. Volume
zero is silent. The timer runs while the screen is off. At the deadline, a
four-note chime repeats with a short pause until you press Center. Follow the
baby's hunger and fullness cues alongside reminders.

Press Center once to stop the sound. Release it and press again to log a feed.
On a subpage, this returns you to the previous screen with its draft intact.
Press Up or Down at the prompt to return to that screen directly. While the
screen is off and there is no reminder to acknowledge, the first button press
wakes the screen.

![Home and the entry editor while the reminder sounds, after stopping it, and after logging](feeding-assistant/reminder-actions.png)

The top row shows Home and the bottom row shows an entry being edited. Read
each row from left to right for ringing, the first press to stop the chime, and
the second press to log. Today's count increases on the second press, and the
editor keeps its draft volume. The firmware interface rendered these examples
with sample records.

Fixed intervals are the default. The age-based mode applies to full-term
babies who receive only infant formula. The reminder for a feed uses the
baby's age at that feeding time, so a later age transition keeps that
reminder's deadline. The Next Entry row shows its interval. Highlight it to see
the requirements or the reason an age-based interval is unavailable. Where
an age-based interval does not apply, choose to pause new reminders or use
a fallback interval that you set.
[CDC formula feeding](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/how-much-and-how-often.html)

Records, settings, and reminder state survive reboot. The device restores
reminders after phone sync or manual clock setup and displays overdue
reminders as due. If an upgrade prompts you to choose an interval, select
a mode in Reminders and save it.

## Feeding references

View Feeding References uses the birth time and current feeding pattern. The
overview shows a plum to illustrate growth, alongside frequency and per-feed
or daily amounts where applicable. The Safety Notes screen covers feeding cues,
handling, and when to consult pediatric care. Feeding with powdered formula adds
a Preparation screen between them. Follow pediatric advice for special feeding.

For full-term babies fed only formula, first-week single-feed examples change
at 24, 48, 72, and 168 hours after birth. Enter the birth hour and minute to see
the applicable range. [Westmead Hospital’s bottle-feeding guide, page 2](https://www.nsw.gov.au/sites/default/files/noindex/2026-06/infant-formula-and-bottle-feeding-fact-sheet.pdf#page=2)

General sources were checked on 2026-12-07. The CDC supplies early formula timing. Westmead Hospital supplies the first-week single-feed examples. The American Academy of Pediatrics supplies the end-of-first-month example. The Chinese National Health Commission's assessment guide gives daily milk references at defined age checkpoints, with no interpolation. [CDC breastfeeding](https://www.cdc.gov/infant-toddler-nutrition/breastfeeding/how-much-and-how-often.html) · [CDC formula feeding](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/how-much-and-how-often.html) · [AAP formula feeding](https://www.healthychildren.org/English/ages-stages/baby/formula-feeding/Pages/amount-and-schedule-of-formula-feedings.aspx) · [Chinese National Health Commission assessment guide](https://www.urumqi.gov.cn/wlmqs/c119302/202503/46a1252c2d0e49ab9eeffe6665107d43/files/3.%E5%9B%BD%E5%AE%B6%E5%8D%AB%E7%94%9F%E5%81%A5%E5%BA%B7%E5%A7%94%E5%8A%9E%E5%85%AC%E5%8E%85%E5%85%B3%E4%BA%8E%E5%8D%B0%E5%8F%91%E5%A9%B4%E5%B9%BC%E5%84%BF%E8%90%A5%E5%85%BB%E5%96%82%E5%85%BB%E8%AF%84%E4%BC%B0%E6%9C%8D%E5%8A%A1%E6%8C%87%E5%8D%97%EF%BC%88%E8%AF%95%E8%A1%8C%EF%BC%89%E7%9A%84%E9%80%9A%E7%9F%A5.pdf) · [CDC hunger and fullness cues](https://www.cdc.gov/infant-toddler-nutrition/mealtime/signs-your-child-is-hungry-or-full.html) · [Review of stomach-capacity models](https://pubmed.ncbi.nlm.nih.gov/18436972/)

1. For powdered formula, open Settings → Baby and Records → Formula Preparation.
   Press Center on the mixing water temperature and adjust it with Up or Down.
   Press Center to finish, then press it again on Save Temperature. You can save
   before setting the birth time or the clock.
2. Formula Guidance defaults to Save Temperature Only. After checking the product
   instructions and applicable guidance, choose a WHO, Chinese consumer guidance,
   or routine CDC preset and save. The device uses the baby's birth time to check
   when the preset applies. Check the instructions again if you switch products.
3. Reopen Settings to see or clear the saved temperature. The Formula Preparation
   reference shows the temperature and guidance when they apply. Otherwise it
   prompts for a check and leaves the saved value available in Settings.

The presets cover powdered infant formula before 12 months of age. The WHO
household guidance and the Chinese food regulator's consumer guidance require
their respective minimum temperatures. The routine CDC option applies from two
months of age when routine guidance and safe water apply. Consult pediatric care for premature
or immunocompromised babies or when a specialized formula is needed. Use the
product's water-to-powder ratio, cool the feed, and test its temperature before
feeding. [WHO household guidance](https://www.who.int/publications/i/item/9789241595414) · [Chinese food regulator consumer guidance, p. 49](https://www.gov.cn/xinwen/2016-06/15/5082514/files/dccf1ad4dbb441b1b4dc7e0cd52e415c.pdf#page=57) · [CDC formula preparation and storage](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/preparation-and-storage.html) · [CDC choosing an infant formula](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/choosing-a-formula.html)

## Export, import, and upgrade

1. Open Settings → Device and Data → Record Backup, join the on-screen temporary hotspot on a phone
   or computer, enter its session password, and visit `http://192.168.4.1`.
2. A `.wnbak` file contains feeding times, types, volumes, confirmation status,
   and last edit times. The birth time, reminder settings, theme, and formula preparation settings
   stay on the device.
3. After upload, check the new and retained counts on the device. Open the review
   list to check amounts and select an entry to see its timestamp with seconds
   at the top. Choose Import Confirmed or Import All. An import beyond 1,024
   entries is rejected.
4. The hotspot closes on completion, manual exit, or after about two minutes.

```mermaid
flowchart LR
    A["Device and Data → Record Backup"] --> B["Join the hotspot and open the page"]
    B --> C["Download a record backup"]
    B --> D["Upload a record backup"]
    D --> E["Review new and uncertain entries on the device"]
    E --> F["Confirm or cancel"]
```

| Data | Compatibility |
| --- | --- |
| Backup file | The device accepts current and v0.3.0 `.wnbak` files. A stable ID identifies each feed, and reimport keeps the local version. Different IDs with the same time are flagged for review. |
| Upgrading from v0.1.0 and other old snapshot formats | The first boot starts with empty feeding records and default settings. Later boots continue using the newly saved data. |

Updating from v0.2.0 or v0.3.0 with an application image for the same partition
layout keeps feeds and core settings. Old amounts are labeled unconfirmed,
and saved edit times are retained. Former custom plan values remain inactive.

An app-only update from v0.4.0 on the same partition layout also keeps record
confirmation status and the saved mixing water temperature.

## Build and flash

The target is an ESP32-C3 with 8 MB Flash and ESP-IDF 5.5.3. Activate ESP-IDF
and run the validation gate from the repository root.

```bash
./tools/validate.sh
```

| Output | Use |
| --- | --- |
| `build/FoloToy-AI-Passport-full.bin` | Verified merged firmware for writing to `0x0` on a blank device or for a full refresh. General NVS and PHY data covered by the image may be reset. |
| `build/firmware/<SHA-256>/` | Matching application, bootloader, partition table, ELF, map, and `manifest.json`. Consult the manifest and `flash_args` for image identity and offsets. |
| `build/firmware/<SHA-256>/FoloToy-AI-Passport.bin` | Writes only the factory application at `0x10000` after confirming the target partition layout matches. This keeps writes outside the feeding-data partition. |

This branch's `partitions.csv` puts feeding data in the `movement` NVS
partition at `0x7b0000`, using the app's `feeding` namespace. Recheck a bundle
with `python3 tools/archive_firmware.py verify build/firmware/<SHA-256>`.
[Build and test](../development/engineering/build-and-test.md) · [Flashing and stored data](../development/engineering/firmware-layout.md#flashing-and-stored-data)

### Device acceptance

Host checks cover logging, statistics, manual edit times, reminder state,
age-based references, preparation verification, snapshot upgrades, and backup review. Use these checks on the device after
flashing the corresponding build.

| Action | Expected result |
| --- | --- |
| Set the clock for the first time, then enter the birth time or choose to fill it in later | The birth-time guide appears. Saving or skipping opens Home. Later clock setups return to the previous screen. |
| Save the first feed from the lit home screen on a new device | The entry uses powdered formula by default, and the next reminder countdown starts. |
| Save a birth time and check Home across midnight and 24 hours after birth | Home keeps showing hours at midnight. At 24 hours it shows one completed day, and the reference and default volume change together. |
| Save only a temperature in Formula Preparation, restart, and reopen the page | Settings shows the saved temperature. The reference prompts for a check, and the feeding log remains available. |
| Set a usual volume, log a feed, and choose Confirm and Save from its details | The outlined dot becomes solid, and the volume moves to the confirmed total. |
| Press Center once while Home is lit | A single entry is saved. The selected sound setting applies. Press Down during the prompt to open that entry. |
| With duplicate protection and record sounds enabled, press Center again within a minute of saving | The count stays the same and the device plays two short descending notes. The wait remains visible until the Log Feed action returns. |
| Enable a reminder, let the screen turn off, and wait through several repeats | The four-note chime continues. The first press of Center stops it and leaves the count as it was. Release and press Center again to add a single feed. |
| Wait for a reminder while editing a feed | The first press of Center stops the sound. The second press adds one feed and preserves the draft. |
| In age-based mode, log a feed before 72 hours of age and wait for the original deadline | The current reminder sounds at its original time. New entries after 72 hours use the chosen fallback or pause reminders. |
| Update v0.2.0 or v0.3.0 using the app image with a compatible layout | Records and core settings remain available. Previous amounts appear as unconfirmed. |
| Export and reimport the same backup | Existing entries are retained, and the device displays the new or uncertain entries it found. |

[Development prompt and acceptance scope](feeding-assistant-prompt.md)
