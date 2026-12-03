# 线声 · WireTone

把 Windows 电脑正在播放的声音，通过数据线或局域网送到手机和平板。适合台式机没有音箱、显示器没有扬声器，或临时想用平板外放的场景。电脑和移动端都使用原生应用，默认通过 USB 连接。

WireTone streams Windows system audio to Android, iPhone, and iPad over USB or local Wi-Fi.

![线声在 Windows、iPhone 和 Android 上的实际界面](docs/interface.png)

## 下载

从 [GitHub Releases](https://github.com/emt-faze/WireTone/releases/latest) 下载一个 Windows 发送端，再选一个对应的移动接收端。

| 安装在哪台设备 | 下载文件 | 使用条件 |
| --- | --- | --- |
| Windows 电脑 | [Windows x64 便携包](https://github.com/emt-faze/WireTone/releases/download/v1.1.0/WireTone-Windows-x64.zip) | 在 Windows 11 x64 上验证。解压后运行 `WireTone.exe` |
| 安卓手机或平板 | [Android APK](https://github.com/emt-faze/WireTone/releases/download/v1.1.0/WireTone-Android.apk) | Android 8.0 或更高版本，支持 arm64、armeabi-v7a 和 x86_64 |
| iPhone 或 iPad | [iOS / iPadOS IPA](https://github.com/emt-faze/WireTone/releases/download/v1.1.0/WireTone-iOS.ipa) | iOS / iPadOS 15 或更高版本，使用 Sideloadly 等工具签名侧载 |

本次 APK 使用测试签名。已经安装其他签名版本的用户可能遇到更新冲突，卸载旧版会清除其本地设置。IPA 为未签名安装包，需要使用自己的 Apple 签名。[Sideloadly 使用说明](https://sideloadly.io/)

## 第一次用数据线播放

1. **准备电脑端。** 解压 Windows 便携包。连接安卓时，如果电脑还没有 ADB，可以运行包内的 `setup-android.ps1`，或从 Google 下载 Windows 版 Platform-Tools，把解压得到的 `platform-tools` 文件夹放在 `WireTone.exe` 旁边。连接苹果设备时，电脑需要安装 Apple 移动设备支持，并能识别这台 iPhone 或 iPad。[Google Platform-Tools](https://developer.android.com/tools/releases/platform-tools) · [Apple 设备识别说明](https://support.apple.com/en-us/108643)
2. **连接手机或平板。** 用支持数据传输的 USB 线连接电脑。安卓在「开发者选项」中打开「USB 调试」，解锁后允许自己的电脑调试。iPhone 或 iPad 如有提示，选择「信任此电脑」。
3. **播放声音。** 打开电脑和移动设备上的「线声」，移动端选「USB 数据线」。看到「USB 已连接」后，在电脑端点「播放测试音」，或直接播放音乐。用手机或平板的**媒体音量**调节响度。

点击 Windows 窗口的 **×** 会收起到时钟旁的通知区域，音频继续发送。单击线声图标可以打开窗口，右键选择「退出线声」才会结束程序。图标可能位于 **∧** 展开区。

## 使用 Wi-Fi

让两台设备连接到可以互相访问的同一局域网。在电脑端打开「允许 Wi-Fi 连接」，在移动端选择「Wi-Fi」，填入电脑显示的 IPv4 地址和六位连接码，然后点「开始接收」。Windows 防火墙如有提示，请在自己信任的专用网络放行。无线传输使用 UDP 47361，音频没有加密，适合家庭等可信局域网。

## 没有声音时

| 看到或听到什么 | 可以怎么检查 |
| --- | --- |
| 安卓一直显示「等待 USB」 | 确认数据线可以传文件，平板已解锁并允许 USB 调试。在装有 Platform-Tools 的电脑上运行 `adb devices -l`。若显示 `unauthorized`，在平板上确认授权。若 Windows 已识别平板而列表仍为空，可以重新插线。单独使用 ADB 时也可运行 `adb kill-server`、`adb start-server` 重新检测，这会断开电脑上其他 ADB 调试会话。 |
| iPhone / iPad 一直显示「等待 USB」 | 解锁设备，确认 Windows 的 Apple 设备应用或 iTunes 能识别它，再打开移动端线声并选择 USB。 |
| 已连接，但听不到音乐 | 先点电脑端「播放测试音」。确认电脑播放器使用 Windows 的默认输出设备，再检查移动端媒体音量，以及声音是否被送往蓝牙耳机。 |
| Wi-Fi 无法连接 | 核对当前连接码和电脑局域网地址。访客网络的设备隔离、VPN 路由或防火墙都可能影响互访。 |
| 偶尔听到断续 | 连续播放同一段音乐时观察「缓冲不足」是否持续增长。播放队列显示当前排队时长，停播后可能降到 0 ms。 |

Windows 端会跟随系统默认输出设备切换。USB 已在 iPhone 和小米平板 5 Pro 上实际播放过电脑音频。iPadOS 包含在同一个通用 IPA 中，尚待 iPad 真机验证。

## 音频格式与延迟

电脑端用 WASAPI 回环采集默认播放设备，以 48 kHz、16 位、双声道 PCM 发送。每包 240 帧，即 5 ms。USB 通过 ADB 或 Apple USB 通道连接移动端本地 TCP 47360，Wi-Fi 使用 UDP 单播。初始目标队列为 USB 10 ms、Wi-Fi 20 ms，接收端会根据设备回调大小和缓冲不足情况调整。端到端听感延迟还包括电脑采集、传输及移动设备的硬件播放时间。

## 从源码构建

**Windows** 需要 CMake 和支持 C++17 的 Windows 工具链，例如 x64 MinGW-w64。以下命令在仓库根目录执行。

```sh
cmake -S . -B build/windows -DCMAKE_BUILD_TYPE=Release
cmake --build build/windows --config Release
ctest --test-dir build/windows -C Release --output-on-failure
```

**Android** 使用 JDK 17、Gradle 8.10.2、Android SDK 35、NDK 27.2.12479018 和 CMake 3.22.1。运行 `gradle -p android :app:assembleDebug`，生成的 APK 位于 `android/app/build/outputs/apk/debug/`。自行构建的 APK 使用构建者的调试签名。[Android 构建工作流](.github/workflows/android.yml)

**iOS / iPadOS** 在装有 Xcode 及 iPhoneOS SDK 的 Mac 上运行 `bash ios/build.sh`，未签名 IPA 位于 `build/ios/WireTone.ipa`。[iOS 构建工作流](.github/workflows/ios.yml)

`windows/` 包含发送端，`android/` 和 `ios/` 包含原生接收界面与音频输出。`common/` 和 `mobile/` 包含音频分包、缓冲与连接逻辑。

## 反馈与许可

如遇到兼容性问题，欢迎在 [Issues](https://github.com/emt-faze/WireTone/issues) 中附上设备型号、系统版本、USB 或 Wi-Fi 连接方式、界面显示的状态，以及播放测试音的结果。

WireTone 采用 [MIT 许可证](LICENSE)。苹果 USB 消息封装参考了 Sidespeaker v2.0.0，相关版权声明随项目保留。[Sidespeaker 许可证](licenses/Sidespeaker-MIT.txt)
