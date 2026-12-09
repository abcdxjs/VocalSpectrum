# VocalSpectrum

一个面向 Windows 的人声分析工作台，用 C++ 和 [JUCE](https://juce.com) 9 写成。它复刻的是
[VoceVista](https://www.sygyt.com) 在歌唱与语音分析上的核心功能：带音高线的长时滚动频谱图、瞬时频谱
面板、可点击发声的钢琴键盘、区域标记、回放带通滤波器、录音，以及图像导出。

![VocalSpectrum 主界面](docs/VocalSpectrum.png)

*画面：左侧是钢琴键盘和它的 Hz 列，中间是带音高线的长时频谱图，右边是播放头那一帧的瞬时频谱。这里打开
的音频是一段四秒的歌唱泛音扫描，所以那些横线就是各个泛音，它们一起迈的台阶就是音高变化。*

VocalSpectrum 是独立项目，与 VoceVista 无隶属、无授权、也不来自它的源码或二进制——参照的是它的行为、
它公开的参数名称，以及用于测量的它的输出截图。VoceVista 由 Sygyt Software 制作：<https://www.sygyt.com>。

英文文档：[README.md](README.md)

---

## 目录

- [画面上有什么](#画面上有什么)
- [功能](#功能)
- [音频格式支持](#音频格式支持)
- [分析是怎么做的](#分析是怎么做的)
- [预设档：演唱 / 说话 / 自定义](#预设档演唱--说话--自定义)
- [设置页](#设置页)
- [快捷键](#快捷键)
- [配置文件](#配置文件)
- [语言](#语言)
- [从源码构建](#从源码构建)
- [仓库结构](#仓库结构)
- [改动如何验证](#改动如何验证)
- [第三方代码与授权](#第三方代码与授权)
- [开发说明](#开发说明)
- [已知不足](#已知不足)

---

## 画面上有什么

```
┌──────────────────────────────────────────────────────────────────────────────┐
│ 菜单栏：File Edit & Markers View Filters 设置 Settings Help                  │
├──────────────────────────────────────────────────────────────────────────────┤
│ 工具栏：⏮ ▶ ⏹ ⏺ ⏭ ⟲ | 麦克风增益 | 回放音量 | 输入设备 | 监听 | 亮度 | …    │
├───────┬──────────────────────────────────┬───────────────────────────────────┤
│ 钢琴  │ 长时频谱图                       │ 瞬时频谱图                        │
│ 键、  │ （横时间、纵频率，上有音高线与   │ （默认竖直：与键盘共用左侧频率轴； │
│ 音名  │   播放头）                       │   水平时是独立的一幅图）          │
│ + Hz  │                                  │                                   │
├───────┴──────────────────────────────────┴───────────────────────────────────┤
│ 状态条：音高读数、光标频率、分析进度、文件标签                                │
└──────────────────────────────────────────────────────────────────────────────┘
```

- **长时频谱图**（左侧大图）。每个分析步一列，dB 映射到色标，画在一层固定的音符网格背景上——图上
  没内容的地方就露出那层网格。窗口是 10 秒，时长不超过 5 秒的文档用 5 秒，播放时跟随播放头；
  拖动图下方的时间轴可平移，滚轮缩放。
- **音高线**画在这张图上：每一列的 f0 轨迹，颜色可选（默认白色），也可以关掉不画。
- **瞬时频谱图**（右侧）。播放头所在那一帧的"尖峰轮廓 + 渐变填充"，可竖直可水平，自带一条可拖动
  的 dB 轴。
- **钢琴键盘**（最左）。只给白键标音名；点击某键发该音，旁边的音名列逐个半音列出并给出频率。
- **文件标签**在左下角。可同时打开多个文件，各自保留自己的播放头和自己已经算完的分析。

## 功能

**分析**

- 长时滚动频谱图与瞬时频谱图，都由对文件的一次离线分析产出。
- 音高追踪用 YIN（de Cheveigné & Kawahara），相关函数经 FFT 自相关算出；再加一遍"偏好谐波基频"的
  判定，以及对整条已完成的轨迹做八度修正。
- 音名、相对最近半音的音分偏差、音乐会音高（A）可调。
- 沿用 VoceVista 的颜色表现：默认色标是照它的 Colormap Editor 逐像素量出来的 256 色表，另有
  sinebow / 灰度 / 热力三种，一条可拖的亮度把手，以及一个 dB 总跨度设置。

**回放与录音**

- 可打开任意多个文件，来回切标签不会重新分析。
- 走带：开头 / 播放 / 停止 / 录音 / 结尾 / 循环；循环在一段录音的末尾同样会回到开头。
- 从麦克风录进一个新文档，也可以在已有的那一段上续录；保存为 WAV、FLAC 或 AAC。
- 最多三个带通滤波器，**只作用于回放**，直接在频谱图上拖出来，每个可在"滤波器"菜单里单独开关；
  响应为 Butterworth（每个带用两个 Q 值）。
- 区域标记：在播放头处设起点与终点，把标记区间复制成一个新的音频文件并打开。
- 麦克风可监听；每个琴键都能发参考音。

**输出**

- 把各面板导出为图像——PNG、JPG、BMP 或 WebP——可以整窗，也可以正好是你勾选的那几个视图的外接矩形，
  按屏幕上的实际像素尺寸，不缩放，所以导出的图和你眼前看到的对得上。默认文件名带上播放头时刻。

**外围**

- 中英文界面可切换，所有文字都在纯文本映射表里。
- 用户改过的东西全部记在 exe 旁的一个 `settings.ini` 里，下次启动接着用。
- 单实例：从资源管理器或命令行打开文件，会交给已经在跑的那个进程。
- 音频文件可直接拖到窗口上打开。
- 适配高 DPI：边框和写死的像素尺寸随显示比例缩放。

## 音频格式支持

| 路径 | 扩展名 | 说明 |
|---|---|---|
| JUCE 内置解码器 | `wav` `aif` `aiff` `flac` `mp3` `ogg` `opus` | 编译进程序；Ogg 容器里的 Vorbis 与 Opus 都能读，`.mka` 里的 Opus 也可以。 |
| Windows Media Foundation | `m4a` `aac` `mp4` `wma` `wmv` `asf` | 系统自带，不额外装 DLL。 |
| Monkey's Audio 官方解码库 | `ape` | `ThirdParty/MACDll/MACDll64.dll`，运行时从 exe 所在目录加载，构建时自动拷过去。BSD-3，见 `ThirdParty/MACDll/LICENSE.txt`。 |
| 外部 `ffmpeg.exe`（可选） | `wv` `tta` `mpc` `tak` `ofr` `ofs` `la` `shn` `dsf` `dff` `mlp` `truehd`，以及任何内置解码器打不开的文件 | 经管道解码成临时 WAV。程序在 `PATH` 里找 `ffmpeg.exe`；找不到会明确告知，并说明哪些格式需要它。 |

## 分析是怎么做的

分析用到的一切都由设置页那几个数派生，并且沿用 VoceVista 的习惯：说的是"分辨率"（Hz），不是 FFT 点数。

| 设置 | 默认值 | 变成什么 |
|---|---|---|
| 声谱图分辨率 | 5.4 Hz/bin | FFT 点数 = `采样率 / 5.4` 就近取 2 的幂 → 44.1 kHz 下为 8192 |
| 频谱分辨率 | 1.3 Hz/bin | FFT 点数 → 44.1 kHz 下为 32768 |
| 每秒更新次数 | 12 | 瞬时频谱与音高帧之间的 hop |
| 音高检测窗口 | 43.1 Hz | → 1024 点（23.2 ms） |
| 检测频率范围 | 65 – 1400 Hz | f0 搜索上下限 |

同一段音频上跑两个时钟，故意解耦：

- **帧时钟**（每秒更新次数决定的 hop）产出音高读数和瞬时频谱；
- 长时图的**列时钟**把声谱图窗在一格平移里复用 8 次，所以它的列远比 12 列/秒密。

因此每一列取的是"不晚于自己时刻"的那条最新音高读数——轨迹最多比图晚一帧，绝不会跑到图前面去。

存下来的幅度行映射到显示行时用的是**行映射**，按 bin 轴上的小数位置插值：一个显示行占的是 bin 轴上
一段"不是整数个 bin"的区间，取这一段的**最大值时把区间两端的插值值也算进去**。这正是泛音线在低频粗、
高频细的那种 VoceVista 线形——不靠显示端做模糊。

一个文件算完的整趟结果按文件缓存，所以切标签不再重读音频。较长的文件把列分到多个工作线程（上限是
一项设置，默认为本机逻辑线程数的一半，每块至少 20 秒音频）；分块结果会和单线程串行走一遍的结果互相
校验，而且只有跑到结尾的那一趟才会进缓存。

## 预设档：演唱 / 说话 / 自定义

工具栏的预设下拉一次切换一整块设置：设置页从"频率标尺"到"瞬时频谱图显示方式"之间的全部内容。

- **演唱**就是程序自带的那块默认值。
- **说话**与它完全相同，只把频率范围换成 C2 – G8（A=440 时 65.4 – 6271.9 Hz）。
- **自定义**不是一个预设。下拉框显示的是"当前数值仍然符合哪一档"，一旦两档都不符合就显示自定义——
  所以它不会出现"写着演唱、数字却不是演唱"。点自定义会打开设置页，名字仍按当前数值显示。

语言、并行线程上限、启动时恢复上次文件这三项不在块内：它们说的是这个程序本身，而不是怎么读一个人声。

## 设置页

从菜单栏的 **设置 Settings** 打开。在点 **应用** 或 **确定** 之前什么都不生效，因为换频率范围要重跑
一遍文件，不能每敲一个字就来一趟。

| 分组 | 条目 |
|---|---|
| 频率标尺 | 上下限（音名列表 + Hz 输入，双向联动）、整体升降八度、记谱法（科学记法 / 赫尔姆霍兹） |
| 分析 | 声谱图分辨率、频谱分辨率、每秒更新次数、音高检测窗口、检测频率范围 |
| 界面 | 瞬时频谱宽度（占窗口百分比）、色标覆盖的 dB 总范围、音高线开关与颜色、瞬时频谱图显示方式（水平 / 垂直）、语言 |
| 其它设置 | 长时分析可用线程数（上限是本机实际线程数）、程序启动时打开上一次未关闭的音频文件 |

**全部设为默认** 只是把页面填成出厂值，并不提交；**取消** 会把页面上填的东西丢掉。

音高线的颜色用的是 Windows 系统调色板。语言和启动恢复这两项说的是"下一次运行"：提交时写入，但下次
启动才读。

## 快捷键

| 按键 | 动作 |
|---|---|
| `Ctrl+O` | 打开音频文件 |
| `Ctrl+N` | 新建录音文件 |
| `Ctrl+S` | 保存当前文档——写回它自己那个文件；从没写出过的录音才问名字 |
| `Ctrl+Shift+S` | 把当前音频另存为 |
| `Ctrl+I` | 导出频谱图 |
| `Ctrl+W` | 关闭当前文件 |
| `Ctrl+Alt+W` | 关闭全部文件 |
| `Ctrl+X` / `Ctrl+C` / `Ctrl+V` | 剪切 / 复制 / 粘贴所选区域 |
| `Ctrl+A` | 全选（整个音频文件） |
| `Ctrl+Q` | 裁剪：只保留所选区域 |
| `Delete` | 删除所选区域 |
| `Ctrl+Delete` | 删除全部 |
| `S` / `E` | 在播放头放区域开始 / 结束标记 |
| `V` | 选择可视区域 |
| `Esc` | 清除标记 |
| `Home` | 回到开头 |
| `End` | 跳到结尾 |
| `Space` | 播放 / 停止（录音中也用于停止） |
| `Ctrl+R` | 麦克风录音 |

每一条都是某个菜单项或工具栏按钮自己的动作，走的也是同一个响应——保护未保存录音的那道询问包括在
内；菜单项当时是否可用，快捷键就同样受它约束，所以灰掉的项不会被快捷键绕过去。`Ctrl+S` 与裸 `S`
是两个不同的按键（修饰键必须完全一致），标记键才敢用不带修饰的字母。走带键对应工具栏按钮，不在菜单
里，只在按钮的悬停提示中写明；录音是 `Ctrl+R` 而不是 `Ctrl+空格`，因为中文输入法会把后者吞掉，程序
根本收不到。

## 配置文件

`settings.ini` 放在 exe 旁边，只记录改过的项；没出现的键保持内置默认值。解析不出来的值不会去夹到
"勉强能用"，而是由设置页同一套范围检查直接退回默认。

```
language=zh
lastOpenFolder=…
recentFiles=路径|路径|…                   （最多 20 条，新的在前）
session.openFiles=…  session.openCursors=…  session.activeFile=…
session.restoreOnStart=0|1
frequencyScale.lowHz=…  frequencyScale.highHz=…  frequencyScale.notation=scientific|helmholtz|…
analyzer.spectrogramResolutionHz=…  analyzer.spectrumResolutionHz=…  analyzer.updatesPerSecond=…
analyzer.pitchWindowResolutionHz=…  analyzer.pitchMinHz=…  analyzer.pitchMaxHz=…
layout.spectrumPanePercent=35  layout.spectrumHorizontal=0|1
performance.analysisThreadLimit=…
display.colourMap=1..3  display.viewMode=1|2
display.pitchLineVisible=0|1  display.pitchLineColour=RRGGBB
transport.loopPlayback=0|1
export.scopeWholeWindow=0|1  export.views=1,2,3  export.revealFolder=0|1
```

## 语言

`i18n/zh.txt` 与 `i18n/en.txt` 是纯文本的 `"<原文>" = "<译文>"` 表，构建时复制到 exe 旁。所有字符串的
原文取中文写法，所以漏了某条键时界面显示的是中文，而不是一串键名。调用处用 `_u8` 字面量后缀标记，
它既按 UTF-8 读入、又拿这段文字去当前语言的表里查。

只改文字不需要重新编译——文件是启动时读的。改**语言**需要重启，因为映射表在第一个窗口建立之前就装好
了；设置页在语言那一行下面写明了这件事。

## 从源码构建

环境要求：

- Windows 10 或更新（程序经 JUCE 使用 WASAPI/ASIO，并使用 Media Foundation 与 Win32 颜色对话框）。
- CMake 3.22 或更新。
- Visual Studio 2019 或 2022，装好"使用 C++ 的桌面开发"工作负载（MSVC + Windows SDK）。
- `JUCE` 目录里放 JUCE 9 源码。`CMakeLists.txt` 里是 `add_subdirectory(JUCE)`，所以要么在 `./JUCE`
  放一份 JUCE 9 检出，要么把这一行指向你自己的检出位置。

```bat
cmake -S . -B build
cmake --build build --config Release
```

生成的可执行文件在

```
build\VocalSpectrum_artefacts\Release\VocalSpectrum.exe
```

构建还会把 `i18n\` 和 `MACDll64.dll` 复制到它旁边——程序就是在那里找这两样的。

Release 默认走增量链接，因为改一个文件只花几秒。要出正式包时改为全程序代码生成 + 死代码剥离：

```bat
cmake -S . -B build -DVS_SHIP_BUILD=ON
cmake --build build --config Release
```

这会带回 `/GL` + `/LTCG`，产物体积不到增量链接版的一半。

## 仓库结构

```
Source/
  Main.cpp              JUCE 入口、单实例交接
  AppSettings.{h,cpp}   各设置结构、默认值、settings.ini
  Language.{h,cpp}      映射表与 _u8 字面量
  Utf8Literal.h
  Analysis/             DSP：STFT 封装、行映射、音高检测、色标、音名标尺、列的环形缓冲
  Engine/               AnalysisEngine：设备、走带、录音、离线分析（串行 + 分块并行）、
                        滤波器、标记、导出数据；MacApeFormat；PianoTone
  UI/                   MainWindow（工具栏 + 菜单栏）、SpectrogramView、SpectrumView、
                        KeyboardView、SettingWindow、ExportWindow、UiScale（高 DPI）
JUCE/                   JUCE 9 检出（构建实际读哪几部分见下表）
ThirdParty/MACDll/      Monkey's Audio 解码 DLL 及其 BSD-3 许可证
i18n/                   zh.txt、en.txt
docs/                   两份 README 开头用的那张界面截图
CMakeLists.txt          工程文件
LICENSE                 本应用所依据的 AGPL-3.0 许可全文
README.md / README_zh.md
.gitignore
```

### 要传上去的到底需要哪些

左边那份是"克隆下来就能配置并构建"的最小集合；本地磁盘上的东西比这多，划这条线的是 `.gitignore`。

| 要传 | 原因 |
|---|---|
| `Source/`、`i18n/`、`CMakeLists.txt`、`LICENSE`、两份 README、`.gitignore` | 程序本身 |
| `docs/VocalSpectrum.png` | 两份 README 开头用的那张界面截图 |
| `ThirdParty/MACDll/MACDll64.dll` + `LICENSE.txt` | `.ape` 解码用；构建会自动拷到 exe 旁 |
| `JUCE/CMakeLists.txt` | `add_subdirectory(JUCE)` 读的就是它 |
| `JUCE/modules/`（约 62 MB） | 应用编译依赖的全部库，连同各文件头的版权声明、`JUCE/LICENSE.md`、`JUCE/JUCE.spdx.json` |
| `JUCE/extras/Build/`（约 0.5 MB） | `juceaide` 与那些 CMake 辅助脚本；JUCE 根 CMakeLists 无条件配置它 |

| 不传 | 原因 |
|---|---|
| `JUCE/examples/`、`JUCE/docs/`、`JUCE/Projucer.exe`、`JUCE/DemoRunner.exe`，以及 `JUCE/extras/` 里除 `Build` 之外的全部 | 本构建根本走不到的工具与示例，合计约 75 MB |
| `build/` | 构建产物；里面还有 exe 旁那份 `settings.ini`，记的是本机的真实路径与文件名 |
| `test/`（约 94 MB） | 测量用的样例音频，程序不读它。哪一段对照值得展示，可以单独传那一个文件 |
| `backup/`、`VoceVista界面截图/`、`测试截图和问题/`、`建议.docx` | 拿来和 VoceVista 对照的工作材料 |

## 改动如何验证

没有自动化测试。改完是靠打开样例音频——定调音、颤音、次谐波、长文件，以及上面格式表里每种容器里的
文件——把图与 VoceVista 对同一段音频的输出做比较：音高线对它的基频读数、泛音线的粗细与亮度对它的
截图、音名对它的坐标轴。这些样例放在本地的 `test/` 目录里，不随仓库发布（见上面那份清单）；哪一段
对照值得展示，可以单独把那一个文件传上去。分析是确定性的，同一个文件给出同样的列，这才让截图比较
有意义。

## 第三方代码与授权

- **JUCE 9**（`juce_audio_basics`、`juce_audio_devices`、`juce_audio_formats`、`juce_dsp`、
  `juce_gui_basics`、`juce_gui_extra`）——模块为 **AGPLv3** 与 [JUCE 9 商业授权](https://juce.com/legal/juce-9-licence/)
  双许可。（JUCE 8 及更早是 GPLv3；JUCE 9 改成了约束更强的 AGPL。）本程序是与 JUCE **合并**成一个应用
  发布的，不是隔着边界调用它，所以走开源这条路时整个应用都要以 AGPLv3 分发。
- **Monkey's Audio `MACDll64.dll`**（`ThirdParty/MACDll/`）——BSD-3，`LICENSE.txt` 随附。运行时加载，
  只用于 `.ape`。
- **ffmpeg**——不打包、不链接、不必须。只在内置解码器打不开某种格式时，用它（若在 `PATH` 上）解码。
- **Windows Media Foundation**——操作系统自带，用于 AAC/M4A/WMA 一族。

本仓库不含 VoceVista 的代码、数据文件或它的色表文件；默认色标是照 VoceVista 的 Colormap Editor 截图
量出来、逐像素核对后编进 `Source/Analysis/VoceColourTable.h` 的。

### 把 JUCE 源码一起放进仓库

`JUCE/` 里就是 JUCE 官方发布的那份内容，所以把它随本仓库一起提交是开源许可**允许**的做法，条件是：

- 整个应用（含本仓库自己的代码）以 **AGPLv3**（或更新版本）提供，附许可全文，并对任何拿到二进制的人
  履行"提供对应完整源码"的义务；
- JUCE 自带的声明原样保留：`JUCE/LICENSE.md`、每个模块文件开头的版权头、以及 `JUCE/JUCE.spdx.json`
  （JUCE 内嵌的那些第三方编解码器——FLAC、libopus/opusfile、Vorbis 等——的清单与各自许可）。整棵树复制
  过去这些就都在，不要删；
- 不在 JUCE 许可之外再加额外限制。

构建真正需要的那部分是 `JUCE/CMakeLists.txt`、`JUCE/modules` 和 `JUCE/extras/Build`——JUCE 根
CMakeLists 会无条件 `add_subdirectory(extras/Build)`。`JUCE/examples` 与 `JUCE/extras` 下的工具
（Projucer、DemoRunner）在本项目的构建里都是关掉的，在意仓库体积时可以不提交；单 `JUCE/modules` 就约
62 MB。另一种做法是用 submodule，或在文档里写明"把 JUCE 9 检出到 `./JUCE`"，仓库小一些，许可边界在
文件列表里也更一目了然。

如果 AGPL 的条件不适合这个程序将来的用途，另一条路是买 JUCE 商业授权，那时上面这些都不适用。以上是对
许可文本的归纳，不是法律意见。

## 开发说明

本程序由 AI 编程 Agent 完成：**Qoder**，主要模型 **Qwen3.8-Flash**。源码里的注释是同一份记录的一部分
——每条都在说明某个数值或某段绕行为何如此，多数还写明了做出该决定时的那次测量、或所参照的 VoceVista
行为。

---

## 已知不足

- 工具栏的**立体声 / 单声道**下拉会被记住，但目前没有接到任何行为上；两种情况下采集都会混成单声道，
  打开文件也不受它影响。
- 色标的 **dB 总范围**（设置页的"音量dB总范围"和工具栏的对比度滑块，是同一个数）不写入
  `settings.ini`，下次启动回到默认值。
- 歌唱音高的八度归属没法靠单帧判定。整条文件轨迹由一遍针对已完成轨迹的平滑修正；瞬时面板则刻意显示
  播放头那一帧的原始读数，所以两处发生八度跳时可能不一致。
- 程序启动的大部分时间花在初始化音频设备上（测量机器上约 7 秒，到可用窗口总共约 8 秒）。等文件时有
  进度提示，等设备时有单独的提示窗。
- 高 DPI 排版只在 1080p 上实测过，更大分辨率未验证。

---

版本 1.0.0。项目仍在推进：参数名、默认值与实测行为都以 VoceVista 为准；两者不一致的地方，是一次有意的
取舍，写在做出该取舍的那段代码上方的注释里。
