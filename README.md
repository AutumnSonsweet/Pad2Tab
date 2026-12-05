# Pad2Tab

English | [简体中文](README.zh-CN.md)

Pad2Tab turns a laptop touchpad into something like a drawing tablet. Pick an area on the touchpad and an area on the screen, and every point in one maps to a point in the other: put your finger down and the cursor jumps to the matching spot. It was made for osu!, where you have to hit any spot on the screen quickly and precisely.

![Pad2Tab panel](docs/images/panel-en.png)

## Features

- **Absolute positioning**: the same spot on the touchpad always puts the cursor on the same pixel, so you never have to drag the cursor across the screen.
- **Two modes**: in Aim only mode the touchpad just moves the cursor and you hit with the keyboard (Z and X, for example), the same as playing with a mouse. In Touch mode, putting a finger down clicks at that spot and holding it drags sliders, much like playing osu! on a phone. Once your left hand hits, in the tap zone or on the keyboard, the right finger lets go and only aims.
- **Tap zone**: the left part of the touchpad is for your left hand. Each tap hits once wherever the cursor is, so your right hand aims while your left hand keeps the rhythm. You can turn it off.
- **Custom hit keys**: the left mouse button and X by default, both of which osu! accepts out of the box. Either can be changed to another key or mouse button.
- **Only active in the game**: it only takes effect while the target app (osu! by default) is in the foreground. Switch away, turn it off or quit, and the touchpad works normally again.
- **Gesture blocking**: while you play, it can turn off taps, two-finger scrolling and three- and four-finger gestures so a stray swipe doesn't pull you out of the game. You choose which ones to block, and they are restored when you leave the game.
- **Hotkey**: press `Ctrl+Shift+F9` to turn it on or off. The hotkey can be changed.
- **Tray icon**: minimizing the panel hides it in the notification area instead of the taskbar. Click the icon to bring the panel back, or right-click it to turn Pad2Tab on or off or to quit.
- **English and Chinese**: the panel comes in both languages and follows the system light or dark theme.

## Download

Get the latest version from [Releases](https://github.com/AutumnSonsweet/Pad2Tab/releases/latest), unzip it and run `Pad2Tab.exe`. There is nothing to install.

The program isn't code-signed, so the first time you run it Windows may say "Windows protected your PC". Click "More info", then "Run anyway".

## Requirements

- **System**: Windows 11. Windows 10 should work but hasn't been tested. Blocking taps and two-finger scrolling requires Windows 11 24H2 or later.
- **Touchpad**: a Windows precision touchpad. Most Windows laptops from the last few years have one; you can check under Settings > Bluetooth & devices > Touchpad. Older touchpads that rely on vendor drivers, touchscreens and pens are not supported.
- **Games**: made for the osu! (standard) mode of osu!lazer. Other games you aim and click with a mouse, including browser games, also work. Games that only accept touch input don't, because Pad2Tab sends mouse input.

## Usage

1. Run `Pad2Tab.exe`. It always starts turned off.
2. Drag out the aim box on the touchpad preview (left) and the target area on the screen preview (right), then click Save. Double-click a monitor to use the whole screen. The part of the touchpad to the left of the aim box is the tap zone.
3. Choose a mode and check the target app. The default is `osu!.exe`; separate multiple names with `;`.
4. Start the game, then press `Ctrl+Shift+F9` or turn on the switch in the panel.

In osu!lazer, go to Settings > Input > Mouse, turn off "High precision mouse" and leave "Disable clicks during gameplay" off.

Settings are saved in `%APPDATA%\Pad2Tab\config.ini`. The button at the top right of the panel switches between English and Chinese.

## Good to know

- While Pad2Tab is active in the game, an external mouse is ignored whenever a finger is on the touchpad, because Windows can't tell the two apart. It works again as soon as you lift your finger.
- Blocking gestures changes the system touchpad settings while you play. They are restored when you leave the game, turn Pad2Tab off or quit, and also if it crashes. If Pad2Tab is killed (from Task Manager, for example), it restores them the next time it starts, or you can change them back yourself under Settings > Bluetooth & devices > Touchpad.
- At most two hits can be held at once, since osu! has only two hit actions.
- It needs no administrator rights and installs no drivers, services or startup entries.

## Building

You need a C++20 compiler and the Windows SDK. With llvm-mingw:

```powershell
scoop install mingw-mstorsjo-llvm-ucrt cmake ninja
.\scripts\build.ps1            # Release build, then the tests
```

Or by hand:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_RC_COMPILER=windres
cmake --build build
ctest --test-dir build --output-on-failure
```

The result, `build/Pad2Tab.exe`, is a standalone executable with no DLL dependencies. CMakeLists.txt also has MSVC settings, but that build hasn't been tested.

## License

[MIT](LICENSE). Projects consulted during design are listed (in Chinese) in [references/README.md](references/README.md).
