**English** · [简体中文](feeding-assistant-prompt.zh_CN.md)

# Feeding Assistant Development Prompt

[The illustrated user guide](feeding-assistant-guide.md) documents the
implemented firmware, controls, and upgrade paths.

Build an offline feeding assistant for FoloToy AI Passport in `passport-wn`. It should help caregivers log feeds quickly, see the next reminder on the home screen, and look up age-based feeding and preparation references. Read the [repository guidelines](../../AGENTS.md) and [platform documentation](../README.md), check the five Passport skills, and branch from the current baseline. Reuse the BSP and existing button, audio, clock, standby, and local storage implementations. Design a new Chinese interface for feeding with a light background and yellow accents and verify glyph coverage for each screen.

## Logging and history

- Save Feeding Mode, Home Buttons and Volume Prefill independently. Separate daily patterns from entry types. Allow a default type for mixed feeding and count a combined feed once. Preview changes to age-based reminders, preserve the current deadline and offer pause or fallback for future feeds.
- On new devices, start in formula mode. Up logs nursing, OK follows the default (initially powdered formula), and Down logs powdered formula. Preview each customizable action and flag duplicates. Preserve existing buttons on upgrade and apply recommendations only on request. Confirm explicitly assigned types and mark defaults and prefilled amounts for review.
- Give expressed milk, powdered and ready-to-feed formula separate blank, recent or fixed amounts. Offer stage-specific prefills for formula. Use up to 20 fully confirmed entries per type in seven days, with a minimum of five for a median. Show age ranges separately from recorded averages. Leave nursing and combined feeds blank. Separate confirmed totals, retain drafts on failure and timestamp saved manual changes.
- On Home, hold Up for Seven Days, Down for Today, and OK for the menu. In Seven Days, press Up or Down to select a date within the week and hold either to switch weeks. Press OK to see the selected day's hourly feed counts, then press OK again for that day's records. Open an entry from the log to fill in details. Hold Up or Down in the log to switch dates. Show daily totals and sort the records by feeding time.
- Restore saved records and settings on reboot. Migrate v0.1.0 snapshots and retain compatible newer data. Open Data Management from the main menu to browse, edit and back up records over a temporary single-client hotspot. Include confirmation status, last manual edit times, and stable IDs in new backups. Offer a merge preview for current and older backups, check remaining space against the chosen additions, and skip timestamp overlaps by default.
- Preserve existing records when the log is full. Keep confirmation status when changing only the time, and keep an unsaved draft until the user saves or chooses to discard it. On both lists, order entries with the same timestamp by newest save first.

## Home screen and reminders

- Both Home layouts show the latest feeding method and today’s count. Use large digits and explicit time units in log mode. Hide empty nursing volumes and distinguish prefilled amounts from confirmed ones. Stopping the chime only acknowledges the reminder. Update the count after a successful save.
- Enable reminders by default and start the countdown after the first feed or a first reminder the caregiver sets. Highlight the countdown when a reminder is scheduled. With reminders off, highlight the time elapsed since the last feed and show its recorded time, volume, and confirmation status. Use the Feeding Reminders page for the switch, interval, volume, and a first reminder when the log is empty. The age-based interval belongs to the feeding that scheduled it. Check the actual type of each feed and pause or use the selected fallback if age-based timing does not apply. Require explicit selection and saving for a recent median interval. Keep the current deadline.
- When the device is powered and the clock is valid, sound the reminder on time even with the screen off. The four-note chime repeats with a pause until the first press of OK. Release and press again to log one feed. A reminder on a subpage preserves the draft there. Each deadline triggers a single reminder session. Logging a feed schedules the next reminder. Caregivers use the reminder alongside the baby's hunger and fullness cues.
- Restore reminder state locally on reboot. Show the clock setup entry while time is unconfirmed. Recalculate once the clock is set and show an overdue reminder as due. Use an injected clock to test midnight, clock corrections, standby, reboot, and duplicate events.
- Offer brightness and screen timeout under Device and Data. Preview brightness immediately and revert on discard. Power Saving caps brightness at 30%, dims after 5 seconds and turns off the screen after 15 seconds of inactivity. Preserve manual settings, reminders and white noise.
- Offer Auto Sync in Clock Setup so a phone on the device hotspot can supply its local time. Save and apply that time automatically without confirmation. Wrap option selection at both ends and show up to seven settings per page with hints below the options. Each settings editor saves its own changes. Return directly if values are unchanged or restored. Only offer to continue editing, save or discard when there are unsaved changes.

## Age, milk amount, and mixing water

- After the first clock setup, explain how the birth time determines age, feeding references, and default volume. Let caregivers enter it now or skip and fill it in later in Settings. Home shows the date above the current time on the left and battery above age on the right. Age shows hours and minutes on the first day, days and hours for 1–30 completed days, then calendar months and remaining days. Today’s count follows the elapsed time since the last feed. Use that age and the feeding pattern for references, including the applicable first-week formula stage. Manage the usual volume and reminder interval in Settings.
- Save the mixing water temperature directly in Formula Preparation, even before setting the clock. Caregivers can select a guidance preset after checking the product instructions and applicable guidance. Use the baby's birth time to apply the preset automatically to the reference. Remind caregivers to use the product ratio and to cool and test the feed before use.
- Prompt for verification if information is incomplete or inapplicable. Follow pediatric advice for special feeding. Label references as per-feed or daily amounts and show actual intake in the record details.

## Acceptance and delivery

- Record a feed from home and verify reminder recalculation, today's statistics, and the seven-day trend. Undo it and verify the log and next reminder. Correct the birth time or feeding pattern and check the reference amount and preparation fields. Test the first 24-hour transition, missing product instructions, an unset clock, and a special feeding plan.
- Check the audible reminder with the screen off, mute, midnight rollover, recovery after reboot, and Chinese rendering. Implement logging, reminder calculation, and age matching as independently testable logic and run `./tools/validate.sh`. Deliver a verified merged image for `0x0` and report build, host, device, and outstanding checks. Get my approval before flashing.

## References

- Feeding amounts and frequency vary with the infant's needs. Check applicability before using general guidance. [CDC infant formula amounts and frequency](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/how-much-and-how-often.html)
- Preparation depends on the product, the infant, and water safety. Mixing temperature and feeding temperature serve different purposes. [CDC formula preparation and storage](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/preparation-and-storage.html) · [WHO powdered infant formula preparation guidelines](https://www.who.int/publications/i/item/9789241595414)
