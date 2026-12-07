**English** · [简体中文](feeding-assistant-guide.zh_CN.md)

# Feeding Assistant User Guide

Feeding Assistant runs on the ESP32-C3 FoloToy AI Passport. Records, reminders,
statistics, and feeding references stay on the device. The phone connects to
the device hotspot for clock sync or file transfer.

## First use

1. At boot, open Wi-Fi settings on the phone and join the on-screen
   `Passport-WN-…` hotspot. It is available for about 60 seconds. The sign-in
   page sends the phone's local time. Open `http://192.168.4.1` if it does not appear automatically.
2. The hotspot closes and the device returns home after sync. You can enable
   auto-join on the phone. Hold Up from Home to reopen the hotspot, or press
   Center while the clock needs confirmation to set it manually.
3. Press Center on Home to log a feed. To enable reminders, hold Center to open
   the menu, press Up from its first item to reach Settings, and save after enabling reminders.

## Screen legend

![Home during a countdown, an active reminder, and a reminder due the next day in dark mode](feeding-assistant/home-screens.png)

From left to right, the screens show a countdown, a reminder awaiting
acknowledgment, and a reminder due the next day in dark mode. The app's LVGL
interface rendered these examples with sample records.

| Screen area | How to read it |
| --- | --- |
| Status line | Today's saved feed count, the baby's age, the date, and the battery level. After you save the birth time and set the clock, Home shows minutes in the first hour, hours until 24 hours have passed, then completed days and eventually completed months. |
| Reminder card | The upper-right corner gives the scheduled time, including the date when needed. The countdown emphasizes hours and minutes, with smaller seconds. When a reminder is based on the last feed, the bar fills as the interval elapses. |
| Last feed | The last feeding time, elapsed time, and recorded volume. |
| Center action and shortcuts | Press Center to log a feed or acknowledge an active reminder. During duplicate protection, this area shows how many seconds until another feed can be logged. Press Down while the bottom-right shortcut shows Details to open the just-saved entry. |

![Editing after midnight, saving settings, mixed feeding, hourly distribution, and import preview](feeding-assistant/feature-screens.png)

The top row shows editing a feed after midnight and saving settings. The bottom
row shows a mixed-feeding plan, tied hourly totals, and an import preview. These
screens use sample entries and plans.

## Buttons, records, and statistics

| Button on Home | Action |
| --- | --- |
| Press Center | Save the current feeding time and available defaults for type and volume. Acknowledge a ringing reminder first. |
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
    T -->|"Hold Up"| D
    D -->|"Press Center"| L["Entries for the selected date"]
    L -->|"Select a row and press Center"| E
```

![Feeding record dots in today's log, history, and dark mode](feeding-assistant/record-status.png)

- One press saves the configured feeding type and default volume. The saved
  volume appears in totals immediately. Fields without an applicable default
  stay blank. Correct the type, amount, or time in the entry editor and choose
  Save Changes. After a correction is saved, Details shows its last edit time.
  A failed save keeps the draft available for retry.
- Today and historical entries are listed newest first by feeding time. A
  yellow dot before the time shows an entry with no manual edits. It turns green
  after a manual change is saved. Feeds with unknown volume count toward the
  number of feeds. Volume totals include
  the amounts saved in entries. At the 1,024-entry limit a new record replaces the oldest saved one.
- The hourly chart counts feeds during each of the day's 24 hours. It highlights
  a peak only when one hour has the highest count. Paginated views show the
  current and total page numbers.
- Duplicate protection starts enabled. After a save, Home shows how many
  seconds remain in the one-minute protection window. Pressing Center during
  that window shows that the attempt was blocked and plays two short descending notes.
  The details shortcut remains available for its full eight seconds.
  The record sound setting controls both the success and rejection sounds.
- Undo Latest Feed removes the most recently saved or imported entry. Check
  its time before confirming. In Settings, Clear Records shows the total
  before confirmation. Clearing the log cancels scheduled reminders and keeps
  settings such as the date of birth and feeding plans.

## Saving settings

The Settings title marks changes that are still a draft. Choose Save and Apply
to keep them after reboot. Open Date of Birth and enter the year, month, day,
hour, and minute. Confirm the time to return to Settings. Press Up once to reach
Save and Apply. Continue Editing returns to the previous setting. Discard
Changes exits along the original route.

After you set the birth time, Settings preselects formula feeding and powdered
formula if neither feeding choice has been made. Edit the feeding pattern,
formula product, or Usual Volume at any time. In Usual Volume, zero restores
automatic calculation. The automatic value starts at the lower end of a verified
single-feed range or the applicable example for the first week or around one
month. When there is only a daily total or no applicable single-feed amount,
the amount field stays blank.

## Reminders

Enable reminders in Settings, then choose an interval and volume. When the log
is empty, you can schedule a first reminder. Once there is an entry, the latest
feeding time plus the configured interval determines the next reminder. Volume
zero is silent. The timer runs while the screen is off and plays audio at the
deadline. Press Center to acknowledge. While the screen is off and there is no
reminder to acknowledge, the first button press wakes the screen. Follow the
baby's hunger and fullness cues alongside reminders.

Manual intervals are the default. The verified-plan auto mode uses the date of
birth and feeding type to find an applicable, verified interval. The formula-only
auto mode is for full-term babies who receive only infant formula. It prefers
an applicable verified interval. Otherwise, the device uses 120 minutes on days
0–2 and 180 minutes from one completed month until six months, based on the CDC's
early feeding ranges. Outside those ages, if plans conflict, or if special feeding
applies, Settings and Home explain why no automatic interval is available. The
interval row shows the calculated minutes and updates with the date and plan.
[CDC formula feeding](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/how-much-and-how-often.html)

Records, settings, and reminder state survive reboot. The device recalculates reminders after phone sync or manual clock setup. A due reminder recovered during clock setup is shown as due.

## Feeding references

View Feeding References opens three screens. A small centered plum illustrates how stomach capacity changes as a baby grows. The overview shows the applicable group, feeding frequency, and amount, with per-feed and daily totals labeled separately. Numbers are marked as general guidance or values from a verified plan. A mixed-feeding plan and powdered formula preparation can be matched independently. For nursing, follow hunger and fullness cues. The Plan and Preparation screen shows the caregiver's verified plan. The Safety Notes screen covers feeding cues, handling, and when to consult pediatric care. Special feeding mode directs caregivers to pediatric care and suppresses general numerical guidance.

For full-term babies fed only formula, first-week single-feed examples change
at 24, 48, 72, and 168 hours after birth. Enter the birth hour and minute to see
the applicable range. [Westmead Hospital’s bottle-feeding guide, page 2](https://www.wslhd.health.nsw.gov.au/ArticleDocuments/1371/Infant%20formula%20and%20bottle%20feeding%20fact%20sheet.pdf.aspx#page=2)

General sources were checked on 2026-12-07. The CDC supplies early formula timing. Westmead Hospital supplies the first-week single-feed examples. The American Academy of Pediatrics supplies the end-of-first-month example. The Chinese National Health Commission's assessment guide gives daily milk references at defined age checkpoints, with no interpolation. [CDC breastfeeding](https://www.cdc.gov/infant-toddler-nutrition/breastfeeding/how-much-and-how-often.html) · [CDC formula feeding](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/how-much-and-how-often.html) · [AAP formula feeding](https://www.healthychildren.org/English/ages-stages/baby/formula-feeding/Pages/amount-and-schedule-of-formula-feedings.aspx) · [Chinese National Health Commission assessment guide](https://www.urumqi.gov.cn/wlmqs/c119302/202503/46a1252c2d0e49ab9eeffe6665107d43/files/3.%E5%9B%BD%E5%AE%B6%E5%8D%AB%E7%94%9F%E5%81%A5%E5%BA%B7%E5%A7%94%E5%8A%9E%E5%85%AC%E5%8E%85%E5%85%B3%E4%BA%8E%E5%8D%B0%E5%8F%91%E5%A9%B4%E5%B9%BC%E5%84%BF%E8%90%A5%E5%85%BB%E5%96%82%E5%85%BB%E8%AF%84%E4%BC%B0%E6%9C%8D%E5%8A%A1%E6%8C%87%E5%8D%97%EF%BC%88%E8%AF%95%E8%A1%8C%EF%BC%89%E7%9A%84%E9%80%9A%E7%9F%A5.pdf) · [CDC hunger and fullness cues](https://www.cdc.gov/infant-toddler-nutrition/mealtime/signs-your-child-is-hungry-or-full.html) · [Review of stomach-capacity models](https://pubmed.ncbi.nlm.nih.gov/18436972/)

1. In Settings, save the birth time and check the feeding pattern and formula
   product. Once the clock is set, Home and feeding references update the
   baby's age automatically. Enable special feeding when the baby needs an
   individualized plan.
2. Enter the age range, type, amount, and source identifier in a feeding plan
   slot. Include a reminder interval if the plan specifies one. The identifier
   supports 20 letters, digits, or common symbols, such as
   a product identifier from the container or a pediatric care plan reference.
3. For powdered formula, enter a mixing water temperature you have **checked
   against both the specific product instructions and applicable guidance**.
   Select the applicable public guidance, mark the plan as verified, and save.
   Confirm the clock before saving a new review date.
4. Open the feeding reference. Changing the age or type selects the applicable
   plan. The screen prompts for verification when information is missing,
   instructions conflict, ranges overlap, or special feeding applies. The
   firmware starts with no product plan.

The firmware references were checked on 2026-12-07. The WHO household guidance
and the Chinese food regulator's consumer guidance require their respective
minimum temperatures. The routine CDC option applies from two months of age
when routine guidance and safe water apply. Consult pediatric care for premature
or immunocompromised babies or when a specialized formula is needed. Use the
product's water-to-powder ratio, cool the feed, and test its temperature before
feeding. [WHO household guidance](https://www.who.int/publications/i/item/9789241595414) · [Chinese food regulator consumer guidance, p. 49](https://www.gov.cn/xinwen/2016-06/15/5082514/files/dccf1ad4dbb441b1b4dc7e0cd52e415c.pdf#page=57) · [CDC formula preparation and storage](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/preparation-and-storage.html)

## Export, import, and upgrade

1. Open Export and Import, join the on-screen temporary hotspot on a phone
   or computer, enter its session password, and visit `http://192.168.4.1`.
2. A `.wnbak` file contains feeding times, types, recorded volumes, and last
   edit times. The date of birth, reminder settings, theme, and feeding plans
   stay on the device.
3. After upload, check the new and retained counts on the device. Open the
   review list to check uncertain times and amounts. Choose confirmed entries
   only or include the entries for review. An import beyond 1,024 entries is rejected.
4. The hotspot closes on completion, manual exit, or after about two minutes.

```mermaid
flowchart LR
    A["Menu Export and Import"] --> B["Join the hotspot and open the page"]
    B --> C["Download a record backup"]
    B --> D["Upload a record backup"]
    D --> E["Review new and uncertain entries on the device"]
    E --> F["Confirm or cancel"]
```

| Data | Compatibility |
| --- | --- |
| Backup file | The device accepts the current `.wnbak` format. A stable ID identifies each feed, and reimport keeps the local version. Different IDs with the same time are flagged for review. |
| Upgrading from an older version | The first boot starts with empty feeding records and default settings. Later boots continue using the newly saved data. |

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
plan matching, the old snapshot reset, and backup review. Use these checks on the device after
flashing the corresponding build.

| Action | Expected result |
| --- | --- |
| Boot and sync from the phone | Sync closes the hotspot and returns home. The date, battery level, and countdown are readable. |
| Save a birth time and check Home across midnight and 24 hours after birth | Home keeps showing hours at midnight. At 24 hours it shows one completed day, and the reference and default volume change together. |
| Set a usual volume, log a feed, then correct the amount | One press saves the type and default amount. The new entry has no edit time. After saving a correction, Details shows the last edit time and totals reflect the correction. |
| Press Center once while Home is lit | A single entry is saved. The selected sound setting applies. Press Down during the prompt to open that entry. |
| With duplicate protection and record sounds enabled, press Center again within a minute of saving | The count stays the same and the device plays two short descending notes. The wait remains visible until the Log Feed action returns. |
| Enable a reminder and wait for the screen to turn off | The reminder sounds on time while the device is powered, the clock is set, and the volume is nonzero. Center acknowledges the alert. A separate press logs a feed. |
| Upgrade an older build using the app image with a compatible layout | The first boot starts with empty records and default settings. The next boot keeps data saved by the new version. |
| Export and reimport the same backup | Existing entries are retained, and the device displays the new or uncertain entries it found. |

[Development prompt and acceptance scope](feeding-assistant-prompt.md)
