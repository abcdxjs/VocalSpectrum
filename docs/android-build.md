# 安卓版：怎么编、怎么跑

环境安装见 `docs/android-setup.md`。本文记录安卓版当前的构建方式、模拟器用法与踩过的坑；实现位于
`Source/Android` 与 `Builds/Android`。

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
8. **`build-apk.bat` 的 for 块**：`%BUILD_DIR%` 在 `for (...) do (...)` 里是解析期展开，会变成空串，
   CMake 就把产物建到仓库根目录。已改成 `for` 里 `call :build_abi %%A` 子程序写法；如果又见到根目录出现
   `CMakeCache.txt` / `juce_jni_artefacts`，就是这里又坏了。
9. **文件选择器把 ogg/opus/m4a/aac/wma 显示为灰色不可选**：JUCE 的安卓 FileChooser 把扩展名转 MIME 时查
   `juce_common_MimeTypes.cpp` 的表，里面没有这些扩展名，转不出 MIME 就被 DocumentsUI 过滤掉。安卓版在
   `MainComponent` 构造时用 `juce::FileChooser::registerCustomMimeTypeForFileExtension` 补注册；
   `.aac` 在安卓 MediaStore 里的 MIME 是 `audio/aac-adts`（不是 `audio/aac`）。
10. **红米等系统选择"音乐/音频"返回的不是文档 URI**：`content://media/external/audio/media/…` 这种 MediaStore
    URI 会让 `AndroidDocument::fromDocument` 返回空，之前直接 `return` 导致"点了没反应也没报错"。现在文档流
   打不开或不是文档 URI 时，退回 `url.getFileName()`（ContentResolver 查 `_display_name`）+ `juce::WebInputStream`
   （对 `content://` 走 `ContentResolver.openInputStream`）流式拷进缓存；任何失败都会弹 "打开失败"。
11. **安卓解码范围**：wav/aiff/flac/mp3/ogg(vorbis/opus) 用 JUCE 内置；m4a/aac/mp4 用系统 `MediaCodec`
   （NDK `libmediandk`，`AnalysisEngine.cpp` 的 `decodeWithAndroidMediaCodec`），不需要下载额外库。它用
   `AMediaExtractor_setDataSourceFd`（纯路径传给 `setDataSource` 会返回 UNSUPPORTED），把解码结果写成
   与桌面 Media Foundation 相同的缓存 float wav；默认输出 16-bit PCM，`pcm-encoding` 为 4 时按 float 读。
   wma/wv/ape 等安卓没有系统解码器，会弹出"解不开这个文件 + 原因"的提示。
12. **安卓录音**：启动时音频设备只开输出（`initialiseDevices(0, 2)`），避免未授权就碰麦克风；点"文件 →
   新建录音"（`engine.createNewRecording()`）后录音键才启用，第一次按录音用
   `juce::RuntimePermissions::request(RuntimePermissions::recordAudio)` 要权限，授权后
   `engine.enableInputDevice()` 以 (2,2) 重开设备再 `startLive()`。模拟器里麦克风输入常是静音，录出来几乎全黑
   属正常；保存的 wav 是 44.1k 单声道 24-bit（默认 takeChannels=1），文件大小可反推时长。
13. **安卓保存**："保存文件"先让引擎写进缓存 `vs-save.wav`，再用 `FileChooser(saveMode)` 的
   `ACTION_CREATE_DOCUMENT` 让用户选位置；返回的 content URI 是文档 URI，用
   `AndroidDocument::fromDocument(url).createOutputStream()` 把缓存拷过去。文件菜单用
   `juce::PopupMenu::showMenuAsync(...withTargetComponent(&fileButton))`，在安卓上正常弹出，uiautomator 也能把
   菜单项当 View 读出 content-desc 和 bounds，方便自动点。右侧瞬时图默认是竖向（桌面 Windows 样式，
   `InstantSpectrumView::horizontal=false`）。
14. **安卓设置面板与音量条**：`SettingsPanel` 是主界面上的覆盖层，只有"频率标尺"和"界面"两组；确定时写
   `getAppSettings()` 并保存 `frequencyScale.* / layout.spectrumPanePercent / layout.spectrumHorizontal /
   display.pitchLine* / language`（亮度、contrastDb 与桌面一样不落 ini）。语言选完下次启动生效
   （`Language.cpp` 安卓分支先读 `language`，没写才跟系统语言）。瞬时图左侧 dB 条宽 30 dp，单指按住上下拖通过
   `dbTopChanged` 改 `colorMap.brightnessDb`（限制 -40..0），总 dB 范围由 contrastDb 决定保持不变；
   改颜色后要调 `LongTermView::refreshColours()` 作废列图缓存，否则左图仍是旧颜色。
15. **多线程分析**：离线长时 pass 的列按 `analysisThreadLimit` 分给多个 `std::thread` 并行
   （`runSplitFilePass`，每块至少 `minSecondsPerChunk = 20 s`，所以 40 s 以内的文件走串行）；线程数默认
   逻辑核数的一半，上限为核数。Android 设置面板未放这项，可改 `settings.ini` 的
   `performance.analysisThreadLimit`。
16. **设置页 Hz 精度**：频段上下限内部可能是小数（131 降八度 = 65.5 Hz），界面只显示取整后的数字。
   点确定时只能把用户真改过的 Hz 输入框解析回设置（`shownLowHz`/`shownHighHz` 对比），否则会把 65.5
   回写成 66，再升八度变成 132 而不是 131。
17. **加载中的状态条**：`refreshStatus()` 必须先判 `isLoadingFile()` 再判"没有文件"，否则加载大文件期间
   状态条会显示"未打开文件"；进度还需在 `MainComponent::timerCallback` 里随加载刷新。打开新文档时
   `LongTermView::fitWindowToDocument()` 连 `renderCache`/版本号一起清，避免旧文件的列图缓存残留。
18. **保存格式**：安卓"保存文件"先弹 WAV/FLAC/M4A 选择；WAV/FLAC 由 `writeRecording` 走 JUCE 自带编码器
   （FLAC 24-bit 内置，无需库），M4A 由 `encodeWithAndroidMediaCodec` 用系统 MediaCodec 编 AAC-LC
   （`audio/mp4a-latm`，profile=2）+ NDK `AMediaMuxer` 封 MP4，也无需新库；模拟器录 4 秒保存后用
   ffprobe 验证 flac=44100/mono/4.26s、m4a=AAC/44100/mono/4.25s。
19. **APE 支持**：官方 Monkey's Audio SDK 13.72（BSD-3，用户放在仓库根 `Monkey's Audio_1372_SDK/`，
   源码已拷进 `ThirdParty/MACLib/Source/{MACLib,Shared}`，License 在 `ThirdParty/MACLib/License.txt`）
   在 Android CMake 里编成静态库 `maclib` 链进 `juce_jni`；`MacApeFormat.cpp` 的安卓分支直接调
   `CreateIAPEDecompress`/`GetData`/`Seek`（不经过 Media3/ExoPlayer，也不用 Windows DLL）。Windows 仍走
   `MACDll64.dll`。Android 系统 MIME 表把 `.ape` 报成 `application/octet-stream`，所以
   `registerAndroidMimeTypes()` 给 ape 额外注册了 `application/octet-stream` 让 DocumentsUI 可选，
   `openUrl` 再按扩展名白名单挡回其他 octet-stream 文件。模拟器实测 `[Joanie Madden] Bantry Girls Lament.ape`
   能出长时图、音高线和右侧瞬时图，点选 seek 正常。
20. **安卓排版细节**：载入长文件时用 `LoadingOverlay`（主界面子组件，半透明遮罩压暗 + 居中圆角框 +
   标题/说明/进度条，挡住底下点击，覆盖在最上层）代替仅状态栏文字，进度随 `timerCallback` 刷新。
   右侧竖向 dB 条宽 22 dp（字号 8 刻度缩小），左侧频率 Hz 栏宽 32 dp（字号 10）。最左边新增紧凑
   `KeyboardView`（38 dp：20 dp 黑键宽 + 18 dp 音名白键面），按等宽白键条画，音名写在白键面上，
   黑键是缝上的小黑块；音高检测到的键标红，点琴键调用 `playReferencePitch` 响一声参考音。
21. **安卓导出截图与排版微调**：右上角"导出截图"打开 `ExportPanel`（导出范围 整个程序窗口/所选视图、
   三个视图复选、文件名、格式 PNG/JPG/BMP/WebP，与桌面 ExportWindow 对齐），导出时按 `display->scale`
   以原生分辨率快照所选面板/整窗，写缓存后走 SAF 保存。右侧 dB 条 22 dp、左侧 Hz 栏 27 dp（字号 9.5）；
   钢琴键盘宽 30 dp（17 黑键宽 + 13 白键面），整个键区底色必须铺白再画黑键，否则黑键左半边会显暗。
   右侧瞬时图左下角绘制 Windows 同款音高信息框（Pitch: / 音名+音分 / Hz / dB）。
22. **输入音源选择**：顶栏播放按钮右边有"录音输入源"下拉框，列表来自 Oboe 设备类型
   `getDeviceNames(true)`（系统默认、内置麦克风、带麦耳机、USB/蓝牙等），只在启动时枚举一次（Oboe 的
   `scanForDevices()` 保持空实现，插拔耳机后需重启才能看到新设备）。未获麦克风权限时引擎只开输出，
   `setInputDevice()` 只记住 `preferredInputDeviceType/Name`，等 `enableInputDevice()` 申请到权限重开
   (2,2) 后再应用该输入源；已开输入时直接 `setAudioDeviceSetup` 切换。`getInputDevices()` 在安卓上会
   过滤 telephony / remote submix / FM tuner / echo reference / BLE speaker 等虚拟源并按设备名去重
   （小米手机上内置麦克风会被 AudioManager 报成两条同名 device id；蓝牙 telephony 耳机保留）。
23. **界面菜单与关于面板**：顶栏在"文件"和"设置"之间放"界面"菜单，7 项与 Windows View 菜单一致
   （钢琴键盘 / 频率刻度 / 瞬时频谱面板 / 音量状态栏的显示勾选 + 适应整个文件 / 放大 / 缩小时间轴），
   开关写入 `layout.showKeys/showFrequencyScale/showIntensityScale/showSpectrum`。显示开关会改
   `LongTermView::setShowFrequencyScale` / `InstantSpectrumView::setShowIntensityScale` 的绘图区与
   dB 拖动手柄，并触发 `resized()`。最右边"关于"不调用 `AlertWindow` 独立弹窗——真机上独立模态
   窗口会导致无响应/卡死，改成主界面子组件 `AboutPanel`（半透明遮罩 + 居中圆角卡片 + 关闭按钮），
   与设置页、导出页同一思路。桌面版关于窗口则因 `AlertWindow` 先按文本长度平方根算窄列、再按自定义
   组件撑宽却不会重排文字，改成固定宽 `Label` 承载正文。
24. **导出面板紧凑化、蓝纱高亮与隐藏视图禁选**：`ExportPanel` 不再是整屏面板，而是主界面子组件上的
   居中卡片（约占屏幕四分之一面积，宽约 48%、高约 53%，上下限 340–420 × 192–210 dp），从上到下排成
   导出范围 → 选择视图（三项同一行，键盘占 38% 宽）→ 输出（文件名与格式同一行）→ 按钮；卡片外不画
   不透明底，只有卡片本身有底色和描边，不挡住主界面。勾选视图时由 `MainComponent` 的
   `exportTintOverlay`（与 Windows 相同的 `0.20, 0.45, 1.0, 0.30` 蓝色）覆盖对应面板：
   `ExportPanel::onSelectionChanged` 在勾选、切范围、显示/隐藏及刷新时上报，隐藏或导出时清空。
   "界面"菜单隐藏的键盘/短时图在打开导出时置灰且取消勾选，也不计入导出集合；
   两个版本都做了这层判定。`ExportLookAndFeel` 用 12 px 勾选格，英文长标签在半宽列里不被截断。
25. **release 签名**：`Builds/Android/app/build.gradle` 读取 `Builds/Android/keystore.properties`
   （`storeFile` / `storeType` / `storePassword` / `keyAlias` / `keyPassword`）配置
   `signingConfigs.release`；文件不存在时 release 仍产出 `app-release-unsigned.apk`，存在时产出
   `app-release.apk`。本机密钥库是 `Builds/Android/keystore/vocalspectrum-release.jks`
   （PKCS12，别名 `vocalspectrum`，RSA 2048，有效期 10000 天），密码在
   `Builds/Android/keystore.properties`；两者都被 `.gitignore` 排除，公开仓库只保留
   `keystore.properties.example` 模板。**务必把这两个文件备份到仓库外**；以后每个版本都要用同一
   keystore 签名，换钥匙会导致已安装用户无法覆盖升级、只能卸载重装。可用 SDK 的
   `apksigner verify --verbose` 检查产物是否已签名。
26. **文件标签与录音暂存**：顶栏原"未打开文件"位置改为 `AndroidFileTabStrip`（最多 3 个文档，含新建
   录音）；标签名按全角 2、半角 1 宽度单位累计不超过 10 截断（最多 5 个中文或 10 个英文字符）。每个
   SAF 打开的文档在 `vs-open/` 保留独立暂存副本（不再覆盖上一个），保存后的录音也复制一份缓存供切回。
   切换到文件标签或从文件菜单/拖入打开新文件时，共享引擎 `AnalysisEngine::stashRecordingSession()`
   把录音会话的采样、长时图列、光标、标记、可保存状态整体移入内存，录音标签保持；点回录音标签由
   `restoreStashedRecording()` 恢复。Android/Win `openWithReader` 与丢弃路径还会清理 `liveData`，
   避免丢弃录音后关掉文件时旧长时图残留。Windows 对应逻辑在 `MainContentComponent::switchToFileTab`
   /`MainWindow::prepareToOpenFile`。
