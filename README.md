**简体中文** · [English](README.en.md)

# 喂奶助手

FoloToy AI Passport 上的离线喂奶日志和提醒。短按中键即存一笔，带入常用方式和奶量，实际喝入量可在明细确认。首页按提醒开关突出倒计时或上次喂奶，出生时间保存后会自动更新宝宝年龄和喂养参考。

![正常倒计时、提醒关闭和暗黑跨日的三个首页](docs/assets/feeding-assistant/home-screens.png)

## 快速开始

1. 开机后，手机加入屏幕显示的 `Passport-WN-…` 热点对时，也可以按中键手动校时。首次校时后，选「现在填写」设置宝宝出生时间，用于计算月龄和按龄更新喂养参考。也可以选「以后再填」。
2. 新设备默认使用配方奶粉并开启提醒。亮屏首页短按中键记一笔，开始下一次提醒的倒计时。右下角显示「明细」时，按下键可直达刚记的记录。默认开启防误记录。
3. 到点后设备会循环播放四音铃声。第一次按中键停铃，松开后再短按才记一笔。[查看停铃和记录的图例](docs/assets/feeding-assistant-guide.zh_CN.md#提醒)
4. 按下键查看记录，长按上下键换日。按上键看七日趋势与时段分布。长按中键打开菜单，从「设置」进入「宝宝与记录」「提醒」或「设备与数据」。

[图文使用指南](docs/assets/feeding-assistant-guide.zh_CN.md) · [开发需求](docs/assets/feeding-assistant-prompt.zh_CN.md)

## 固件

用 ESP-IDF 5.5.3 运行 `./tools/validate.sh`。已校验的合并固件为 `build/FoloToy-AI-Passport-full.bin`，写入地址为 `0x0`。从 v0.2.0 或 v0.3.0 更新时，可在分区相同的设备上仅写入应用以保留记录。从 v0.1.0 等旧数据格式升级时，首次启动会重置喂奶记录和设置。[构建、刷写与真机验收](docs/assets/feeding-assistant-guide.zh_CN.md#构建与刷写)
