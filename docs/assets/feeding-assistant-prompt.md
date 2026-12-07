**English** · [简体中文](feeding-assistant-prompt.zh_CN.md)

# Feeding Assistant Development Prompt

[The illustrated user guide](feeding-assistant-guide.md) documents the
implemented firmware, controls, and upgrade paths.

Build an offline feeding assistant for FoloToy AI Passport in `passport-wn`. It should help caregivers log feeds quickly, see the next reminder on the home screen, and look up milk amount and preparation information from their selected plan. Read the [repository guidelines](../../AGENTS.md) and [platform documentation](../README.md), check the five Passport skills, and branch from the current baseline. Reuse the BSP and existing button, audio, clock, standby, and local storage implementations. Design a new Chinese interface for feeding with a light background and yellow accents and verify glyph coverage for each screen.

## Logging and history

- Press the center button from home to save the current feeding time. Add the feeding type or actual amount consumed in mL later from today's log or a historical entry. Allow caregivers to correct the time as well. Show success feedback after a save and retain the entry for retry if a save fails.
- Use Up for trends, Down for today's log, and a center hold to open the menu. During the save prompt, Down opens the just-saved entry across midnight. Show today's count and total known volume, seven-day trends, hourly distribution, and individual entries sorted by feeding time.
- Restore records, the date of birth, feeding plans, and reminder settings after reboot. Provide record-only backups over a temporary password-protected hotspot. Keep stable IDs when an entry changes so reimport can preserve local edits, and show legacy entries needing review.

## Home screen and reminders

- Highlight the last feeding time, the next reminder time, and time remaining. Let caregivers set the reminder interval, switch reminders on or off, and set the volume. Calculate the next reminder from the last saved feed and the configured interval. Recalculate after a new entry, undo, or interval change. Allow a first reminder time to be set and show a setup hint until then.
- When the device is powered and the clock is valid, sound the reminder on time even with the screen off. Allow acknowledgment with the center button. Each due reminder sounds once. Show its due state on home and schedule the next one when the caregiver records an actual feed. Caregivers use the reminder alongside the baby's hunger and fullness cues.
- Restore reminder state locally on reboot. Show the clock setup entry while time is unconfirmed. Recalculate once the clock is set and show an overdue reminder as due. Use an injected clock to test midnight, clock corrections, standby, reboot, and duplicate events.

## Age, milk amount, and mixing water

- Let caregivers set a date of birth, calculate age automatically or enter months manually, and choose the feeding pattern separately from the formula product. Match age and pattern to the applicable plan. Label general guidance and verified plan values separately.
- For powdered formula, display the applicable mixing water temperature in °C from the product instructions and relevant local public-health or pediatric guidance. Show the source, label the value as mixing water temperature, follow the applicable cooling instructions before feeding, and use the product's water-to-powder ratio. Show the mixing water field only for powdered formula.
- Show a number when the product, applicable conditions, and source are known. If information is incomplete, guidance conflicts, or a special feeding plan is needed, show a prompt to verify the plan and let the caregiver enter verified values. Use a testable offline rule table with applicability, source, and verification date. Display reference amounts separately from amounts actually consumed.

## Acceptance and delivery

- Record a feed from home and verify reminder recalculation, today's statistics, and the seven-day trend. Undo it and verify the log and next reminder. Change the age or plan and check the reference amount and preparation fields. Test the states for missing product instructions, an unset clock, and a special feeding plan.
- Check the audible reminder with the screen off, mute, midnight rollover, recovery after reboot, and Chinese rendering. Implement logging, reminder calculation, and plan matching as independently testable logic and run `./tools/validate.sh`. Deliver a verified merged image for `0x0` and report build, host, device, and outstanding checks. Get my approval before flashing.

## References

- Feeding amounts and frequency vary with the infant's needs. Check applicability before using general guidance. [CDC infant formula amounts and frequency](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/how-much-and-how-often.html)
- Preparation depends on the product, the infant, and water safety. Mixing temperature and feeding temperature serve different purposes. [CDC formula preparation and storage](https://www.cdc.gov/infant-toddler-nutrition/formula-feeding/preparation-and-storage.html) · [WHO powdered infant formula preparation guidelines](https://www.who.int/publications/i/item/9789241595414)
