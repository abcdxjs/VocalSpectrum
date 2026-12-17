# 安卓移植交接文档（写给接手的 Agent）

你接到的是 **VocalSpectrum 的安卓（arm64）移植**。这份文档假定你从没参与过桌面版的开发，
所以把"为什么是这样"也写进来了。桌面版本身的说明在 `README.md` / `README_zh.md`，
环境准备在 `docs/android-setup.md`。

---

## 1. 这个项目是什么

用 C++ / JUCE 9 复刻 VoceVista（商业歌唱/语音分析软件）的核心功能，跑在 Windows 上。
桌面版已发布：https://github.com/abcdxjs/VocalSpectrum （tag `v1.0.0`）。

界面是四块：左侧钢琴键盘 + 中间长时频谱图（横时间、纵频率，上有音高线）+ 右侧瞬时频谱图 +
底部状态条/文件标签。核心能力：离线整份分析、实时麦克风采集、音高跟踪、区域标记与编辑、
带通滤波回放、录音保存（wav/flac/m4a）、图像导出。

**所有分析参数都是拿 VoceVista 对同一段音频的输出逐像素/逐频率量出来的**，不是随手设的默认值。
源码里的注释会写明每个数字是哪次测量决定的——改之前先读它。

## 2. 已经定下来的产品边界（不要重新讨论）

用户 2026-12-10 明确说过：

- **一切为"显示频谱图"服务**，繁杂设置全砍。
- **要能打开音频文件**（所以解码链路必须移植，不能只做录音）。
- **编辑功能基本不要**：剪切/粘贴/删除/裁剪/区域标记这些桌面版刚做的东西，安卓版不做。
- 手势就按 **单指拖时间、双指捏合缩放**。
- **内存不是问题**（"对现在的手机不是问题"），不要为省内存做淘汰策略。
- 简化后设置页可以整块删掉，参数**写死成常量**（用户一贯偏好：宁可固定参数，也不要为连锁自适应加功能）。

建议保留的分析档：桌面版有"演唱 / 说话"两套 profile，安卓直接用**演唱档的默认值写死**
（`Source/AppSettings.h` 里那组），别在手机上做选择器。

## 3. 代码分层：什么能原样搬，什么必须换

代码量（实测行数）：`Source/Analysis/` 1340 行、`Source/Engine/` 4067 行、`Source/UI/` 6231 行。

### 原样搬（零平台依赖，这是项目的价值所在）

`Source/Analysis/`：STFT 封装、行映射（RowMap，按 bin 小数位置插值）、音高检测（YIN + FFT 自相关 +
谐波偏好 + 整条轨迹的八度校正）、色标（256 项，从 VoceVista 的 Colormap Editor 截图逐格转录进
`VoceColourTable.h`）、`SpectrogramData`（列环形缓冲）、频率轴。

`Source/Engine/` 里"喂样本 → 出列 → 盖音高线"那条主干：`appendHistory` / `emitPendingColumns` /
`resetStreamCounters` / 离线 pass 的分块与并行。

### 必须替换（桌面版绑 Windows 的地方）

| 位置 | 现在 | 安卓怎么办 |
|---|---|---|
| `AnalysisEngine.cpp` 约 17 处 `MF*` 调用 | m4a/aac/wma 解码 + AAC 编码走 Media Foundation | 换 `AMediaExtractor` / `AMediaCodec`（NDK 自带 C API）。**这是最大一块工作** |
| `Source/Engine/MacApeFormat.cpp` | `juce::DynamicLibrary` 加载 exe 同级的 `MACDll64.dll`（Monkey's Audio，BSD-3） | 安卓没有该 DLL：要么砍掉 `.ape`，要么编 Monkey's Audio 的 C++ 源码 |
| `AnalysisEngine.cpp:88` `findFFmpeg()` | 在 PATH 里找 `ffmpeg.exe` 当后备解码器（wv/tta/mpc/tak/ofr/ofs…） | 安卓没有 PATH：砍掉，或随包带库（体积+许可另议） |
| `Source/UI/MainWindow.cpp` 的 `windows.h` / `shobjidl.h` / `wrl` | 原生保存对话框（`askForRecordingFile(HWND…)`）、"打开所在文件夹" | 用 JUCE 的 `juce_FileChooser_android.cpp`（SAF）；"打开文件夹"这种概念直接去掉 |
| `Source/AppSettings.cpp:157`、`Source/Language.cpp:27` | `settings.ini` 和 `i18n\` 都在 **exe 同级目录** | 安卓上 `currentExecutableFile` 指向 APK 内部且**不可写**：改到 app 私有目录；两份映射表建议用 `juce_add_binary_data` 打进包 |
| `Source/UI/UiScale.h` | `uiScaleFor = max(1, 客户区宽/1920)`，**只放大不缩小**，小窗口明确不支持 | 手机竖屏宽度远小于 1920，这套尺度逻辑对手机无效，需要按手机密度重写 |
| `Source/UI/MainWindow.cpp` 的 `MenuShortcut` 表 | 菜单栏 + 快捷键（Ctrl+O/S/W、裸 S/E/V、Del/Esc…） | 手机没键盘没菜单栏：整套删；右键菜单改长按，滚轮改捏合，tooltip 不存在 |
| 设备模型（`AudioDeviceManager`、设备下拉、录音采样率 44100/48000 二选一） | 桌面多设备语义 | 手机一般只有一个麦克风，这排 UI 删掉；采样率按设备实际能力定，见下面第 5 节的教训 |

### 构建

`CMakeLists.txt` 现有 `juce_add_gui_app(VocalSpectrum ...)`，它在安卓工具链下会自动建成 `.so`
（`JUCE/extras/Build/CMake/JUCEUtils.cmake:2260`）。需要新增：

- 按平台分支（安卓目标只编 Analysis + 平台中立的 Engine 部分）
- `Builds/Android/` 的 Gradle 壳（照 `JUCE/extras/AudioPerformanceTest/Builds/Android/` 抄，
  版本要求见 `docs/android-setup.md`；注意该模板被 `.gitignore` 排除在仓库外，本机才有）
- 构建目录用 `build-android/`，**不要复用 `build/`**

## 4. 建议的第一个里程碑

**先证明工具链和数值一致，别一上来做界面。**

1. 用 NDK 工具链把 `Source/Analysis/` 单独编成静态库，在设备上跑一段定长输入（440 Hz 谐波堆），
   把出的列与桌面版逐列对比——**必须逐字节一致**，否则说明浮点/NEON 路径有差异。
2. 再上 `AMediaExtractor` 解码一个 m4a，喂进同一条分析管线。
3. 最后才是那幅频谱图的触屏显示。

## 5. 桌面版踩过的坑，别在安卓上重踩

- **WASAPI 共享模式只给混音格式**：请求 44100 会被 `AudioDeviceManager` 静默改成 48000
  （`juce_AudioDeviceManager.cpp:913` 的 `findNearestValue`）。桌面版的解法是**不动设备，
  在分析线程把采集重采样到目标采样率**。安卓的 AAudio/OpenSL 有类似的"格式由系统定"问题，
  先量清楚再写规则，别假设能拿到想要的采样率。
- **`ChangeBroadcaster::sendChangeMessage()` 是排队合并的，不是同步派发**。自测多步 UI 状态时，
  步骤之间必须让消息循环转一圈，否则永远看不到中间态。
- **JUCE 9 的 API 变动**（没有 `MenuBar` 类、`PopupMenu::addItem` 不收 KeyPress、没有 `RadioButton`、
  `juce::String` 没有 `split()`、`FileOutputStream` 只追加不截断——写文件前要先删旧文件）。
  写 JUCE 相关代码前先在 `JUCE/` 那棵树里 grep 确认，别按旧版记忆写。
- **IIR 滤波器要每声道独立状态**：桌面版曾让左右声道共用同一份 biquad 历史，结果每块开头
  在一侧耳朵里跳一下（表现为"加了滤波器有杂音"）。
- **带通滤波多个带要并联求和且先合并重叠区间**，否则重叠处叠加削顶。

## 6. 工作方式（用户的规矩，必须遵守）

- **交互测试由用户本人做**。不要自己驱动 UI 去"验证功能正常"；交付时写清该测哪几步。
- **功能小步交付**：一次只做一个功能，改完立刻编译自测，别批量改。
- **量到根因就在同一轮修完**；调查只能靠猜时停下来讲清卡点，转做下一项。
- **菜单/按钮的可用状态要动态**，写死会被打回。
- 需要连锁自适应逻辑时，用户倾向**把参数固定死**而不是加功能。
- 删除文件的命令（沙箱和临时目录除外）先经用户确认。
- 网络不通时用系统代理 `127.0.0.1:17890`；git 不读 `HTTPS_PROXY`，要 `git -c http.proxy=...` 单次覆盖，
  **不要写进 git 配置**。
- MSVC 构建日志按 GBK 落盘，读之前先 `iconv -f GBK -t UTF-8`。
- 中文 Windows 下窄字符串里不要放中文，运行时字符串走 UTF-16。

## 7. 仓库现状与约定

- 仓库根 `D:\VocalSpectrum`，分支 `main`，`v1.0.0` 已发布（含桌面版成品 zip）。
- JUCE 9.0.5 **vendored 在 `JUCE/`**（不是 submodule），所以安卓不需要另外下库。
- 许可 **AGPL-3.0**（JUCE 9 模块是 AGPLv3 / 商业双许可，与之一致）。第三方：`ThirdParty/MACDll/`
  是 BSD-3，`LICENSE.txt` 随包。
- 移植建议在**新分支**上做：Windows 版现在要随时能出包，别在 `main` 上直接改 UI。
- 国际化：`i18n/zh.txt`、`i18n/en.txt` 以**中文原文为键**，`_u8` 字面量做查表；表是构建时
  `copy_directory` 复制到 exe 旁的，改完要重新构建才生效。
- 桌面版发布包会带一份 `settings.ini`（内容只有 `language=en`），分享中文版就改那一行。
