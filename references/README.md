# Pad2Tab 参考源码

设计时参考过的项目，均固定到具体提交，阅读入口链接到该提交下的文件。开发时可以把它们按固定提交下载到本目录对照阅读；这些本地快照不进 Git 仓库（见 `.gitignore`），因为其中部分项目没有明确允许再分发的许可证。

| 项目 / 固定版本 | 阅读入口 | 用途与许可 |
| --- | --- | --- |
| [arpruss/finger-draw · aa6c2fc](https://github.com/arpruss/finger-draw/tree/aa6c2fc49f10e4fb309b35eb6ba3fa53a13b48ea) | [finger-draw.c](https://github.com/arpruss/finger-draw/blob/aa6c2fc49f10e4fb309b35eb6ba3fa53a13b48ea/finger-draw.c) | 从 Raw Input、HID 坐标读到落指、抬指和鼠标输出的短例子。MIT |
| [precision-trackpad-mapper · 7faf257](https://github.com/nameeenameee/precision-trackpad-mapper/tree/7faf257f91b4a67d9c57d99d79c6396f2c137c80) | [precision-trackpad-mapper.c](https://github.com/nameeenameee/precision-trackpad-mapper/blob/7faf257f91b4a67d9c57d99d79c6396f2c137c80/precision-trackpad-mapper.c) | 阅读 `processRawInputPacket` 和 `FN_MODE_NONE`。对照绝对映射、一次按下与释放。同一份实现也会过滤其他鼠标按钮，设计时要验证外接鼠标。MIT |
| [ayaanchugh3/TabPad · 50e9aa6](https://github.com/ayaanchugh3/TabPad/tree/50e9aa601aecf9b98b9278d146273678edfb83a1) | [区域编辑器](https://github.com/ayaanchugh3/TabPad/blob/50e9aa601aecf9b98b9278d146273678edfb83a1/Sources/TabPad/main.swift) · [macOS 输入桥接](https://github.com/ayaanchugh3/TabPad/blob/50e9aa601aecf9b98b9278d146273678edfb83a1/Sources/TrackpadBridge/TrackpadBridge.c) | 借鉴矩形编辑、毫米与百分比、触点预览。未找到明确开源许可证；在 Pad2Tab 独立实现这些交互，直接复制或分发代码前应取得授权 |
| [Microsoft Windows-classic-samples · 434f600](https://github.com/microsoft/Windows-classic-samples/tree/434f6002bdf9cf9829406c3ff2b33387982d6168/Samples/InjectTouchPointerInput) | [InjectTouch.cpp](https://github.com/microsoft/Windows-classic-samples/blob/434f6002bdf9cf9829406c3ff2b33387982d6168/Samples/InjectTouchPointerInput/cpp/InjectTouch.cpp) | 完整保留 InjectTouchPointerInput 示例目录。用于验证向目标窗口发送原生触摸。示例只演示单点，双指与长按要自行按 API 规范实现。示例代码 MIT |
| [ppy/osu · 78282ec](https://github.com/ppy/osu/tree/78282ec7ff692bc06498313a341cb7b300f349b6) | [触摸映射](https://github.com/ppy/osu/blob/78282ec7ff692bc06498313a341cb7b300f349b6/osu.Game.Rulesets.Osu/UI/OsuTouchInputMapper.cs) · [多指测试](https://github.com/ppy/osu/blob/78282ec7ff692bc06498313a341cb7b300f349b6/osu.Game.Rulesets.Osu.Tests/TestSceneOsuTouchInput.cs) · [触摸设备识别](https://github.com/ppy/osu/blob/78282ec7ff692bc06498313a341cb7b300f349b6/osu.Game/Screens/Play/PlayerTouchInputDetector.cs) | 验证 lazer 如何选择瞄准触点、处理打击和识别输入类型。游戏代码 MIT |
| [osudroid/osu-droid · 8d31b20](https://github.com/osudroid/osu-droid/tree/8d31b200cf3378db2d7c325ced9efee13f263a1d) | [GameScene.java](https://github.com/osudroid/osu-droid/blob/8d31b200cf3378db2d7c325ced9efee13f263a1d/src/ru/nsu/ccfit/zuev/osu/game/GameScene.java) · [Cursor.kt](https://github.com/osudroid/osu-droid/blob/8d31b200cf3378db2d7c325ced9efee13f263a1d/src/com/osudroid/game/Cursor.kt) | 在 `onSceneTouchEvent` 看按触点 ID 处理落指、移动、抬起和取消。Apache-2.0 |
| [xCuri0/TouchpadTablet · 532e224](https://github.com/xCuri0/TouchpadTablet/tree/532e2241928b3ca87dc19993b1c8dfe9c89262af) | [TouchpadTablet.cpp](https://github.com/xCuri0/TouchpadTablet/blob/532e2241928b3ca87dc19993b1c8dfe9c89262af/TouchpadTablet.cpp) · [config.txt](https://github.com/xCuri0/TouchpadTablet/blob/532e2241928b3ca87dc19993b1c8dfe9c89262af/config.txt) | 对照触控板物理尺寸和有效区设置。未找到明确开源许可证，仅作设计参考 |
| [apsun/AbsoluteTouchEx · 63244df](https://github.com/apsun/AbsoluteTouchEx/tree/63244dfea72447f3542c7824019162ec46757ed0) | [README.md](https://github.com/apsun/AbsoluteTouchEx/blob/63244dfea72447f3542c7824019162ec46757ed0/README.md) | 历史方案，参考区域校准和启停交互。它向游戏进程注入 DLL；Pad2Tab 的两种模式使用 Windows 输入 API 即可起步。项目代码 MIT，第三方组件保留各自声明 |

复制获许可的源码时保留适用的版权和许可声明；没有明确许可证的项目（TabPad、TouchpadTablet）只作设计参考，不复制代码。

## Windows 实现依据

- 读取每个触点的坐标、接触标志和编号时查阅[精确式触控板报告规范](https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/touchpad-windows-precision-touchpad-collection)和[原始 HID 报告结构](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-rawhid)。
- 绝对鼠标输出的坐标和多屏标志见 [MOUSEINPUT](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-mouseinput)。触摸序列、长按和抬起坐标要求见 [InjectTouchInput](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-injecttouchinput)。
- 全局快捷键冲突和禁止自动重复的行为见 [RegisterHotKey](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registerhotkey)。游戏的触摸输入语义见 [osu! 触摸设备说明](https://osu.ppy.sh/wiki/en/Gameplay/Input_device/Touch_device)。
