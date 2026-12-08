**English** · [简体中文](feeding-assistant-prompt.zh_CN.md)

# Feeding Assistant Development Prompt

[The illustrated user guide](feeding-assistant-guide.md) documents the
implemented firmware, controls, and upgrade paths.

Build an offline feeding assistant for FoloToy AI Passport in `passport-wn`. It should help caregivers log feeds quickly, see the next reminder on the home screen, and look up age-based feeding and preparation references. Read the [repository guidelines](../../AGENTS.md) and [platform documentation](../README.md), check the five Passport skills, and branch from the current baseline. Reuse the BSP and existing button, audio, clock, standby, and local storage implementations. Design a new Chinese interface for feeding with a light background and yellow accents and verify glyph coverage for each screen.

## Logging and history

- Press the center button from Home to save the current feeding time, default type, and default volume in mL. Mark defaults, leave unknown fields blank, and keep confirmed volume separate in totals. Retain the draft for retry if a save fails.
- Default new devices to formula feeding, powdered formula, and age-based volume. Offer fixed volume and preserve saved feeding choices during updates. Let caregivers confirm or correct individual feeds, and record the last manual edit time when a saved value changes.
- Use Up for trends, Down for today's log, and a center hold to open the menu. During the save prompt, Down opens the just-saved entry across midnight. Hold Up or Down in the log to switch dates. Show daily totals, seven-day trends, hourly distribution, and individual entries sorted by feeding time.
- Restore saved records and settings on reboot. Keep data from compatible snapshots, and start fresh with older layouts. Provide record backups over a temporary password-protected hotspot. Backups include confirmation status, last manual edit times, and stable IDs so reimport preserves local entries.

## Home screen and reminders

- Enable reminders by default and start the countdown after the first feed or a first reminder the caregiver sets. Highlight the countdown when a reminder is scheduled and emphasize the last feed when reminders are off. Use one Reminders page for the switch, interval, volume, and a first reminder when the log is empty. The age-based interval belongs to the feeding that scheduled it. When the next entry has no applicable age-based interval, pause or use the selected fallback interval.
- When the device is powered and the clock is valid, sound the reminder on time even with the screen off. The four-note chime repeats with a pause until the first press of Center. Release and press again to log one feed. A reminder on a subpage preserves the draft there. Each deadline triggers a single reminder session. Logging a feed schedules the next reminder. Caregivers use the reminder alongside the baby's hunger and fullness cues.
- Restore reminder state locally on reboot. Show the clock setup entry while time is unconfirmed. Recalculate once the clock is set and show an overdue reminder as due. Use an injected clock to test midnight, clock corrections, standby, reboot, and duplicate events.

## Age, milk amount, and mixing water

- After the first clock setup, explain how the birth time determines age, feeding references, and default volume. Let caregivers enter it now or skip and fill it in later in Settings. Once the clock is set, show elapsed hours on Home before 24 hours, completed days from 24 hours, and completed months after one month. Use that age and the feeding pattern for references, including the applicable first-week formula stage. Manage the usual volume and reminder interval in Settings.
- Save the mixing water temperature directly in Formula Preparation, even before setting the clock. Caregivers can select a guidance preset after checking the product instructions and applicable guidance. Use the baby's birth time to apply the preset automatically to the reference. Remind caregivers to use the product ratio and to cool and test the feed before use.
- Prompt for verification if information is incomplete or inapplicable. Follow pediatric advice for special feeding. Label references as per-feed or daily amounts and show actual intake in the record details.

## Acceptance and delivery

- Record a feed from home and verify reminder recalculation, today's statistics, and the seven-day trend. Undo it and verify the log and next reminder. Correct the birth time or feeding pattern and check the reference amount and preparation fields. Test the first 24-hour transition, missing product instructions, an unset clock, and a special feeding plan.
- Check the audible reminder with the screen off, mute, midnight rollover, recovery after reboot, and Chinese rendering. Implement logging, reminder calculation, and age matching as independently testable logic and run `./tools/validate.sh`. Deliver a verified merged image for `0x0` and report build, host, device, and outstanding checks. Get my approval before flashing.

## References

- Feeding amounts and frequency vary with the infant's needs. Check applicability before using general guidance. [CDC infant formula amounts and frequency](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/how-much-and-how-often.html)
- Preparation depends on the product, the infant, and water safety. Mixing temperature and feeding temperature serve different purposes. [CDC formula preparation and storage](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/preparation-and-storage.html) · [WHO powdered infant formula preparation guidelines](https://www.who.int/publications/i/item/9789241595414)
