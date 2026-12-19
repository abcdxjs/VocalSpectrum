# 安卓移植：前提环境准备

这份是**给人看的准备清单**——已经下载了什么、还差什么、装的时候按什么顺序。
给接手写安卓代码的 Agent 看的是另一份：`docs/android-handoff.md`。

日期：2026-12-10（2026-12-20 已装好，见下）。机器：Windows 10 Pro 22H2，`D:` 剩余约 12 GB。

---

## 零、本机已装好的位置（2026-12-20）

七个 zip 已全部解压安装到 `D:\Program Files\Andriod\`（目录名仍是手打的 `Andriod`），SDK 布局如下：

```
D:\Program Files\Andriod\
  jdk-17.0.21.1+2\               Temurin JDK 17（java -version → 17.0.21.1）
  sdk\
    cmdline-tools\latest\        sdkmanager 24.0 / android.exe / avdmanager
    platform-tools\              adb 37.0.3
    platforms\android-35\        android.jar
    build-tools\35.0.0\          aapt2 等
    ndk\28.1.13356709\           clang 19.0.0（Android r28b）
    cmake\3.22.1\                cmake 3.22.1
    licenses\                    android-sdk-license / android-sdk-preview-license（已接受）
```

构建前要设的环境变量（2026-12-20 已写入**系统环境变量**，机器级；`Path` 里这三项排在最前，排在旧 JRE 8 前面）：

```
ANDROID_HOME=D:\Program Files\Andriod\sdk
JAVA_HOME=D:\Program Files\Andriod\jdk-17.0.21.1+2
GRADLE_USER_HOME=D:\Program Files\Andriod\gradle-home
PATH 前置 %JAVA_HOME%\bin、%ANDROID_HOME%\platform-tools、%ANDROID_HOME%\cmdline-tools\latest\bin
```

Gradle 9.5.1 的发行包（`all`，240 MB，SHA-256 `c72fb999…`）放在 `D:\gradle-dist\gradle-9.5.1-all.zip`。
`GRADLE_USER_HOME` 指向 `D:\Program Files\Andriod\gradle-home`，是因为 `C:` 只剩 6 GB 多；第一次
`assembleDebug` 后那里约 1.1 GB（Gradle 解压 + AGP 依赖缓存）。工程里 wrapper 的 `distributionUrl`
可以直接指 `file\:///D:/gradle-dist/gradle-9.5.1-all.zip`，免得再下 240 MB。

**整包 APK 构建已实测通过**（2026-12-20，临时工程 `%TEMP%\android_gradle_test`）：AGP 8.13.2、
compileSdk 35、ndk 28.1.13356709、cmake 3.22.1、arm64-v8a、c++_static，一个 Java Activity 加
一个 JNI 原生库（`System.loadLibrary("smoke_jni")` + `nativeHello()`）。`gradlew assembleDebug`
1 分 31 秒 BUILD SUCCESSFUL，产物 `app-debug.apk`（26.7 KB），里面 `lib/arm64-v8a/libsmoke_jni.so`
是 ELF64/AArch64 DYN 并导出 `Java_com_example_smoke_MainActivity_nativeHello`。下载只走了直连
（google()、mavenCentral() 都通，没有用代理）。

注意两点：

- **sdkmanager / android.exe 不要带 `HTTPS_PROXY` 跑**：本会话的代理会让它报 `CONNECT proxy failed: 407`。
  清掉 `HTTP_PROXY`/`HTTPS_PROXY`/`ALL_PROXY` 直连即可（`dl.google.com` 在本机直连能通）。
- cmdline-tools 24.0 的 `sdkmanager --licenses` 已废弃（提示 "no longer needed"），但 Gradle 仍靠
  `sdk\licenses\` 里的哈希判断许可已被接受。里面写的是 `License.getLicenseHash()` 对许可正文算的
  SHA-1（UTF-8），即 `efa68a6b…`（android-sdk-license）和 `e0f3013d…`（android-sdk-preview-license）。

---

## 一、已经下载到本地的东西

全部在 `D:\VocalSpectrum\Andriod\`（目录名是手打的 `Andriod`，改名成 `Android` 随时都行，
`.gitignore` 两种拼写都拦了，不会被提交进仓库）。

**只下载，没有安装、没有解压。**

| 文件 | 大小 | 对应 SDK 包 | SHA-1 / SHA-256 |
|---|---|---|---|
| `android-ndk-r28b-windows.zip` | 748 MB | `ndk;28.1.13356709` | sha1 `c7d82072807fcabbd6ee356476761d8729307185` |
| `commandlinetools-win-17093898_latest.zip` | 148 MB | `cmdline-tools;24.0` | sha1 `967ec3b35648fec8bb5720e2745b04073767a1ce` |
| `OpenJDK17U-jdk_x64_windows_hotspot_17.0.21.1_2.zip` | 191 MB | Temurin JDK 17.0.21+2 | sha256 `eafba0944f777abdc74d5aad16049c9b5a1275b6ce99e2939ba9f7f3e6f08c87` |
| `platform-35_r02.zip` | 64 MB | `platforms;android-35` | sha1 `0bb560a90a7a2cbd0dd8348224d518b638fe7949` |
| `build-tools_r35_windows.zip` | 60 MB | `build-tools;35.0.0` | sha1 `af059bb67cf7786f45ee0db85e2d24985df1b4b6` |
| `cmake-3.22.1-windows.zip` | 16 MB | `cmake;3.22.1` | sha1 `292778f32a7d5183e1c49c7897b870653f2d2c1b` |
| `platform-tools_r37.0.3-win.zip` | 8 MB | `platform-tools`（adb） | sha1 `7fea85bc18d0480bc81d3603952d666f49496e5a` |

合计约 1.19 GB。校验值来自 Google 自己的仓库索引（前六个）和 GitHub 公布的 asset digest（JDK），
不是抄来的——`fetch.log` 里每条都打印了"实算 == 期望"。

辅助文件：`repository2-3.xml`（Google 官方索引，445 KB）、`urls.txt`（包名→文件名→大小→sha1）、
`fetch.sh` / `fetch.log`（下载脚本与日志）。以后要核对或重下，照 `urls.txt` 拼
`https://dl.google.com/android/repository/<文件名>` 即可。

### 版本号是从哪来的

不是猜的。JUCE 自带的安卓工程模板 `JUCE/extras/AudioPerformanceTest/Builds/Android/` 里写死了：

```
AGP 8.13.2 · Gradle 9.5.1 · ndkVersion 28.1.13356709 · compileSdk 35 · targetSdk 35 · minSdk 24
cmake version 3.22.1 · ANDROID_STL=c++_static · C++17 · abiFilters 含 arm64-v8a
```

我们只要 **arm64-v8a**（64 位真机），其余照抄。

⚠️ 那份模板在 `JUCE/extras/*` 下，而仓库的 `.gitignore` 只保留了 `JUCE/extras/Build`——所以
**GitHub 上 clone 不到它，只有本机这份有**。要么自己写一份 `Builds/Android/`，要么给某个模板目录加白名单。

---

## 二、装的时候按这个顺序

1. **JDK 17** 解压到固定位置，例如 `D:\Android\jdk-17.0.21+2`。
   本机现在只有 **JRE 1.8**（`C:\Program Files\Java\jre1.8.0_471`），cmdline-tools 24.0 的 sdkmanager
   用 Java 8 跑会直接 `UnsupportedClassVersionError`，所以这步必须在 sdkmanager 之前。
2. **cmdline-tools** 解压成 `D:\Android\sdk\cmdline-tools\latest\`（注意层级：zip 里是 `cmdline-tools\`，
   要挪到 `latest` 下面，否则 sdkmanager 认不出布局）。
3. **SDK 组件**用 sdkmanager 装（它会自动解压 + 写 metadata，比手工摆放省心）：

   ```bat
   set JAVA_HOME=D:\Android\jdk-17.0.21+2
   sdkmanager --sdk_root=D:\Android\sdk --install "platform-tools" "platforms;android-35" ^
              "build-tools;35.0.0" "cmake;3.22.1" "ndk;28.1.13356709"
   ```

   网络不通时加 `--proxy=http --proxy_host=127.0.0.1 --proxy_port=17890`。
   想离线装：把上面那些 zip 直接解压到 `sdk\` 对应目录（`ndk/28.1.13356709/`、
   `cmake/3.22.1/`、`platforms/android-35/`、`build-tools/35.0.0/`、`platform-tools/`），
   但 sdkmanager 之后可能想"补装"，联网时装更省事。
4. **Android Studio**（可选，只想要 IDE 的话）：注意它默认把 SDK 装到 `C:\Users\<你>\AppData\Local\Android\Sdk`，
   而 `C:` 只剩约 7 GB —— 装的时候手动指到 `D:\Android\sdk`。
5. **Gradle / AGP 不用管**：JUCE 模板里带 `gradlew`，第一次构建自己下 Gradle 9.5.1。

### 磁盘预算

NDK 解压后约 3.5 GB，SDK 全套 + Gradle 缓存再 2–3 GB。`D:` 现在 13 GB 可用，够，但别在 `D:` 再堆
几份构建目录。安卓的构建目录用 `build-android/`（已加进 `.gitignore`），**不要复用 `build/`**——
两套工具链的缓存互相污染。

---

## 三、测试设备：必须真机

- **模拟器不能用来验音频。** 它的麦克风走宿主声卡虚拟化，延迟、可用采样率、通道数都和真机不同。我们在
  Windows 上刚踩过"共享模式 WASAPI 只给混音格式、请求 44100 被静默改成 48000"这类坑，模拟器只会给出一套
  假答案，把人也带偏。
- 模拟器只适合先跑通 UI 布局、文件读写、权限弹窗。
- 真机要求：Android 12+（本来就强制 arm64），开 USB 调试，`adb devices` 能看到即可。
  低延迟录音要看机型，`AAudio` 的 `LOW_LATENCY` 模式在部分中低端机上会退回共享模式。

---

## 四、装完怎么自检

```bat
adb version
adb devices
D:\Android\sdk\ndk\28.1.13356709\toolchains\llvm\prebuilt\windows-x86_64\bin\clang++ --version
D:\Android\sdk\cmake\3.22.1\bin\cmake.exe --version
```

再确认 JUCE 确实支持安卓（不用另外下载库）：

- `JUCE/modules/juce_audio_devices/native/juce_Audio_android.cpp`、`juce_Oboe_android.cpp`、
  `juce_OpenSL_android.cpp` —— 音频后端在
- `JUCE/modules/juce_gui_basics/native/juce_Windowing_android.cpp`、
  `juce_FileChooser_android.cpp` —— 窗口与文件选择器在
- `JUCE/extras/Build/CMake/JUCEUtils.cmake:2260` 的 `juce_add_gui_app`：遇到
  `CMAKE_SYSTEM_NAME=Android` 时把目标建成 **SHARED（.so）**，所以现有的 `CMakeLists.txt` 大体照用
