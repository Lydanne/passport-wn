[简体中文](README.md) · **English**

# passport-wn

## Feeding Assistant

An offline feeding assistant project for FoloToy AI Passport. The first version will log feeds, show their history and the next reminder, sound an alert at the scheduled time, and look up milk amount and mixing water temperature from a selected feeding plan.

The current firmware is the inherited fetal movement tracker baseline. Its BSP, buttons, display, audio, clock, standby, and local storage implementations are available for reuse. [Source project passport-td](https://github.com/Lydanne/passport-td)

## Start development

1. Read [AGENTS.md](AGENTS.md) and the [platform documentation](docs/README.md).
2. Run `python3 tools/install_passport_skills.py --check`. Use the same script with `--install` to install missing project skills.
3. Open this project in Codex and use the [feeding assistant development prompt](docs/assets/feeding-assistant-prompt.md). It covers screens, controls, reminders, the basis for feeding references, and acceptance checks.
