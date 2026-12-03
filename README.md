# 线声 WireTone

把 Windows 默认输出设备的声音传到 Android、iPhone 或 iPad。手机打开原生接收端，默认等待 USB；Wi-Fi 可在电脑和手机上手动开启。两端都随当前媒体音量播放。

关闭 Windows 窗口后，线声会收起到任务栏通知区域，继续在后台传音。单击通知区域的线声图标或再次打开 WireTone.exe 可以恢复窗口。要停止发送，右键单击图标，选择「退出线声」。图标也可能在时钟旁的「∧」展开区里。

## 数据线

1. 在手机上安装并打开「线声」。安卓安装 WireTone.apk，苹果用 Sideloadly 将 WireTone.ipa 签名并装到已信任的设备。iOS / iPadOS 15 或更新版本、Android 8 或更新版本。
2. 安卓首次开启「开发者选项 → USB 调试」，连接时选择信任自己的电脑。苹果解锁后如有提示，选择「信任此电脑」。使用支持数据传输的线。
3. 打开 Windows 发送端 WireTone.exe，手机保持在「USB 数据线」。识别成功后，电脑端会显示正在接收的 USB 设备数量。点「播放测试音」或在电脑上播放一段视频。

Windows 通过已安装的 Apple 移动设备服务连接苹果设备。安卓使用 Google ADB，自动查找运行中的 ADB、发送端旁边的 platform-tools、Android SDK 和系统 PATH。如果电脑缺少 ADB，可运行 windows/setup-android.ps1 下载 Google 官方平台工具。运行中可拔线再插，手机端需要保持接收状态。

Windows 的「设置 → 系统 → 声音」决定发送哪个输出设备，线声窗口会显示正在采集的设备名称。连接或断开电脑耳机时，发送端收到默认输出变更通知就改为采集新设备，手机可保持 USB 连接。切换时的短暂停顿也受声卡和播放软件重新打开输出所需时间影响。

## Wi-Fi

电脑和手机接入可互访的局域网。在 Windows 打开「允许 Wi-Fi 连接」，在手机选择 Wi-Fi，输入电脑显示的 IPv4 地址和六位连接码，点「开始接收」。关闭电脑端的 Wi-Fi 开关会停止无线发送。有线功能一直可用。Wi-Fi 模式使用局域网 UDP 47361，连接码用于加入当前会话，音频未加密，适合私人局域网。

## 延迟

以 48 kHz、16 位、双声道 PCM 发送，每包 240 帧（5 ms）。USB 通过 ADB 或 Apple USB 通道连接手机的本地 TCP 47360，不需要手机热点。Wi-Fi 通过 UDP 单播。USB 的初始播放队列为 10 ms，Wi-Fi 为 20 ms。音频回调长度较大时会按设备实际回调长度启动。积压时丢弃过期音频，减少恢复后持续慢半拍的情况。手机界面的毫秒数是软件队列，测量声画总延迟还需真机和声学参考。

播放中遇到缓冲不足，接收端会平滑淡出、淡入，每次把重新开始播放的门槛增加 5 ms，最多增加 20 ms。音源停送约四分之一秒或重新连接后恢复初始门槛。如果听见断续，可在同一段音乐持续播放时观察手机上的「缓冲不足」次数是否增加。

## 构建

- Windows 使用 CMake 和 C++17 工具链，例如 Visual Studio 的 x64 开发者环境，或 MinGW-w64。执行以下命令。

      cmake -S . -B build/windows
      cmake --build build/windows --config Release
      ctest --test-dir build/windows -C Release --output-on-failure

- Android 使用 JDK 17、Gradle 8.10.2、Android SDK 35、NDK 27.2.12479018 和 CMake 3.22.1。在项目根目录运行 gradle -p android :app:assembleDebug 生成可侧载 APK。
- iOS 在装有 Xcode 和 iPhoneOS SDK 的 Mac 上运行 bash ios/build.sh，产物为 build/ios/WireTone.ipa。此 IPA 供 Sideloadly 使用个人开发签名。
- tests/host_smoke.cpp 用短暂的 1 kHz 测试音验证 Windows 系统播放、WASAPI 采集、Wi-Fi 配对和本机 UDP 收包。测试不保存系统录音。

苹果 USB 消息封装参考 Sidespeaker v2.0.0（MIT）。版权及许可见 licenses/Sidespeaker-MIT.txt。
