# 千秋-ng（简体中文）

这是基于 `streetpea/chiaki-ng` 的 Windows x64 简体中文本地化版本，面向
Windows 掌机的 PS4 / PS5 Remote Play 使用场景。

## 本地化范围（第一版）

- 主机发现、注册、隐藏与唤醒。
- PS5 Remote Play PIN 配对。
- PSN 登录、自动远程连接和常见连接状态。
- 串流中的音量、画面显示、连接、丢包和丢帧状态。
- 常用的音视频、手柄、配置页标签与选项。
- Windows 安装器和程序详情中的简体中文名称。

未翻译的高级渲染、色彩映射和调试项会自动显示英文，不会影响串流功能。

## Windows x64 构建

在项目根目录触发 `.github/workflows/build-msys2.yml` 的手动构建。该工作流
会生成 `qianqiu-ng-zh-CN-windows-installer.exe`，适用于 AMD / Intel 的
Windows 掌机（包括 ROG Ally）；不要使用 ARM64 构建产物。

构建依赖 Qt 6 LinguistTools：构建时会把
`gui/translations/chiaki_zh_CN.ts` 编译为内置的 Qt `.qm` 资源，因此安装后
不需要另行放置语言包。

## 许可证与说明

上游项目采用 AGPL-3.0。此本地化版本保留上游版权、许可证和功能行为，
不隶属于 Sony 或 Street Pea。任何公开分发的修改版应同时提供对应源码并遵守
AGPL-3.0。

Windows 安装器使用随源码附带的 `ChineseSimplified.isl` 简体中文消息文件；该文件
保留了其维护者 Zhenghan Yang（Kira）与来源说明。

