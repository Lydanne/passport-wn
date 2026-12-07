**简体中文** · [English](README.en.md)

# 喂奶助手

FoloToy AI Passport 上的离线喂奶日志和提醒。首页显示今日记录次数、下次提醒倒计时、上次喂奶和电量。短按中键会保存一笔，并带入设置中的喂养方式和常用奶量。需要修正时可打开明细。出生时间、喂养方式、常用奶量及提醒都在「设置」中管理，喂养参考按年龄更新。

![正常倒计时、提醒待确认和暗黑跨日的三个首页](docs/assets/feeding-assistant/home-screens.png)

## 快速开始

1. 开机后，手机加入屏幕显示的 `Passport-WN-…` 热点对时。首页时间待确认时，也可以短按中键手动校时。
2. 在亮屏首页短按中键记一笔。右下角显示「明细」时，按下键可直达刚记的记录。默认开启防误记录，首页会显示再次记录前要等几秒。
3. 按上键看七日趋势与时段分布。长按中键进菜单，可设置提醒、查看喂养参考及导出喂奶记录。

[图文使用指南](docs/assets/feeding-assistant-guide.zh_CN.md) · [开发需求](docs/assets/feeding-assistant-prompt.zh_CN.md)

## 固件

用 ESP-IDF 5.5.3 运行 `./tools/validate.sh`。已校验的合并固件为 `build/FoloToy-AI-Passport-full.bin`，写入地址为 `0x0`。从 v0.2.0 更新时，可在分区相同的设备上仅写入应用以保留记录。旧数据格式升级时，首次启动会重置喂奶记录和设置。[构建、刷写与真机验收](docs/assets/feeding-assistant-guide.zh_CN.md#构建与刷写)
