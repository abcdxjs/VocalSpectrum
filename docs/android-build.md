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
