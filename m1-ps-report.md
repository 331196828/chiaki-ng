# M1 → PS 调查报告

日期：2026-12-03；分支：`codex/ui-standby`。

## 结论

尚不能确定这台 ROG Xbox Ally X 单按 M1 时，经过 Armoury Crate、Moonlight 和 Sunshine 后是否产生输入，更不能确定千秋收到的 SDL 按钮名或 Qt 键名。ASUS 对 ROG Xbox Ally 的说明称 M1/M2 可作为宏键，并可在不同控制模式或游戏配置中重新绑定；这不足以证明单按 M1 的默认输出或当前配置。未接触实际设备，不能将 `guide`、`misc1`、`paddle1`–`paddle4` 或 `back` 当成已证实的答案。

因此按照“有证据时才改代码”的条件，没有修改映射代码或默认值。目前默认 `start` 仍将 Menu/Start 转成 PS-only，目标尚未实现；已有保存的 `settings/ps_button_source` 也会覆盖代码默认值。Command Center 未改动。

## 查证结果

- `gui/src/settings.cpp:998`：`GetPsButtonSource()` 在无已保存值时返回 `start`。
- `gui/src/controllermanager.cpp:568` 和 `:808`：普通 SDL `start` 对应 PS 的 OPTIONS，`back` 对应 SHARE，`guide` 对应 PS。`:832` 的 `GetState` 将配置字符串交给 SDL 解析；该按钮按下时清除其普通映射位并设置 PS。故选中 `start` 时它不会发 OPTIONS。SDL 文档说明该函数将字符串转换为标准手柄按钮枚举，不证明某台设备的物理键映射：[SDL 文档](https://wiki.libsdl.org/SDL2/SDL_GameControllerGetButtonFromString)。
- `gui/src/streamsession.cpp:533` 读取设置；`:1393`、`:1462`、`:1485` 在反馈路径中传给 `GetState`。普通会话合并键盘状态；Veyra bridge 分支选择一个 SDL 手柄，不合并键盘状态。
- `gui/src/qmlmainwindow.cpp:7704`：普通会话在非抓取输入时将符合条件的自发键盘事件转给 session，快捷键会先处理；桥接会话将键盘事件留给 QML。`streamsession.cpp:1054` 仅在键盘控制启用、键已映射且非自动重复时更新键盘状态。键盘输入不能通过 `ps_button_source` 的 SDL 查询直接指定。
- [ASUS 官方 ROG Ally / ROG Xbox Ally 指南](https://rog.asus.com/nl/articles/guides/15-tips--shortcuts-to-set-up-and-optimize-your-rog-ally/)描述 M1/M2 的默认组合宏及按控制模式配置按键，并未给出 Xbox Ally X 单按 M1 端到端的输出。不能用旧款 Ally X 的默认行为替代该型号的证据。
- [Moonlight 的手柄输入代码](https://github.com/moonlight-stream/moonlight-qt/blob/master/app/streaming/input/gamepad.cpp)包含标准按钮、misc 和 paddle 的协议标志；这只说明客户端有对应路径，不证明本设备 M1 产生其中某个按钮，也不保证宿主虚拟手柄保留它。
- [Sunshine Windows ViGEm 的 Xbox 360 转换](https://github.com/LizardByte/Sunshine/blob/master/src/platform/windows/input.cpp)将 START 转为 XUSB START，将 HOME 或 MISC_BUTTON 转为 XUSB GUIDE；该转换函数未将 paddle 标志写入 X360 按钮报告。这是该 Windows 实现的证据，不应未经确认推广到其他宿主、版本或后端。SDL 最终名称仍取决于宿主设备及 SDL 映射。

## 修改与验证

只新增本报告，没有改源码或设置。通过阅读上述调用路径和公开文档进行静态核对；未做设备实测，因此无法验证 M1、Start 或 PS5 上的实际行为。仓库 `test/CMakeLists.txt` 注册了 `unit` 测试，但本次没有代码修改或可供设备验证的测试；遵照要求未触发构建，也未运行测试。未提交、未推送。

## 下一步需要的信息

1. 提供 Armoury Crate 中 Moonlight 实际使用的控制模式、游戏配置，以及 M1 的主功能和次功能当前绑定；说明是否使用默认配置。
2. Moonlight 连接 Sunshine 后，在宿主上用能显示**虚拟手柄**各按钮及 SDL 名称的输入查看工具，分别按放 M1、Menu/Start，并记录设备名称、各按钮变化；同时确认是否出现键盘事件。也请提供 Sunshine 宿主系统、版本及虚拟手柄类型/后端。若 M1 无反应，需要先确认其配置和输入是否到达 Moonlight/宿主。
3. 根据实测确定可区分的输入，再选择最小修改；同时检查实际保存的 `settings/ps_button_source`，因为修改默认值不会覆盖它。完成后在 PS5 验证单按 M1 仅触发 PS、单按 Menu 仅触发 OPTIONS，按下及释放均正常。
