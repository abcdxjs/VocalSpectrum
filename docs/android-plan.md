# 安卓版移植计划

给接手写安卓版的 Agent 和用户看的行动清单。前置文档：`docs/android-handoff.md`（为什么这么划边界、
桌面版的坑）、`docs/android-setup.md`（环境已装好：JDK 17、SDK 35、NDK 28.1、CMake 3.22.1、
Gradle 9.5.1 + AGP 8.13.2 整包 APK 构建已实测通过）。

日期：2026-12-20。

---

## 1. 范围

**已定（用户拍过板，不再讨论）**

- 打开音频文件：**要**。
- 编辑：**不要**（剪切/复制/粘贴/删除/裁剪/区域标记/复制区域全砍）。
- 手势：**单指拖时间、双指捏合缩放**。
- 内存：**不是问题**，别做淘汰策略。
- 一切为显示频谱图服务；设置页整块删掉，参数**写死**（用桌面版"演唱"档默认值）。
- 单仓库、新分支 `android`、构建目录 `build-android/`（已进 `.gitignore`）。

**建议第一版带上、但用户还没明说（没意见就按此做）**

| 项 | 建议 | 理由 |
|---|---|---|
| 麦克风实时采集 + 实时长时图 | **要** | VoceVista 的核心之一，实时图就是频谱图 |
| 保存录音（wav / flac） | **要** | 录了不存没意义；m4a 编码先不做 |
| 播放文件 / 点图跳转 | **要** | 看谱不带耳朵没法用；引擎已有 transport |
| 瞬时频谱图（桌面右栏） | **要**，手机上做成底部窄条或可切换 | 已有 `SpectrumView` 逻辑可抄 |
| 界面语言 | 固定中文（或跟随系统），不做设置项 | 手机版没有设置页 |

**明确不做**：`.ape`（MACDll 是 Windows DLL）、ffmpeg 后备格式（wv/tta/mpc/tak…）、m4a/flac 的
导出以外的格式转换、钢琴键盘（`PianoTone`）、所有设置项、最近文件、文件标签条、单实例、快捷键。

---

## 2. 原样不动（价值所在，零平台依赖）

`Source/Analysis/` 全部 9 个文件，约 1340 行：

- `SpectrumProcessor.{h,cpp}`、`SpectrogramData.{h,cpp}`（列环形缓冲）
- `PitchDetector.{h,cpp}`（YIN + FFT 自相关 + 谐波偏好）
- `ColorMap.{h,cpp}`、`VoceColourTable.h`（从 VoceVista 逐格转录的 256 项色标）
- `FrequencyScale.{h,cpp}`（对数轴、音名）

只要编进安卓工程，一行不改。

---

## 3. 要改的旧文件

| 文件 | 现在 | 安卓上怎么办 |
|---|---|---|
| `CMakeLists.txt` | 只有桌面分支 | 加 `if(ANDROID)`：只编 Analysis + Engine 主体 + `Source/Android/`；桌面那套 `target_sources` 原样保留在 else 里。安卓 `juce_add_gui_app` 会自动建 `.so`（`JUCEUtils.cmake:2260`），构建参数照 JUCE 模板：`arm64-v8a`、`android-24`、`c++_static`、`c++17` |
| `Source/Main.cpp` | `JUCEApplication` + 单实例 + 命令行转交 | 单实例在安卓上被 JUCE 自己编掉（`JUCE_HANDLE_MULTIPLE_INSTANCES` 排除 Android），`Main.cpp` 可直接复用，只需把 `MainWindow` 换成安卓 `MainComponent`；或另写 `Source/Android/AndroidMain.cpp` 并从安卓 target 里去掉 `Main.cpp` |
| `Source/Engine/AnalysisEngine.{h,cpp}` | 约 3700 行，混着 Windows 专属代码 | 见下面"要拆的部分" |
| `Source/Engine/MacApeFormat.cpp` | 动态加载 `MACDll64.dll` | 安卓 target **不编** |
| `Source/Engine/PianoTone.cpp` | 钢琴键盘发参考音 | 键盘不做就不编（或留作播放音也没依赖） |
| `Source/AppSettings.{h,cpp}` | 读写 exe 旁的 `settings.ini` | 安卓上**不要文件**：`loadPersistedSettings()` 返回默认值（演唱档），`setSetting()` 写进内存或直接空操作。默认值本来就都在头文件里，不用另抄一份 |
| `Source/Language.{h,cpp}` | 从 exe 旁 `i18n\` 读映射表 | 固定语言的话不初始化（`_u8` 查不到就回退中文源文，天然安全）；要保留双语就用 `juce_add_binary_data` 把 `i18n/*.txt` 打进去，`mappingFile()` 改成从内存读 |
| `Source/UI/*` 全部（6231 行） | 桌面三面板 + 菜单栏 + 键盘 + 设置窗 + 导出 | 安卓 target **不编**，新写 `Source/Android/`（见下） |

### `AnalysisEngine.cpp` 里要拆的部分（都有 `JUCE_WINDOWS` 标记，13 处）

1. **Media Foundation**（约 17 处 `MF*` 调用：`decodeWithMediaFoundation`、`encodeWithMediaFoundation`）
   → 安卓写成同签名/同角色的 `decodeWithAndroidMediaCodec()`，用 NDK 的
   **`AMediaExtractor` + `AMediaCodec`**（约 200 行）：读音频轨 → 解码成 float → 写成已有的
   float wav 临时文件（桌面版 `decodeWithMediaFoundation` 干的就是这个，后面的 `openWithReader`
   管线完全复用）。这样 `loadFile`/离线分析/缓存全不用动。
   **写入**方面 m4a 编码第一版不做（只存 wav/flac，JUCE 自带）；要做再上 `AMediaMuxer`。
2. **ffmpeg 后备**（`findFFmpeg()` 在 88 行，`decodeWithFFmpeg`）→ 安卓不编。
3. **`MacApeFormat` 注册** → 安卓不编；`audioFileWildcard()` 里去掉 ape。
4. **`loadFile(const juce::File&)`**：安卓的 SAF 选文件返回的是 **URL**（`content://…`），不是
   `File`。JUCE 9 的 `FileChooser` 在手机上调 `getURLResult()`（不是 `getResult()`，见
   `juce_FileChooser.h:229`）。第一版最省事的接法：把 URL 对应的流
   （`AndroidDocument::fromDocument(url).createInputStream()`）**拷到 app 缓存目录成一个真实的
   `File`**，再调原来的 `loadFile(file)`；关闭文档时删缓存。以后要省这一步再改成流式 reader
   （`AudioFormatManager::createReaderFor(std::unique_ptr<InputStream>)` 已经有重载）。
5. **设备/采样率**：`canStartLive()` 的"文件采样率必须等于录音采样率"规则基于 WASAPI 只给混音
   格式那套；安卓（AAudio/OpenSL）要按实际设备能力重写。好消息是 `processLiveSamples()` 里采集
   重采样到 `takeRate()` 的机制与平台无关，可以直接用：设备给 48k、take 存 44.1k 也成立。
6. **`onActivityResult` / 权限**：录音要 `RECORD_AUDIO` 运行时权限（JUCE
   `RuntimePermissions::request`，实现在 `juce_core/native/juce_RuntimePermissions_android.cpp`）。
   打开文件走 SAF 不需要权限；读外部目录的旧路径全都不要。

---

## 4. 要写的新文件

```
Builds/Android/                        Gradle 壳（照 JUCE/extras/*/Builds/Android 模板改）
  settings.gradle, build.gradle, gradle.properties, gradlew, gradlew.bat, gradle/wrapper/
  app/build.gradle                      AGP 8.13.2、compileSdk 35、ndkVersion 28.1.13356709、
                                        cmake 3.22.1、abiFilters "arm64-v8a"、c++_static、
                                        sourceSets 指到 JUCE 的 Java（JuceActivity / JuceApp / Java）
  app/src/main/AndroidManifest.xml      JuceApp + JuceActivity，权限 RECORD_AUDIO
  app/src/main/res/values/…
  app/CMakeLists.txt                    包一层 add_subdirectory(../../../..)（或直接指根 CMakeLists）

Source/Android/                        安卓 UI（桌面 UI 全部不编）
  AndroidMain.cpp                       JUCEApplication，全屏 DocumentWindow，挂 MainComponent
  MainComponent.{h,cpp}                 顶栏（打开 / 录音 / 播放）+ 频谱图 + 状态（音高读数、电平）；
                                        文件与实时共用一个界面
  LongTermView.{h,cpp}                  频谱图画布：从 SpectrogramView 摘出 renderVisibleRegion、
                                        音高线、背景网格、时间轴、频率列；去掉标记/滤波器/选区
  SpectrumStrip.{h,cpp}（若做瞬时图）   从 SpectrumView 摘绘制
  TouchGestures 可并入 LongTermView

Source/Engine/AndroidMediaCodec.cpp     AMediaExtractor + AMediaCodec 解码 → float wav
```

### 两个安卓特有的技术点（已查 JUCE 源码，别按桌面经验写）

- **双指捏合不走 `mouseMagnify`**：JUCE 只在 Windows/macOS 上调 `handleMagnifyGesture`；
  安卓上每个手指是独立的鼠标源，`ComponentPeerView.java` 的 `onTouchEvent` 对
  `ACTION_POINTER_DOWN/UP/MOVE` 逐个 pointer 发 `mouseDown/mouseDrag/mouseUp`，事件的
  `e.source`（`MouseInputSource`）带 finger id。所以 `LongTermView` 自己记两个活动触点的
  `source index` 和位置：**1 个触点 → 拖动平移时间窗；2 个触点 → 两点距离比 = 缩放系数**（乘到
  `visibleSeconds`），松手复位。
- **`UiScale.h` 的 1920 基准不适用**：手机竖屏宽度约 360-430 dp，`uiScaleFor` 只放大不缩小。
  安卓 UI 不要用它，字号/边距按 dp（`Desktop::getDisplayScale` 或直接写固定 dp 值）。

---

## 5. 里程碑（每步可编译、可自测，不攒大改）

| 步 | 内容 | 验收 |
|---|---|---|
| **M0** | `android` 分支；CMake 加安卓分支；`Builds/Android` 壳；空画面的 `AndroidMain` 跑起来 | `adb install` 后真机/模拟器打开空窗口，不崩 |
| **M1** | `Source/Analysis/` 进安卓目标；在 app 启动时合成 440 Hz 谐波堆跑一遍分析，把每列 dB/音高的 checksum 打到 logcat；桌面用同一段代码算同一个值 | 两端 checksum 逐字节一致（证明 NEON/浮点路径没差异） |
| **M2** | SAF 选文件 → 拷缓存 → `loadFile` → `LongTermView` 画长时图 + 音高线 + 轴 + 播放头；单指平移、双指捏合 | 打开 `F#4 ta.flac`，与桌面同窗口截图肉眼/像素对照 |
| **M3** | `AndroidMediaCodec.cpp`：m4a/aac/mp4/wma 解码到 float wav，接进 `decodeWith…` 分派 | 打开一份 m4a，画面与 ffmpeg 预转的 wav 一致 |
| **M4** | 麦克风实时（权限申请、AAudio/OpenSL 采集、实时列、电平）、存 wav/flac | 真机录 5 秒看实时图；存出的文件 ffprobe 正常 |
| **M5** | 播放/跳转、瞬时频谱条、收尾（后台停录、屏幕常亮、返回键行为）、release 签名 APK | 真机完整走查一遍 |

---

## 6. 风险 / 已知坑

- **真机验证音频**：模拟器的麦克风走宿主虚拟化，采样率/延迟/通道都不可信；录音与 AAudio 必须在
  真机测（见 `android-setup.md` §三）。
- **Android 13+ 读媒体权限与 SAF**：走 SAF 不需要 `READ_MEDIA_AUDIO`；录音要 `RECORD_AUDIO`。
- **`ChangeBroadcaster::sendChangeMessage()` 是排队合并的**，自测多步 UI 要放消息循环走一轮。
- **JUCE 9 API 缺口**（无 `RadioButton`、`String` 无 `split()`、`FileOutputStream` 只追加等）见
  `docs/android-handoff.md` §5。
- **Gradle 依赖下载**：`google()` / `mavenCentral()` 在本机直连可通；`services.gradle.org` 会跳
  GitHub，若不通走系统代理 `127.0.0.1:17890`。本机已把 `GRADLE_USER_HOME` 指到
  `D:\Program Files\Andriod\gradle-home`，Gradle 9.5.1 包在 `D:\gradle-dist\`。
- **Windows 版不能被拖累**：所有改动都在 `if(ANDROID)` / `#if JUCE_ANDROID` 或新目录里，`main`
  上的桌面构建必须继续能出包。

## 7. 待用户拍板（不答复就按"建议"列执行）

1. 麦克风实时显示 + 录音保存：要做吗？（建议：要）
2. 播放文件 / 点图跳转：要做吗？（建议：要）
3. 瞬时频谱图：做不做？（建议：做，底部窄条或可切换）
4. 界面语言：固定中文 / 跟随系统 / 英文？（建议：固定中文，不做设置）
5. 录音保存位置：app 私有目录 / 系统"音乐"目录（MediaStore）？（建议：先私有目录 + 分享）
