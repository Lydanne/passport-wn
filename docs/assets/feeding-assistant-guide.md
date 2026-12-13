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
   time, hold OK, check the full timestamp and choose Save and Exit.
   This sets the age, feeding references, and age-based volume. You can fill it
   in later under Settings → Baby and Records. If the hotspot times out before
   sync, press OK on Home and choose Auto Sync to reopen it.
3. New devices start with formula feeding, powdered formula, and reminders
   enabled. On Home, Up logs direct nursing, OK follows the default entry type (initially powdered formula), and Down logs powdered formula.
   Hold OK to open the menu and press Up from the first item to reach Settings.

## Screen legend

![Home during a countdown, with reminders off, and a feed across midnight in dark mode](feeding-assistant/home-screens.png)

From left to right, the screens show reminder mode, log mode, and a reminder
across midnight in dark mode. The daily count resets at midnight, while the
last feed retains its time and a Yesterday label. The app's LVGL
interface rendered these examples with sample records.

| Screen area | How to read it |
| --- | --- |
| Status line | Home shows the date above the current time on the left and battery above age on the right. Age shows hours and minutes on the first day, days and hours for 1–30 completed days, then calendar months and remaining days. Today’s count follows the elapsed time since the last feed. |
| Reminder card | The upper-right corner gives the scheduled time, including the date when needed. The countdown emphasizes hours and minutes, with smaller seconds. When a reminder is based on the last feed, the bar fills as the interval elapses. |
| Last feed | Log mode shows the elapsed time in large digits with explicit units. Both layouts show the time and method of the last feed and today’s count. |
| Record buttons | The yellow area shows the type each short press logs. During duplicate protection it shows the save result, review button and remaining wait. OK stops the chime or acknowledges a silent reminder or audio failure. |

![Direct nursing, a prefilled volume and a feed across midnight in log mode](feeding-assistant/home-details.png)

Direct nursing hides the volume row when no amount was entered. Prefilled
amounts are labeled as pending confirmation. Review and confirm them in the
entry editor. Other feeding methods show a missing volume as unfilled.

![Settings groups, Device and Data, Auto Sync, and the settings exit prompt](feeding-assistant/feeding-settings.png)

The app rendered these screens with sample data.

## Buttons, records, and statistics

| Button on Home | Action |
| --- | --- |
| Press Up | By default, log direct nursing and leave the volume blank. |
| Press OK | Follow the default entry type, initially powdered formula. During an alert, press once to stop the sound. Release and press again to log. |
| Press Down | By default, log powdered formula. |
| Hold Up | Open Seven Days, starting with the seven days ending today. Press Up or Down to choose a day within the week. Hold Up for the previous week or Down for the next week. Press OK for the selected day's hourly trend, then again for its records. |
| Hold Down | Open Today to see feeds by hour. Press OK to open today's log. |
| Hold OK | Open the menu. Undo Latest is first. Press Up to jump to Settings at the end. |

On subpages, hold OK for about half a second and release to go back. Hold
it for 1.5 seconds to go home. Only unsaved changes trigger an exit prompt.

```mermaid
flowchart TD
    H["Home"] -->|"Press Up, OK, or Down"| R["Save a feed of the indicated type"]
    H -->|"Hold Down"| T["Today's hourly trend"]
    T -->|"Press OK"| L["Today's log"]
    L -->|"Select a row and press OK"| E["Review or edit the feed"]
    H -->|"Hold Up"| W["Seven-day trend"]
    W -->|"Press Up or Down to choose a day, hold to switch weeks"| W
    W -->|"Select a date and press OK"| D["Selected day's hourly trend"]
    D -->|"Press OK"| P["Entries for the selected date"]
    P -->|"Select a row and press OK"| E
```

![Seven Days, the selected day's hourly chart, and its records](feeding-assistant/feature-screens.png)

![An entry with defaults, separate volume totals, and the record dots in dark mode](feeding-assistant/record-status.png)

- A button assigned to a specific feeding type marks that type as confirmed.
  Types set by Follow Default and all prefilled volumes need confirmation.
  Press OK on an entry to check or edit it. Saving confirms
  changes to type or volume. Changing only the time preserves both confirmation
  states. Choose Confirm Type and Volume and then Save Record to confirm the
  filled values together. When leaving with a draft, choose to continue, save, or discard.
- Press OK in Today to open today's records, six per page. Press Up or Down to select an entry, or
  hold either to switch to another recorded date or return to today. An outlined
  dot marks an entry that needs review, and a solid dot marks a confirmed entry.
  Yellow marks unedited entries and green marks manual edits. The log and trend
  show separate totals for confirmed and unconfirmed amounts. Feeds without a
  volume still count toward the number of feeds. Both the device and the web list
  show the most recently saved record first at the same timestamp. When the log
  reaches 1,024 entries, delete a record before adding another.
- Gold steps show cumulative confirmed volume or feed count. Gray steps show the prior period. Dashes and a tilde mark estimates. Short bars show actual counts on the same axis, by hour for a day and by date for Seven Days. A current value that is also the maximum is labeled once. No confirmed volume appears as “-- mL”. Press OK to drill down and hold OK to return to the selected date.
- On a daily chart, tap Up for the previous feeding type or Down for the next. Types wrap around and apply immediately. Press OK for matching records. Hold Up or Down to move between matching dates and today. In Seven Days, tap Up or Down to select a date, including empty dates. Hold Up for the previous seven days or Down for the next seven.
- The top-right arrows surround the active type, initially All. To focus them, tap Down after the final date in Seven Days, or Up on the first entry or Down on the last entry in the log. Press OK in an empty log. Tap Up or Down to preview a type, press OK to apply or hold OK to cancel. Holding a direction cancels the preview and changes week or date. Charts and records share the filter until you return Home. Edited entries that no longer match leave the list.
- With All highlighted, tap Up and press OK to open Trend Options. Change the metric, restore All or open Statistics. The per-feed mean includes confirmed volumes only. The seven-day daily mean uses finished dates with confirmed volumes. Today's statistics for one bottle type show a typical range from the latest 20 matching feeds within seven days when at least five have confirmed type and volume.
- Each hour has one bar. Gold shows the selected day’s feed count. A short gray line marks the previous day’s count. Gold above the line means more feeds, below it means fewer, and a line at the top means equal counts. A thin guide and gray line alone indicate feeds only on the previous day. Hours empty on both days stay blank. Today compares with yesterday through the same time. When feeds have no confirmed volume, the daily curve switches to counts. If only counts are available for the previous day, the difference also uses counts. The rolling seven days ending today compare with the preceding seven through the same cutoff. In Seven Days the difference on the right uses the primary metric on the left. Past periods compare full days or weeks. Missing comparisons, gaps in full dates or an invalid clock suppress the difference. Future entries remain editable in the log but do not contribute to the current chart or estimate.
- Estimates describe recorded habits. The device adds the middle half of the previous seven days' remaining counts or volumes after this time of day to the observed total. It needs at least five eligible dates. The seven-day projection adds today's remainder once. Only ongoing periods have estimates. Missing days, too few samples or records needing review can prevent an estimate. Nursing and combined feeds only support count estimates. Estimates do not set intake targets, create entries or change reminders.
- Duplicate protection starts enabled. For one minute after saving, Home names the button you just used. Tap that same button to review the feed. Confirm and Save is selected. Press OK to confirm the filled type and volume and return Home, or edit the type, volume or time first. Hold OK to leave. Only pending changes trigger a save prompt.
- Opening the entry or confirming unchanged values keeps the original count and deadline. Other buttons remain blocked even if assigned the same type. Two descending notes play if record sounds are enabled. The shortcut lasts only for the current boot. Use the log after a restart or for entries added on the web. With protection off, tapping again logs another feed.

![Home shortcut, review and confirmation on Home](feeding-assistant/quick-review.png)

- Undo Latest targets the most recently saved or imported entry. Review its timestamp, type and volume. If the feed was more than 10 minutes ago, the device asks again with Cancel selected. It also asks again if the clock is unset or the entry is in the future.
- Open feed details from the log or the Home shortcut and choose Delete Record. The confirmation shows the saved entry and defaults to Cancel. Confirm Delete removes just that entry and recalculates reminders. Cancel keeps any unsaved edits.
- When editing a feed time, the clock, birth time or the first reminder, press OK on a field. Tap Up or Down for one step or hold to scroll continuously. Release to stop and press OK to finish editing the field.
- In Settings → Device and Data, Clear Records shows the total
  before confirmation. Clearing the log cancels scheduled reminders and keeps
  settings such as the date of birth and feeding preferences.

## Saving settings

Under Settings, choose Baby and Records, Feeding Reminders, or Device and Data.
Each row shows its current value on the right. Compact lists fit up to nine settings. The second-to-last line explains the selected item. The last line shows the controls. Press Up on the first item to jump to the last, or Down on the last to return to the first. Open Birth Time to see and edit
the full date and time. Once entered, the baby's age appears on Home.

![Feeding mode, button assignments, prefills, reminder preview and duplicate hint](feeding-assistant/feeding-modes.png)

1. In Baby and Records → Birth Time, enter the date and time. Hold OK, review the timestamp and choose Save and Exit. To accept a suggested first value as shown, press OK twice on Minutes.
2. Under Baby and Records, open and save each page separately.

   - **Feeding Mode**. Press OK to edit and Up or Down to select the daily pattern. Breastfeeding defaults to direct nursing or expressed milk. Formula feeding follows the selected product. For mixed feeding, choose the most frequent entry type. A single feed combining different types counts once. Special feeding disables age-based references. Formula Preparation appears only for powdered formula without special feeding.
   - **Home Buttons**. Assign a type or Follow Default to each button. Check the effective action under the options. Duplicate assignments are allowed. Applying recommended buttons changes all three only after saving. Updates preserve your existing buttons.
   - **Volume Prefill**. Press OK to cycle through blank, recent and fixed. Powdered and ready-to-feed formula also support age-based amounts, left blank when unavailable. For fixed amounts, edit the next row from 1 to 999 mL. Hold Up or Down for faster changes. Each entry uses its own type's setting. Nursing and combined feeds stay blank. Updates transfer an old fixed amount only to an identifiable bottle type.

   When a feeding mode change affects age-based reminders, check the current reminder and the next entry before saving. If no age-based interval applies, press OK on the second row to switch between pausing and using the fallback. Confirm Save preserves the existing deadline across restarts after clock sync. The new rule starts with the next feed. Past entries stay unchanged.
3. A yellow dot beside the title marks unsaved edits on this page. Hold OK to choose Continue Editing, Save and Exit, or Exit Without Saving.
   If values are unchanged or restored, the dot disappears and holding OK returns directly. A
   subpage can save its own edits while its parent has a draft. If both have
   pending edits when you go Home, the device asks about each page in turn.
4. Under Settings → Device and Data → Clock Setup, choose Auto Sync. Join the
   hotspot shown on the device and open its sign-in page or visit
   `http://192.168.4.1`. The device saves the phone's local time automatically,
   closes the hotspot and returns to the previous page without confirmation.
   After manual adjustments, hold OK and choose Save and Exit.

## Age reference and recent habits

![Age reference, daily totals, stage prefills, recent volumes and reminder intervals](feeding-assistant/age-settings.png)

- In Settings → Baby and Records → Age Reference, compare general ranges and recent medians. Press OK on Recent Volume to switch milk types. Open Daily Reference and Sources to see daily ranges, averages and the next stage. Use ranges for context only. Complete clock sync and birth time when prompted.
- In Volume Prefill, Recent takes up to 20 of the latest entries of the same type in the past seven days. Both type and volume must be confirmed. At least five eligible entries are needed for the median. Pending prefills do not contribute. Age-Based starts at the low end of the range for review. Edit the next row within that range. The setting only applies to that stage. Missing ranges leave volume blank. Special feeding disables age-based guidance.
- Average count covers logged days in the previous seven calendar days, excluding today. Average confirmed volume includes only days with a confirmed volume. Missing or pending entries can leave totals incomplete. Daily ranges come from the [national assessment guide](https://wjw.fujian.gov.cn/xxgk/fgwj/gjwj/202502/t20250211_6713572.htm) and the CDC sources below. Unavailable ranges are marked as unavailable.
- In Settings → Feeding Reminders, select Recent Pattern. The median interval uses consecutive feeds across all types in the last seven days, with at least five distinct times. Press OK on Recent Median and save. Values outside the supported interval cannot be selected. The interval stays fixed until you explicitly select and save another value. Changing intervals keeps a pending reminder. Turning reminders off cancels it.

## Record sounds

In Settings → Device and Data, turn on Record Sounds and select the volume row below it.
Press OK, then use Up or Down to adjust the volume from 5% to 100% in 5% steps.
The default is 45%. Press OK again, then hold OK and choose Save and Exit.

This setting controls the tones for saved and blocked feeds. Disabling Record Sounds
hides the volume row and keeps the last saved level. Feeding reminders and white
noise have separate volume controls.

## Display and power saving

Under Settings → Device and Data, select Brightness or Screen Timeout. Press OK
to edit, adjust with Up or Down, then press OK again. Hold OK and choose Save and Exit.

- Brightness ranges from 10% to 100% in 5% steps, with a live preview.
  Choose a timeout of 15, 30 or 45 seconds, or 1, 2 or 5 minutes. By default,
  brightness is 85%. The display dims after 20 seconds of inactivity and
  turns off after 45 seconds.
- Press OK on Power Saving to cap brightness at 30%, dim after 5 seconds and
  turn the screen off after 15 seconds. The rows show the effective values.
  Turn Power Saving off to restore manual values. Exit Without Saving restores
  the last saved settings.
- The one-minute timer starts when the screen turns fully off. Wake sooner to resume the same page. After a minute the device returns Home without lighting the screen. Pending edits prompt for a decision on wake. A failed feed save keeps its retry action.
- Feeding reminders and white noise continue as usual. While the phone clock
  or data management hotspot is open, the display stays dim so you can read
  the connection details.

## Reminders

Feeding reminders are enabled by default. The switch, interval, and volume are
in Settings → Feeding Reminders. When the log is empty, the same screen offers a first
reminder. Once there is an entry, the latest feeding time plus the configured
interval determines the next reminder. Volume
zero is silent. The timer runs while the screen is off. At the deadline, a
four-note chime repeats with a short pause until you press OK. Follow the
baby's hunger and fullness cues alongside reminders.

Press OK once to stop the sound. The count stays unchanged. Home shows
the acknowledgment and time since the reminder. Release OK, then press any
record button on Home to log its assigned type. Saving the feed schedules
the next applicable reminder. After reboot, an elapsed deadline alone does
not imply acknowledgment. If all records are in the future, Home prompts
you to check the clock.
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
reminder's deadline. The Formula Entry row shows the interval for formula feeds. Nursing, expressed milk, combined and unknown entries use the fallback or pause. Age-based timing in the first three days requires a birth time. Highlight Formula Entry to see
the requirements or the reason an age-based interval is unavailable. Where
an age-based interval does not apply, choose to pause new reminders or use
a fallback interval that you set.
[CDC formula feeding](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/how-much-and-how-often.html)

Records, settings, and reminder state survive reboot. The device restores
reminders after phone sync or manual clock setup and displays overdue
reminders as due. If an upgrade prompts you to choose an interval, select
a mode in Feeding Reminders and save it.

## White noise

Hold OK on Home and choose White Noise. Select Volume or Timer, press OK to edit, adjust with Up or Down and press OK to finish. Adjusting volume during playback keeps the countdown running. Select Stop and press OK to stop.

When playback is idle, the defaults are 15 minutes and 15% volume. Choose 15, 30, 45 or 60 minutes and 15%, 20% or 25% volume independently of reminders. Keep the device away from the baby and try the lowest volume first. Playback continues when the screen turns off and the device returns Home automatically. Reopen White Noise to check the remaining time, change the volume or stop playback. Recording and duplicate-protection cues stay silent during playback. Holding OK to leave the White Noise page, timer expiry or a feeding reminder stops playback without automatic restart.

## Feeding references

View Feeding References uses the birth time and current feeding pattern. The
overview shows a plum to illustrate growth, alongside frequency and per-feed
or daily amounts where applicable. The Safety Notes screen covers feeding cues,
handling, and when to consult pediatric care. Feeding with powdered formula adds
a Preparation screen between them. Follow pediatric advice for special feeding.

For full-term babies fed only formula, first-week single-feed examples change
at 24, 48, 72, and 168 hours after birth. Enter the birth hour and minute to see
the applicable range. [Westmead Hospital’s bottle-feeding guide, page 2](https://www.nsw.gov.au/sites/default/files/noindex/2026-06/infant-formula-and-bottle-feeding-fact-sheet.pdf#page=2)

The CDC supplies early formula timing. Westmead Hospital supplies the first-week single-feed examples. The American Academy of Pediatrics supplies the end-of-first-month example. The Chinese National Health Commission's assessment guide gives daily milk references at defined age checkpoints, with no interpolation. [CDC breastfeeding](https://www.cdc.gov/infant-toddler-nutrition/breastfeeding/how-much-and-how-often.html) · [CDC formula feeding](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/how-much-and-how-often.html) · [AAP formula feeding](https://www.healthychildren.org/English/ages-stages/baby/formula-feeding/Pages/amount-and-schedule-of-formula-feedings.aspx) · [Chinese National Health Commission assessment guide](https://www.urumqi.gov.cn/wlmqs/c119302/202503/46a1252c2d0e49ab9eeffe6665107d43/files/3.%E5%9B%BD%E5%AE%B6%E5%8D%AB%E7%94%9F%E5%81%A5%E5%BA%B7%E5%A7%94%E5%8A%9E%E5%85%AC%E5%8E%85%E5%85%B3%E4%BA%8E%E5%8D%B0%E5%8F%91%E5%A9%B4%E5%B9%BC%E5%84%BF%E8%90%A5%E5%85%BB%E5%96%82%E5%85%BB%E8%AF%84%E4%BC%B0%E6%9C%8D%E5%8A%A1%E6%8C%87%E5%8D%97%EF%BC%88%E8%AF%95%E8%A1%8C%EF%BC%89%E7%9A%84%E9%80%9A%E7%9F%A5.pdf) · [CDC hunger and fullness cues](https://www.cdc.gov/infant-toddler-nutrition/mealtime/signs-your-child-is-hungry-or-full.html) · [Review of stomach-capacity models](https://pubmed.ncbi.nlm.nih.gov/18436972/)

1. For powdered formula, open Settings → Baby and Records → Formula Preparation.
   Press OK on the mixing water temperature and adjust it with Up or Down.
   Press OK to finish, then hold OK and choose Save and Exit. You can save
   before setting the birth time or the clock.
2. Formula Guidance defaults to Save Temperature Only. After checking the product
   instructions and applicable guidance, choose a WHO, Chinese consumer guidance,
   or routine CDC preset and save. The device uses the baby's birth time to check
   when the preset applies. Check the instructions again if you switch products.
3. Reopen Settings to see the saved temperature or choose Clear Temperature and save. The Formula Preparation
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

1. Hold OK on Home and choose Data Management. Join the open hotspot shown on the device.
   One device can connect at a time. Use the sign-in page or open `http://192.168.4.1` in a browser.
   The page syncs the phone's local time when the device clock needs setting. If this is
   the first clock setup, the birth-time guide appears after you exit Data Management.
2. In Record Details, filter by date and feeding type. The newest records are shown first, eight per page.
   Entries with the same timestamp follow newest save order. Add a feed now or backdate it, with
   second-level precision. Refresh keeps the filters. Refresh and page changes ask before discarding a draft. A failed save
   keeps the form. Confirm Delete to remove an entry. The Data API tab provides a JSON link,
   field descriptions and request examples.
3. In Backup and Migration, download a `.wnbak` file containing feeding times, types, volumes, confirmation status,
   and last edit times. The birth time, reminder settings, theme, and formula preparation settings
   stay on the device.
4. Choose a file and select Check Backup. Review the new and retained entries, the confirmation
   counts for the current selection, and the remaining capacity. Entries that share a timestamp
   with a local entry are skipped by default. Review them and select their checkbox to include them.
   Confirm a selection that fits. A merge commits one snapshot. After an interruption, a restart
   loads either the previous or the complete new snapshot.
5. Continue working after either transfer. Hold OK and release to return to the menu, or hold
   for 1.5 seconds to go Home. The hotspot closes after accepted writes finish. A preview without
   confirmation is discarded on exit.

```mermaid
flowchart LR
    A["Main menu → Data Management"] --> B["Join the hotspot and open the page"]
    B --> C["Download a record backup"]
    B --> D["Check Backup"]
    D --> E["Review additions and confirmation counts in the browser"]
    E --> F["Confirm or cancel"]
```

| Data | Compatibility |
| --- | --- |
| Backup file | The device accepts current `.wnbak` files and files from v0.1.0 through v0.3.0. Reimport keeps the local version of a matching ID. Older files without IDs match one for one by time, type, and volume. Unmatched entries at the same timestamp are flagged for review. |
| Upgrading from v0.1.0 | With an app-only update on the same partition layout, first boot migrates feeding records, the birth date, and compatible settings. Old types and volumes start unconfirmed. |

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
| Set the clock for the first time with the phone, manually, or through Data Management | The birth-time guide appears. Data Management shows the guide after closing the hotspot. Saving or skipping returns to where clock setup started. |
| Choose Auto Sync in Clock Setup, connect the phone and open the page | Local time is saved automatically and the hotspot closes. A failed save keeps the previous clock and offers a retry. |
| In Device and Data, with recording sounds on, switch the theme and then switch back | All nine items fit. The selected hint appears just above the controls. The yellow dot disappears when all values are restored and leaving requires no confirmation. |
| Change an item in a settings group, save a different item in a subpage, then leave the group | The subpage saves separately. The exit prompt lets you save or discard the group's pending edit. |
| Undo entries exactly 10 minutes and 10 minutes 1 second old | Only the older entry requires another confirmation. Cancel is selected by default and keeps the entry and reminder intact. |
| Delete one of several feeds with identical timestamps on the second filtered page | Cancel first, then confirm. Only the selected feed disappears. The filter remains active and focus stays on a valid row. |
| Hold Up and Down while editing each of the four date and time selectors | Year, month, day, hour and minute advance one step at a time until release. |
| Wake a trend page after 59 seconds and again after 60 seconds of screen-off time | The first wake resumes the page. The second shows Home. The timeout keeps the display off and the wake button does not log a feed. |
| Leave unsaved settings or feed changes with the display off for a minute | On wake, the device asks about the edits with Continue Editing selected. |
| Play white noise and wake after one minute with the screen off | Home appears and audio continues. Reopen White Noise to check the remaining time or stop it. |
| Save 65% brightness and a two-minute timeout. Enable Power Saving, save, restart and sync the clock. | The screen shows 30% and 15 seconds. It dims after 5 seconds and turns off after 15. Wake it and disable Power Saving to restore 65% and two minutes. |
| Press OK on the lit home screen to save a first feed on a new device | The entry uses powdered formula by default, and the next reminder countdown starts. |
| Save a birth time and check Home across midnight and 24 hours after birth | Home keeps showing hours at midnight. At 24 hours it shows one completed day, and the reference and default volume change together. |
| Save only a temperature in Formula Preparation, restart, and reopen the page | Settings shows the saved temperature. The reference prompts for a check, and the feeding log remains available. |
| Log a feed, save a time correction, then select Confirm Type and Volume and save | The time correction keeps the volume unconfirmed. Saving the explicit confirmation updates the confirmed total. |
| In Home Buttons, set OK to Bottled Breast Milk and save. On Home, press Up, OK, and Down at least one minute apart | The entries are direct nursing, bottled breast milk and powdered formula. Hold Down to open Today and review the three entries. |
| Enable duplicate protection and record sounds. Tap the same button within a minute of saving and press OK | The saved entry opens. Confirming unchanged values returns Home without changing the count, timestamp, reminder or protection deadline. |
| Tap another button with the same type during protection, then the original button after expiry | The first tap is blocked with two short notes. The later tap adds a feed. |
| Enable a reminder, let the screen turn off, and wait through several repeats | The four-note chime continues. The first press of OK stops it and leaves the count as it was. Release and press OK again to add a single feed. |
| Turn off Feeding Reminders, save, and log another feed from Home | Home shows elapsed time, the last feeding time, and the volume status. OK logs a feed. Turn reminders back on and save to restore the countdown. |
| Hold Up and Down on Home, then press OK on Today | Up opens the seven-day chart. Down opens today's hourly chart. OK opens today's log. Today follows the date at midnight. |
| In Seven Days, hold Up for the previous week, press Up or Down to pick a date, then press OK twice | The first press opens the selected day's hourly chart. The second opens its records. Going back twice returns to that date and week. |
| Save at least seven feeds today, then select the seventh entry in Today's Log | The first page shows six entries. The next page shows the seventh entry and keeps the daily totals visible. |
| Wait for a reminder while editing a feed | The first press of OK stops the sound. The second press adds one feed and preserves the draft. |
| In age-based mode, log a feed before 72 hours of age and wait for the original deadline | The current reminder sounds at its original time. New entries after 72 hours use the chosen fallback or pause reminders. |
| Set the clock backward so a later record is temporarily in the future, then wait until its timestamp | The reminder is rescheduled when the later record becomes eligible, including while the screen is off. |
| Update v0.1.0, v0.2.0 or v0.3.0 using the app image with a compatible layout | Records and compatible settings remain available. Previous amounts appear as unconfirmed. |
| Join the hotspot, add a feed and backdate another, then filter by date and type. Edit and delete a record on the second page and open the JSON link from the Data API tab | Refresh keeps the filters. Edits and deletions affect the selected entry. JSON reflects the current filters and page. |
| Check an old backup, cancel it, then check and confirm it again. Import the same file a second time | The browser shows additions and confirmation counts. Cancel leaves the log unchanged, and a repeated import keeps the post-merge count. |
| Try a merge with one free slot, a definite addition and an entry at the same timestamp as an existing record | The default selection imports the definite addition. On reimport the overlap still requires an explicit selection. Both the device and the web keep existing records when the log is full. |
| Exit with a pending preview, and exit again while a confirmed import is saving | The unconfirmed preview is discarded. A confirmed write finishes before the hotspot closes. |

[Development prompt and acceptance scope](feeding-assistant-prompt.md)
