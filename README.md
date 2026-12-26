# VocalSpectrum

A voice-analysis workbench for Windows and Android, written in C++ on [JUCE](https://juce.com) 9. It
reimplements the core of what [VoceVista](https://www.sygyt.com) does for singing and speech
analysis: a scrolling long-term spectrogram with a pitch trace over it, an instantaneous spectrum
panel, a piano keyboard that plays tones, region markers, playback band-pass filters, recording, and
image export. The Windows build is the full workbench; the Android build keeps the viewing,
playback, recording, touch panning/pinching and screenshot export for a landscape phone screen.

VocalSpectrum is an independent project. It is not affiliated with, endorsed by, or derived from
VoceVista's source code or its binary — the reference for it is VoceVista's behaviour, its
documented parameter names, and screenshots of its output used for measurement. VoceVista is made by
Sygyt Software: <https://www.sygyt.com>.

中文文档：[README_zh.md](README_zh.md)

---

## Table of contents

- [What you see on screen](#what-you-see-on-screen)
- [Features](#features)
- [Audio format support](#audio-format-support)
- [How the analysis works](#how-the-analysis-works)
- [Profiles: Singing, Speech, Custom](#profiles-singing-speech-custom)
- [The settings page](#the-settings-page)
- [Keyboard shortcuts](#keyboard-shortcuts)
- [Configuration file](#configuration-file)
- [Languages](#languages)
- [The Android app](#the-android-app)
- [Building from source](#building-from-source)
- [Repository layout](#repository-layout)
- [Verifying a change](#verifying-a-change)
- [Third-party code and licensing](#third-party-code-and-licensing)
- [Development notes](#development-notes)
- [Known limitations](#known-limitations)

---

## What you see on screen

![The VocalSpectrum main window](docs/VocalSpectrum.png)

*The audio open here is a four-second sweep of sung overtones, so the harmonics are the horizontal
lines and the pitch changes are the steps they all make together. The white trace over them is the
tracked fundamental, and the panel on the right is the spectrum of the frame the playhead is on.*

```
┌──────────────────────────────────────────────────────────────────────────────┐
│ menu bar: File Edit & Markers View Filters 设置 Settings Help                │
├──────────────────────────────────────────────────────────────────────────────┤
│ toolbar: ⏮ ▶ ⏹ ⏺ ⏭ ⟲ | mic gain | playback | device | monitor | bright | …  │
├───────┬──────────────────────────────────┬───────────────────────────────────┤
│ piano │  long-term spectrogram           │  instantaneous spectrum           │
│ keys, │  (time across, frequency down,   │  (vertical by default: it shares  │
│ note  │   pitch trace + playhead)        │   the keyboard's frequency axis;  │
│ names │                                  │   horizontal: a plot of its own)  │
│ + Hz  │                                  │                                   │
├───────┴──────────────────────────────────┴───────────────────────────────────┤
│ status strip: pitch readout, cursor frequency, analysis progress, file tabs   │
└──────────────────────────────────────────────────────────────────────────────┘
```

- **Long-term spectrogram** (left, the big pane). One column per analysis step, dB mapped to a
  colour ramp, painted over a fixed background of note lines that shows wherever the picture has
  nothing to say. The window is 10 s, or 5 s for a document no longer than that, and follows the
  playhead while audio is running; drag the strip under it to pan, use the mouse wheel to zoom.
- **Pitch trace** drawn over that pane: the tracked f0 for each column, in a colour you can pick
  (white by default, and it can be switched off).
- **Instantaneous spectrum** (right). The frame at the playhead as a peak-outline-plus-gradient plot,
  in either orientation, with its own dB axis you can drag.
- **Piano keyboard** (far left). White keys only are labelled; clicking one plays that tone, and the
  column beside it names every semitone and shows its frequency.
- **File tabs** at the bottom left: several files can be open at once, each keeping its own playhead
  and its own finished analysis. An unsaved new recording is a tab too: switching to another tab or
  opening an audio file tucks it into memory and keeps its tab, and tapping back restores it
  without a save prompt; only closing the recording tab, quitting, starting a new recording or
  discarding after recording asks.

## Features

**Analysis**

- Scrolling long-term spectrogram and instantaneous spectrum from one offline pass over the file.
- Pitch tracking with YIN (de Cheveigné & Kawahara) evaluated through an FFT autocorrelation, a
  harmonic-fundamental preference pass, and an octave-correction pass over a finished contour.
- Note names, cents deviation from the nearest semitone, and a configurable concert pitch.
- VoceVista's colour behaviour: the default 256-entry ramp measured from its Colormap Editor, plus
  sinebow / grayscale / heat ramps, a brightness handle you can drag, and a dB span control.

**Playback and recording**

- Open any number of files; switch between them by tab without re-analysing.
- Transport: start / play / stop / record / end / loop, with the loop wrap handled at the end of a
  take as well as of a file.
- Record from the microphone into a new document, keep recording onto an existing take, and save as
  WAV, FLAC or AAC.
- The **stereo / mono** box decides how many channels the *next* take is captured and saved with. A
  device with a real second input keeps it; a one-channel microphone has that one channel written
  twice, which is what VoceVista's own stereo files are. What is drawn never changes: the picture,
  the pitch and the meter are cut from the first channel — the same channel an opened file is read
  from. A take already in memory keeps the layout it was made with, the way it keeps the rate.
- Up to three band-pass filters over the *playback* only, dragged out on the spectrogram itself, each
  individually switchable from the Filters menu. Butterworth responses (two Q values per band).
- Region markers: set a start and an end at the playhead, copy the marked region out to a new audio
  file and open it.
- A monitor path for the microphone, and a reference tone per keyboard key.

**Output**

- Export the panes as an image — PNG, JPG, BMP or WebP — either the whole window or exactly the
  bounding box of the views you tick, at their on-screen pixel size, so the picture lines up with
  what you are looking at. Suggested file names carry the playhead time.

**Around the edges**

- Chinese and English user interface, switchable, with every string in a plain mapping file.
- Everything the user changes is remembered between runs in one `settings.ini` beside the executable.
- Single-instance: opening a file from Explorer or the command line hands it to the running copy.
- Drag-and-drop onto the window opens audio.
- High-DPI aware: the chrome and the fixed pixel sizes scale with the display.

## Audio format support

| Route | Extensions | Notes |
|---|---|---|
| JUCE built-in decoders | `wav` `aif` `aiff` `flac` `mp3` `ogg` `opus` | Compiled in on both Windows and Android; Vorbis and Opus in Ogg both work, including Opus in `.mka` on Windows. |
| Windows Media Foundation | `m4a` `aac` `mp4` `wma` `wmv` `asf` | Windows only; ships with the OS, no extra DLL. |
| Android MediaCodec | `m4a` `aac` `mp4` (decode), `m4a` AAC-LC (encode) | Android only; decoded to a cached float WAV through the NDK `libmediandk`. Saving a recording as M4A encodes AAC-LC with MediaCodec and muxes MP4 with `AMediaMuxer`; no extra library. |
| Monkey's Audio's own library | `ape` | Windows loads `ThirdParty/MACDll/MACDll64.dll` at run time; Android compiles the official SDK 13.72 MACLib sources from `ThirdParty/MACLib` straight into the app. BSD-3, see `ThirdParty/MACLib/License.txt`. 16- and 24-bit APE are converted. |
| External `ffmpeg.exe` (optional) | `wv` `tta` `mpc` `tak` `ofr` `ofs` `la` `shn` `dsf` `dff` `mlp` `truehd`, and anything else a built-in reader refuses | Windows only. Decoded to a temporary WAV through a pipe. `ffmpeg.exe` is looked for on `PATH`; if it is missing the app says so and names the formats that need it. |

The Android file picker is restricted to `wav` `aif` `aiff` `flac` `mp3` `ogg` `opus` `m4a` `aac`
`ape`; video containers (`mp4`, `wmv`, `asf`) and formats with no Android decoder (`wma`, `wv`, ...)
are shown greyed out and rejected if picked. Recordings can be saved as WAV, FLAC or M4A on both
platforms; FLAC and WAV use JUCE's built-in writers, M4A uses Media Foundation on Windows and
MediaCodec + `AMediaMuxer` on Android.

## How the analysis works

Everything the analysis is built from is derived from three numbers on the settings page, and the
app follows VoceVista's convention of naming a *resolution* in Hz rather than an FFT length:

| Setting | Default | What it becomes |
|---|---|---|
| Spectrogram resolution | 5.4 Hz/bin | FFT size = nearest power of two of `sampleRate / 5.4` → 8192 at 44.1 kHz |
| Spectrum resolution | 1.3 Hz/bin | FFT size → 32768 at 44.1 kHz |
| Updates per second | 12 | hop between instantaneous-spectrum and pitch frames |
| Pitch detection window | 43.1 Hz | → 1024 samples (23.2 ms) |
| Detect frequency range | 65 – 1400 Hz | the f0 search bounds |

Two clocks run over the same audio, deliberately decoupled:

- the **frame clock** (the updates-per-second hop) produces the pitch reading and the instantaneous
  spectrum;
- the **column clock** for the long-term picture re-uses the spectrogram window eight times per
  slide, which is what makes its columns far finer than 12 per second would allow.

A column therefore carries the newest pitch reading that is not later than its own moment, so the
trace can lag the picture by at most one frame and never runs ahead of it.

The stored magnitude rows are mapped onto the display rows by a **row map** that interpolates at
fractional bin positions: a display row owns a slice of the bin axis that is not a whole number of
bins wide, and the row takes the maximum over that slice *including the interpolated values at its
two edges*. That is what gives the harmonics VoceVista's line shape — thicker at low frequencies,
thinner at high — without a display-side blur.

A finished pass over a file is cached per file, so switching tabs does not re-read the audio. Long
files split their columns across worker threads (the ceiling is a setting, defaulting to half the
machine's logical threads, and each block is at least 20 s of audio); the split result is checked
against the serial walk, and only a pass that ran to the end is cached.

## Profiles: Singing, Speech, Custom

The toolbar's profile box switches a whole block of settings as one unit: everything the settings
page offers from the frequency scale down to the instantaneous-spectrum orientation.

- **Singing** is the shipped default block.
- **Speech** is the same block with the frequency range moved to C2 – G8 (65.4 – 6271.9 Hz at A=440).
- **Custom** is not a preset. The box names whichever preset the current numbers still match, and
  reads Custom as soon as they match neither — so it cannot claim to be Singing while showing
  different figures. Choosing Custom opens the settings page and leaves the name as the numbers say.

The language, the thread ceiling and the session-restore checkbox are outside the block: they
describe the program rather than the reading of a voice.

## The settings page

Opened from **设置 Settings** in the menu bar. Nothing takes effect until **Apply** or **OK** commits
it, because a new frequency range costs a fresh pass over the file and must not re-run on every
keystroke.

| Group | Items |
|---|---|
| Frequency scale | lower and upper bound (note list and Hz, both directions), shift both bounds an octave, notation (scientific / Helmholtz) |
| Analyzer settings | spectrogram resolution, spectrum resolution, updates per second, pitch detection window, detect frequency range |
| Interface | instantaneous-spectrum pane width (% of window), total dB span of the colour scale, pitch line on/off and colour, instantaneous-spectrum orientation (horizontal / vertical), language |
| Other | threads the long-term pass may use (ceiling is the machine's own count), reopen last time's files at start, recording sample rate (44100 or 48000 Hz) |

**Restore Defaults** fills the page with the shipped defaults without committing them; **Cancel**
drops whatever the page holds.

The pitch line's colour uses the Windows colour dialog. The language and the session checkbox are the
two items that describe a *later* run: they are written on commit but read at the next start.

On Android the settings panel is an overlay with only two of these groups — **Frequency scale** and
**Interface** (pane width, level range, orientation, pitch-line visibility/colour, language) — while
the analyzer parameters and the profile stay on the shipped Singing defaults. The panel uses compact
controls sized for the phone's landscape screen, and **OK** commits; the language choice is written to
the app-private `settings.ini` and takes effect on the next start.

## Keyboard shortcuts

| Keys | Action |
|---|---|
| `Ctrl+O` | Open audio files |
| `Ctrl+N` | New recording file |
| `Ctrl+S` | Save the document — back into the file it belongs to, or under a name asked for the first time |
| `Ctrl+Shift+S` | Save the audio on screen under another name |
| `Ctrl+I` | Export the picture |
| `Ctrl+W` | Close the current file |
| `Ctrl+Alt+W` | Close all files |
| `Ctrl+X` / `Ctrl+C` / `Ctrl+V` | Cut / copy / paste the marked region |
| `Ctrl+A` | Select the whole file |
| `Ctrl+Q` | Crop: keep only the marked region |
| `Delete` | Delete the marked region |
| `Ctrl+Delete` | Delete everything |
| `S` / `E` | Region start / end marker at the playhead |
| `V` | Select the visible range |
| `Esc` | Clear the markers |
| `Home` | Go to the start |
| `End` | Go to the end |
| `Space` | Play / stop (stops a recording too) |
| `Ctrl+R` | Record from the microphone |

Every one of these is a menu item's own action or a toolbar button's, and each runs through the same
answer the click does — the guard that protects an unsaved recording included. The menu item's
condition comes with it, so a shortcut cannot do something the greyed item forbids; `Ctrl+S` and a
plain `S` are different key presses because the modifiers have to agree exactly, which is what lets
the marker keys use bare letters. The transport keys are advertised in the buttons' tooltips rather
than in a menu, and recording is `Ctrl+R` rather than `Ctrl+Space` because a Chinese input method
swallows the latter before the program can see it.

## Configuration file

`settings.ini` sits beside the executable and only ever holds what was changed; anything missing keeps
its built-in default. A value that does not parse is rejected by the same range checks the settings
page uses, rather than being clamped into a half-working setting. On Android the same file lives in
the app's private data directory (there is no writable folder beside the APK), and the Android
settings panel writes the frequency-scale, layout, pitch-line, export and language keys to it.

```
language=en
lastOpenFolder=…
recentFiles=path|path|…                 (up to 20, newest first)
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
layout.showKeys=0|1  layout.showFrequencyScale=0|1
layout.showIntensityScale=0|1  layout.showSpectrum=0|1
```

## Languages

`i18n/zh.txt` and `i18n/en.txt` are plain `"<source>" = "<translation>"` files, copied next to the
executable by the build. The source text of every string is its Chinese form, so a missing key shows
Chinese rather than a key name. Strings are marked at the call site with a `_u8` literal suffix, which
reads as UTF-8 and looks the text up in the active mapping.

Editing the wording needs no rebuild — the files are read at start. Changing the *language* needs a
restart, because the mapping is installed before the first window exists; the settings page says so
under its own language row.

A first start — one whose `settings.ini` has no `language` entry yet, which is what a freshly
unzipped copy has — is English. Chinese is chosen on the settings page's language row, and it is
remembered from then on; 全部设为默认 deliberately leaves the language alone, because restoring it
would swap the interface of the *next* run in order to undo one number.

## The Android app

The Android build lives in `Source/Android` and is packaged by the Gradle shell in `Builds/Android`.
It is locked to landscape so the long-term and instantaneous panes fit side by side, and its top bar
keeps up to three documents open at once (including a new recording):

- **Layout, left to right**: compact piano keyboard (equal white-key bands, black-key tabs, note
  names; tapping a key plays its reference tone), Hz column, long-term spectrogram (single-finger
  pan, two-finger pinch-zoom, tap to seek, auto-follow during playback and recording), and the
  instantaneous spectrum (vertical by default like Windows, with its pitch readout text in the
  lower-left corner). The long-term view and the instantaneous view are drawn at native display
  resolution.
- **Top bar**: **文件** menu (Open file / New recording / Save file / Close file), the **界面** (View)
  menu (checkboxes for piano keyboard, frequency scale, instantaneous spectrum pane and intensity
  scale, plus Fit the whole file / Zoom timeline in / Zoom timeline out, matching the Windows View
  menu and saved in `settings.ini`), **设置**, transport glyphs (go to start, play/pause, stop,
  record, go to end, loop), a **recording input source** combo to the right of the transport buttons
  (system default / built-in microphone / wired headset / USB / Bluetooth, enumerated once at program
  start like the Windows toolbar picker; virtual sources, telephony/remote-submix/FM entries and
  duplicate names are filtered out), **导出截图**, and **关于** at the far right (opens an in-app
  centred About card with the version and development credits instead of a separate top-level
  window). Recording is only enabled after **New recording** creates an empty recording document;
  the first record press asks for the microphone runtime permission. The chosen source is remembered
  until the app restarts and is applied when the microphone is opened.
- **Opening files**: the system picker (SAF) is filtered to the supported audio extensions; any
  content URI from a DocumentsProvider or MediaStore (including `content://media/...`) is copied to
  app cache and opened. Long files show a centred topmost **Loading** overlay with a progress bar.
- **Saving**: recordings save as WAV, FLAC or M4A through the system save dialog (SAF); the format is
  chosen in a small menu before choosing the destination. Save/export confirmations show the written
  file name.
- **File tabs**: the top-bar slot that used to show "No file open" holds up to three file tabs
  (a new recording counts as one). Labels are cut to at most five Chinese characters or ten English
  characters. Tapping a tab switches documents; switching away or opening another audio file stashes
  an unsaved recording in memory and leaves its tab there, so tapping back restores it untouched
  instead of prompting to save/discard. Only closing an unsaved recording, starting another recording
  over it, or opening a fourth file (which asks you to close one first) discards or refuses. Saved
  recording tabs keep a cached copy too and can be switched back to.
- **Volume / brightness**: the narrow upright dB bar on the right can be dragged up or down with one
  finger to move the displayed level window (total dB span stays fixed).
- **Settings**: the overlay panel has the two groups described above. Language follows the system
  language until a language is chosen in the panel.
- **Export screenshot**: the panel is a compact centred card (about a quarter of the screen area),
  ordered top to bottom as export area, the three view checkboxes on one row, output file, and
  buttons. Its options match the Windows export dialog — whole window or selected views (piano
  keyboard / long-term / spectrum), file name, format PNG / JPG / BMP / WebP. Views hidden from the
  **界面** (View) menu are greyed out and unticked, so they cannot be exported. Ticking a view puts
  the same translucent blue overlay on that pane in the main window as on Windows; unticking it,
  switching to **Entire window**, or closing the panel clears the tint. Images are rendered at the
  display's native density and saved through SAF.
- **Formats**: JUCE decoders (WAV/AIF/AIFF/FLAC/MP3/OGG/Opus), Android MediaCodec (M4A/AAC/MP4) and
  official Monkey's Audio MACLib 13.72 (APE). Videos and unsupported formats are greyed out in the
  picker.
- **App icon**: generated from `Source/AppIcon.png` into adaptive and legacy mipmaps.
- **ABIs**: both debug and release are 64-bit only — debug ships `arm64-v8a` and `x86_64` (emulator);
  release ships `arm64-v8a` only. Native libraries are deflate-compressed in the APK.

Build and emulator instructions, along with the pitfalls found while bringing it up, are in
[docs/android-build.md](docs/android-build.md) (environment setup in
[docs/android-setup.md](docs/android-setup.md)).

## Building from source

Requirements for the Windows build:

- Windows 10 or later (the app uses WASAPI/ASIO through JUCE, Media Foundation, and the Win32 colour
  dialog).
- CMake 3.22 or newer.
- Visual Studio 2019 or 2022 with the "Desktop development with C++" workload (MSVC, the Windows SDK).
- JUCE 9 sources in the `JUCE` folder. `CMakeLists.txt` does `add_subdirectory(JUCE)`, so either keep
  a JUCE 9 checkout at `./JUCE` or point that line at your own checkout.

```bat
cmake -S . -B build
cmake --build build --config Release
```

The executable is written to

```
build\VocalSpectrum_artefacts\Release\VocalSpectrum.exe
```

and the build also copies `i18n\` and `MACDll64.dll` next to it, which is where the app looks for
both.

Release links incrementally by default, because that is what makes a one-file change cost seconds.
For a build you intend to ship, ask for whole-program codegen and dead-code stripping instead:

```bat
cmake -S . -B build -DVS_SHIP_BUILD=ON
cmake --build build --config Release
```

That gives back `/GL` + `/LTCG` and an executable less than half the size.

The Android build uses the same CMake project (`CMakeLists.txt` has an `ANDROID` branch that compiles
`libjuce_jni.so` and links the vendored MACLib and NDK `mediandk`), plus the Gradle shell under
`Builds/Android`. With Android SDK/NDK and JDK 17 installed as described in
`docs/android-setup.md`:

```bat
Builds\Android\build-apk.bat
```

builds both ABIs, strips and copies the `.so` files, and runs `gradlew assembleDebug` to produce
`Builds\Android\app\build\outputs\apk\debug\app-debug.apk` (about 14 MB with compressed native
libraries). For a phone-only release build:

```bat
cd Builds\Android
gradlew.bat assembleRelease
```

which produces a release APK under `app/build/outputs/apk/release/`: when a local
`Builds/Android/keystore.properties` exists (copy `keystore.properties.example` and point it at your
keystore), Gradle signs it and produces `app-release.apk`; without that file it produces the unsigned
`app-release-unsigned.apk` (about 6.4 MB, `arm64-v8a` only). Both the keystore and the properties
file are gitignored; on this machine the keystore is `Builds/Android/keystore/vocalspectrum-release.jks`
(PKCS12, alias `vocalspectrum`), with the passwords in `Builds/Android/keystore.properties`. **Back
up both files**: every future release must be signed with the same key, or existing installs cannot
be updated in place. The build script needs the VS2019 environment for the host `juceaide` tool when
configuring CMake; see `docs/android-build.md`.

The published zip is that folder plus one more file: `release/settings.default.ini`, packed under
the name `settings.ini` beside the executable. It holds a single line, `language=en`, so that a
downloaded copy already has a settings file to edit — change it to `language=zh` and restart, and
that copy is the Chinese build. It is not needed for this to work: a program that finds no
`settings.ini`, or no `language` line in one, starts in English anyway. The file is read once, at
start, which is why changing the language needs a restart; and the first time anything is saved from
the settings page the program rewrites the file with just the values, so the comment lines in it go.

## Repository layout

```
Source/
  Main.cpp              JUCE entry point, single-instance hand-off
  AppSettings.{h,cpp}   the settings structs, their defaults, settings.ini
  Language.{h,cpp}      the mapping tables and the _u8 literal
  Utf8Literal.h
  Analysis/             DSP: STFT wrappers, row maps, pitch detector, colour map, note scale,
                        the ring buffer of columns
  Engine/               AnalysisEngine: device, transport, recording, offline pass (serial + split),
                        filters, markers, export data; MacApeFormat; PianoTone
  UI/                   MainWindow + toolbar + menu bar, SpectrogramView, SpectrumView,
                        KeyboardView, SettingWindow, ExportWindow, UiScale (high-DPI)
  Android/              AndroidMain, MainComponent, LongTermView, InstantSpectrumView,
                        KeyboardView, LoadingOverlay, SettingsPanel, ExportPanel, AboutPanel,
                        TransportButton
JUCE/                   a JUCE 9 checkout; the build reads CMakeLists.txt, modules/ and extras/Build
ThirdParty/MACDll/      Monkey's Audio decoder DLL and its BSD-3 licence (Windows)
ThirdParty/MACLib/      official Monkey's Audio SDK 13.72 MACLib/Shared sources and BSD-3 licence
                        (compiled as a static library for Android)
Builds/Android/         Gradle shell, manifest, launcher icons, build-apk.bat, keystore.properties.example
i18n/                   zh.txt, en.txt
docs/                   README screenshot, android-setup.md, android-plan.md, android-handoff.md,
                        android-build.md
release/settings.default.ini
                        the settings.ini the published zip is packed with
CMakeLists.txt          the project file
LICENSE                 the AGPL-3.0 text the application is offered under
README.md / README_zh.md
.gitignore
```

## Verifying a change

There is no automated test suite. Changes are checked by opening sample audio — tones, vibrato,
subharmonics, long files, files in every container listed above — and comparing the picture with
VoceVista's own output on the same audio: the pitch trace against its reported fundamental, harmonic
line thickness and brightness against its screenshots, and the note labels against its axis. Those
samples live in a local `test/` folder that is not part of the repository; any of them can be added
separately when a comparison is worth showing. The analysis is deterministic, so the same file
gives the same columns, and that is what makes a screenshot comparison meaningful.

## Third-party code and licensing

- **JUCE 9** (`juce_audio_basics`, `juce_audio_devices`, `juce_audio_formats`, `juce_dsp`,
  `juce_gui_basics`, `juce_gui_extra`) — the modules are dual-licensed under the **AGPLv3** or a
  [commercial JUCE 9 licence](https://juce.com/legal/juce-9-licence/). (JUCE 8 and earlier were
  GPLv3; the JUCE 9 terms are the stricter AGPL.) Because this application is *combined* with JUCE
  rather than talking to it across a boundary, the open-source route means the whole application is
  distributed under AGPLv3.
- **Monkey's Audio** — Windows uses `MACDll64.dll` in `ThirdParty/MACDll/` (BSD-3, `LICENSE.txt`
  travels with it), loaded at run time for `.ape`. Android compiles the official SDK 13.72 MACLib
  sources in `ThirdParty/MACLib/` directly into the application (same BSD-3 licence, see
  `ThirdParty/MACLib/License.txt`), so no separate shared library is needed.
- **ffmpeg** — not bundled, not linked, not required. On Windows it is only used, if present on
  `PATH`, as a decoder for formats nothing built-in can open; Android does not use ffmpeg.
- **Windows Media Foundation** — part of the operating system, used on Windows for the AAC/M4A/WMA
  family.
- **Android MediaCodec / MediaMuxer / MediaExtractor** (`libmediandk`) — part of Android and the
  NDK; used on Android for M4A/AAC/MP4 decoding and AAC-in-MP4 recording. No third-party codec
  library is bundled.

This repository does not contain VoceVista's code, its data files, or its colour-table file; the
default colour ramp was transcribed from a screenshot of VoceVista's Colormap Editor, checked
pixel-by-pixel against it, and compiled into `Source/Analysis/VoceColourTable.h`.

### Putting the JUCE sources in the repository

The JUCE checkout in `JUCE/` is the same content JUCE publishes, so shipping it inside this repository
is what the open-source licence permits rather than something it forbids — with these conditions:

- the whole application, including this repository's own code, is offered under the **AGPLv3** (or
  later), with the licence text present and the offer of corresponding source honoured for anyone who
  gets a binary;
- JUCE's own notices stay where they are: `JUCE/LICENSE.md`, the header block at the top of every
  module file, and `JUCE/JUCE.spdx.json` (the inventory of the third-party codecs JUCE vendors — FLAC,
  libopus/opusfile, Vorbis, and the rest, each with its own permissive licence). Copying the tree
  keeps those intact; do not strip them;
- no further restrictions are added on top of what JUCE's licence already carries.

What the build actually needs from that tree is `JUCE/CMakeLists.txt`, `JUCE/modules`, and
`JUCE/extras/Build` — the root file configures `extras/Build` unconditionally. `JUCE/examples` and the
tools under `JUCE/extras` (Projucer, DemoRunner) are behind options this project leaves off, so they
can be left out of a commit if the repository size matters; `JUCE/modules` alone is about 62 MB. The
alternative is a submodule or a "clone JUCE 9 to `./JUCE`" instruction, which keeps this repository
small and leaves the licence boundary obvious in the file listing.

If the AGPL terms do not suit what the program is going to be used for, the other route is a JUCE
commercial licence, and then none of the above applies. This is a summary of what the licence files
say, not legal advice.

## Development notes

The program was written with an AI coding agent: **Qoder**, primary model **Qwen3.8-Flash**. The
comments in the source are part of the same record — each one states why a number or a detour is what
it is, and most of them name the measurement or the VoceVista behaviour that decided it.

## Known limitations

- The **total dB span** of the colour scale (the settings page's **Level Range** row and the toolbar's
  contrast slider, which are the same number) is not written to `settings.ini`, so it returns to its
  default at the next start.
- Octave disambiguation of a sung pitch cannot be decided from a single frame. The whole-file trace
  is corrected by a smoothing pass over the finished contour; the instantaneous panel deliberately
  shows the raw reading of the frame under the playhead, so the two can disagree near an octave jump.
- Starting the program spends most of its time initialising the audio devices (about 7 s on the
  machine this was measured on, out of roughly 8 s to a usable window). A progress notice covers the
  wait for a file, and the device wait is shown as its own message.
- High-DPI layout has been measured at 1080p; larger displays are untested.
- The stereo recording path has not been tested on a device with more than one input channel, so its
  behaviour there is unconfirmed. Everything it was built and checked against was a one-channel
  microphone, whose take is written to both channels as the same signal.
- **Android** is a viewing/playback/recording app: it has no document editing, markers, region copy,
  playback filters or bottom file-tab strip (its top bar keeps up to three documents, including a
  new recording, as tabs — see the Android section), and its analyzer settings are fixed to the
  Singing defaults; only
  the frequency scale and interface groups are exposed in the Android settings panel. Its recording
  ceiling is the same 10-minute in-memory take as the desktop build; M4A saving depends on the
  device's AAC encoder, and 8-bit/floating-point APE files are declined. Windows-only formats
  (WMA/WMV/ASF/MP4 video and the ffmpeg-only containers) are not available on Android; the phone
  build is arm64-only and the emulator build adds x86_64. The Android interface uses the compiled-in
  `i18n` tables, and its `settings.ini` lives in the app's private data folder, not beside an
  executable.
- The repository carries no Android signing key: when a local
  `Builds/Android/keystore.properties` exists, `gradlew assembleRelease` produces the signed
  `app-release.apk`; otherwise the product is the unsigned `app-release-unsigned.apk`, which needs
  signing before installing. The debug APK signs with the debug key.

---

Version 1.0.0. The project is a work in progress: the parameter names, the defaults and the measured
behaviour follow VoceVista's, and where the two differ the difference is a decision, written down in
the comment above the code that makes it.
