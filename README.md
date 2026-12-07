**简体中文** · [English](README.en.md)

# 喂奶助手

FoloToy AI Passport 上的离线喂奶日志和提醒。首页显示今日记录次数、下次提醒倒计时、上次喂奶和电量。短按中键就能记一笔，奶量和喂养方式可稍后补填。

![正常倒计时、提醒待确认和暗黑跨日的三个首页](docs/assets/feeding-assistant/home-screens.png)

## 快速开始

1. 开机后，手机加入屏幕显示的 `Passport-WN-…` 热点对时。首页时间待确认时，也可以短按中键手动校时。
2. 在亮屏首页短按中键保存喂奶时间。右下角显示「补填」时，按下键可直达刚记的记录。默认开启防误记录，首页会显示再次记录前要等几秒。
3. 按上键看七日趋势与时段分布。长按中键进菜单，可设置提醒、查看喂养参考及导出喂奶记录。

[图文使用指南](docs/assets/feeding-assistant-guide.zh_CN.md) · [开发需求](docs/assets/feeding-assistant-prompt.zh_CN.md)

## 固件

用 ESP-IDF 5.5.3 运行 `./tools/validate.sh`。已校验的合并固件为 `build/FoloToy-AI-Passport-full.bin`，写入地址为 `0x0`。更新已有设备前，请核对分区布局，并按指南选择保留记录的应用分区刷写方式。[构建、刷写与真机验收](docs/assets/feeding-assistant-guide.zh_CN.md#构建与刷写)
