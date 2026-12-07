**简体中文** · [English](README.en.md)

# passport-wn

## 喂奶助手

面向 FoloToy AI Passport 的离线喂奶助手项目。首版目标是在设备上记录每次喂奶、查看历史、从首页看到下次提醒并到点响铃，再按所选喂养方案查看参考奶量和冲调用水温度。

当前固件是继承的胎动助手开发基线。BSP、按键、显示、音频、校时、低功耗和本地存储实现可用于喂奶助手开发。[源项目 passport-td](https://github.com/Lydanne/passport-td)

## 开始开发

1. 阅读 [AGENTS.md](AGENTS.md) 和 [平台文档](docs/README.md)。
2. 运行 `python3 tools/install_passport_skills.py --check`。缺少项目 Skill 时，使用同一脚本的 `--install` 安装。
3. 在 Codex 打开本项目，使用 [喂奶助手开发提示词](docs/assets/feeding-assistant-prompt.zh_CN.md)。其中列出了页面、按键、提醒、奶量与水温的依据，以及验收步骤。
