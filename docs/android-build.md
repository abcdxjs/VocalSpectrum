# 安卓版：怎么编、怎么跑

环境安装见 `docs/android-setup.md`；本次改动（单文件长时图）在 `android` 分支上。

## 编译

一条命令（从零到 APK）：

```
Builds\Android\build-apk.bat
```

它做四件事，都在 `build-apk.bat` 里可查：

1. 在 VS2019 环境（`vcvars64.bat`）里调用 SDK 的 CMake 3.22.1 + Ninja，以 NDK 的
   `android.toolchain.cmake` 配置并编译 `CMakeLists.txt` 的 `ANDROID` 分支，ABI 分别为
   `arm64-v8a` 和 `x86_64`，产物是 `build-android*\juce_jni_artefacts\Release\libjuce_jni.so`。
   - **必须在 VS 环境里配置**：JUCE 交叉编译时会另起子 CMake 为宿主编 `juceaide`，那里没有
     NDK 工具链，CMake 会按 PATH 找编译器；如果不带 VS 环境，`msys64` 的 gcc/cc 会被拿去用，
     JUCE 直接报 "MinGW is not supported"。（2026-12-20 已把 msys64 的 mingw64 从用户 PATH 删掉。）
   - 必须传 `-DANDROID_WEAK_API_DEFS=ON`：JUCE 的安卓字体代码用 `__builtin_available(android 29)`
     守卫 API 29 的函数，NDK 默认严格模式会当编译错误。
   - `-DANDROID_ABI` 默认只编 `arm64-v8a`；模拟器是 x86_64 宿主机，所以要同时编 `x86_64`。
2. 用 NDK 的 `llvm-strip --strip-unneeded` 剥离（119 MB → 15 MB），拷到
   `Builds/Android/app/src/main/jniLibs/<abi>/libjuce_jni.so`（此目录在 `.gitignore`）。
   **库名必须是 `libjuce_jni.so`**：JUCE 的 `Java.java` 写死 `System.loadLibrary("juce_jni")`。
3. `Builds/Android/gradlew assembleDebug`：AGP 8.13.2 / compileSdk 35 / minSdk 24，Java 源集指向
   `JUCE/modules/.../javacore/{init,app}` 和 `javaopt/app`（提供 `JuceApp` / `JuceActivity` / `Java`），
   manifest 里的入口就是 `com.rmsl.juce.JuceActivity`。Gradle 壳只做打包，不调用 CMake。
4. 产物：`Builds/Android/app/build/outputs/apk/debug/app-debug.apk`（同时含两个 ABI）。

Gradle 包装器（`Builds/Android/gradlew`）现在指向本机 `file:///D:/gradle-dist/gradle-9.5.1-all.zip`；
推给别处用之前要改回官方 URL，或者确认那边也能连 `services.gradle.org`。

## 模拟器（已下载，待激活加速）

已用 `android sdk install` 装到 `D:\Program Files\Andriod\sdk`：

- `emulator` 37.3.10
- `system-images;android-35;default;x86_64`（精简 AOSP 镜像，不带 Google 应用）
- AVD `vs35` 建在 `D:\Program Files\Andriod\avd`（`ANDROID_AVD_HOME`），data 分区手工改成 2 GB

**本机没有可用的硬件虚拟化**：Windows 功能 `HypervisorPlatform`（WHPX）处于 Disabled（开启需重启），
`emulator -accel off` + `ANDROID_I_WANT_MY_TCG=yes` 的 TCG 软件模拟在本机卡住（qemu 进程 CPU 不动）。
两条可选路：

1. 以管理员身份运行 `D:\Program Files\Andriod\aehd\silent_install.bat`（Google 的 AEHD 2.2 驱动，
   已下载解压到此），装完 `emulator -accel-check` 应显示可用，再启动 AVD（无需重启）；
2. 或开启 Windows 的 HypervisorPlatform 功能并重启。

启动命令（加速装好后）：

```
set ANDROID_AVD_HOME=D:\Program Files\Andriod\avd
D:\Program Files\Andriod\sdk\emulator\emulator.exe -avd vs35 -no-window -no-audio -gpu swiftshader_indirect
adb install -r Builds\Android\app\build\outputs\apk\debug\app-debug.apk
adb shell am start -n com.vocalspectrum.android/com.rmsl.juce.JuceActivity
```

## 没有模拟器时的验证

`LongTermView` 是纯 JUCE 组件，可在 Windows 上用桌面探针直接渲染成 PNG：
`%TEMP%\vs_android_render_probe`（临时工程，未进仓库）。它把 `Source/Android/LongTermView.cpp`
与 `AnalysisEngine` 一起编译，加载真实音频、跑完离线分析、`createComponentSnapshot` 出图。
2026-12-20 实测 `F#4 ta.flac` 输出 360×700 的图，长时图/音符网格/HZ 列/时间轴/音高线/播放头均正常。

## 2026-12-20 上真机（模拟器）跑通时踩到的几件事

模拟器：AEHD 2.2 驱动装好后 `emulator -accel-check` 显示可用，AVD 用 `-no-window -gpu swiftshader_indirect`
一条命令后台跑，开机约 1 分钟。没有 AEHD 时 `-accel off`（TCG）会卡在启动（qemu 进程 CPU 不动），
`ANDROID_I_WANT_MY_TCG=yes` 也没用。

1. **`JuceActivity.appOnResume` 的 UnsatisfiedLinkError**：JUCE 的 `JuceActivity.java` 声明了
   `appOnResume` / `appNewIntent` 两个 native 方法，它们的 C++ 实现只在定义了
   `JUCE_PUSH_NOTIFICATIONS_ACTIVITY` 时才编译。必须像 Projucer 模板那样在安卓目标里同时定义
   `JUCE_PUSH_NOTIFICATIONS=1` 和 `JUCE_PUSH_NOTIFICATIONS_ACTIVITY="com/rmsl/juce/JuceActivity"`
   并链接 `juce::juce_gui_extra`（不然推模块里的 `juce_handleNotificationIntent` 也找不到）。
2. **窗口内容被压成 0×0、屏幕一片 Android 默认浅色**：`DocumentWindow` 里光 `setFullScreen(true)` 不够，
   JUCE 模板在它之后还有 `setVisible(true)`；另外照模板用 `setUsingNativeTitleBar(true)`，内容初始尺寸
   给一个小值（640×360）。`setContentOwned(comp, true)` 是"内容尺寸变则窗口跟着变"，内容被缩成 0
   时窗口就缩成 2×28，JUCE 视图只剩 6×77 像素。
3. **颜色 R/B 互换（蓝变红）**：JUCE 在 Android 上把 `PixelARGB` 的内存字节序定成 R,G,B,A
   （`juce_PixelFormats.h`：`indexR=0,indexB=2`），桌面是 B,G,R,A。`renderVisibleRegion` 里不能直接写
   `(a<<24)|(r<<16)|(g<<8)|b` 的 uint32，要经 `juce::PixelARGB (a, r, g, b)` 写（Android 版 LongTermView 已这样写；
   桌面版 SpectrogramView.cpp 仍是直接写 uint32，它在 Windows 上是对的）。
4. **状态栏/导航栏压住界面**：JUCE 9 在 Android 上强制 edge-to-edge。`Display::safeAreaInsets` 是
   在 `Displays::findDisplays` 里算好的逻辑像素值（本机模拟器横向：上 24 状态栏、左 49 挖孔、右 48 导航栏），
   `MainComponent::resized()` 直接把它从可用区域里裁掉即可，不用自己写 Activity。
5. **横屏**：`AndroidManifest.xml` 的 activity 加 `android:screenOrientation="landscape"`。
6. **Gradle wrapper**：`Builds/Android/gradle/wrapper/gradle-wrapper.properties` 目前指向本机
   `file:///D:/gradle-dist/gradle-9.5.1-all.zip`（zip 不在时包装器会重新下载，解压目录在
   `gradle-home/wrapper/dists/...` 也救不了）。推到别处之前改成官方 https URL 或确认那边能连
   `services.gradle.org`。
7. 模拟器屏幕物理 1080×2340、密度 2.75，横向逻辑分辨率 851×393；打开真实文件用的是
   `adb push "F#4 ta.flac" /sdcard/Download/` → 点"打开文件" → DocumentsUI（首次要拉出抽屉选
   Downloads）→ 点文件。
