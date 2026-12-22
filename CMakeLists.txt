cmake_minimum_required(VERSION 3.22)

project(VocalSpectrum VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Release links two different ways, and which one is right depends on what the build is for.
# Testing wants the shortest turn-round, so /INCREMENTAL is the default: a change to one file costs
# seconds instead of the minute a whole-program codegen pass takes. A build that ships asks for
# -DVS_SHIP_BUILD=ON, which gives back /GL + /LTCG and the dead-code stripping -- a slower link, and
# an exe less than half the size. All of this is MSVC linker vocabulary; the Android target does not
# use it.
if(NOT ANDROID)
    option(VS_SHIP_BUILD "Link Release with whole-program codegen and dead-code stripping" OFF)

    if(VS_SHIP_BUILD)
        set(CMAKE_EXE_LINKER_FLAGS_RELEASE "/INCREMENTAL:NO /OPT:REF /OPT:ICF")
    else()
        set(CMAKE_EXE_LINKER_FLAGS_RELEASE "/INCREMENTAL")
    endif()
endif()

add_subdirectory(JUCE)

if(ANDROID)
    # 官方 Monkey's Audio SDK 13.72（BSD-3）编成静态库，给安卓版的 APE 读取用。
    set(MACLIB_ROOT "${CMAKE_SOURCE_DIR}/ThirdParty/MACLib/Source")
    set(MACLIB_SOURCES
        "${MACLIB_ROOT}/MACLib/APECompress.cpp"
        "${MACLIB_ROOT}/MACLib/APECompressCore.cpp"
        "${MACLIB_ROOT}/MACLib/APECompressCreate.cpp"
        "${MACLIB_ROOT}/MACLib/APEDecompress.cpp"
        "${MACLIB_ROOT}/MACLib/APEDecompressCore.cpp"
        "${MACLIB_ROOT}/MACLib/APEHeader.cpp"
        "${MACLIB_ROOT}/MACLib/APEInfo.cpp"
        "${MACLIB_ROOT}/MACLib/APELink.cpp"
        "${MACLIB_ROOT}/MACLib/APETag.cpp"
        "${MACLIB_ROOT}/MACLib/BitArray.cpp"
        "${MACLIB_ROOT}/MACLib/FloatTransform.cpp"
        "${MACLIB_ROOT}/MACLib/MACLib.cpp"
        "${MACLIB_ROOT}/MACLib/MACProgressHelper.cpp"
        "${MACLIB_ROOT}/MACLib/MD5.cpp"
        "${MACLIB_ROOT}/MACLib/NewPredictor.cpp"
        "${MACLIB_ROOT}/MACLib/NNFilter.cpp"
        "${MACLIB_ROOT}/MACLib/NNFilterGeneric.cpp"
        "${MACLIB_ROOT}/MACLib/Prepare.cpp"
        "${MACLIB_ROOT}/MACLib/UnBitArray.cpp"
        "${MACLIB_ROOT}/MACLib/UnBitArrayBase.cpp"
        "${MACLIB_ROOT}/MACLib/WAVInputSource.cpp"
        "${MACLIB_ROOT}/MACLib/Interim.cpp"
        "${MACLIB_ROOT}/MACLib/Old/APEDecompressCoreOld.cpp"
        "${MACLIB_ROOT}/MACLib/Old/APEDecompressOld.cpp"
        "${MACLIB_ROOT}/MACLib/Old/AntiPredictorExtraHighOld.cpp"
        "${MACLIB_ROOT}/MACLib/Old/AntiPredictorFastOld.cpp"
        "${MACLIB_ROOT}/MACLib/Old/AntiPredictorHighOld.cpp"
        "${MACLIB_ROOT}/MACLib/Old/AntiPredictorNormalOld.cpp"
        "${MACLIB_ROOT}/MACLib/Old/AntiPredictorOld.cpp"
        "${MACLIB_ROOT}/MACLib/Old/NewPredictorOld.cpp"
        "${MACLIB_ROOT}/MACLib/Old/UnBitArrayOld.cpp"
        "${MACLIB_ROOT}/MACLib/Old/UnMACOld.cpp"
        "${MACLIB_ROOT}/Shared/BufferIO.cpp"
        "${MACLIB_ROOT}/Shared/CharacterHelper.cpp"
        "${MACLIB_ROOT}/Shared/CircleBuffer.cpp"
        "${MACLIB_ROOT}/Shared/CPUFeatures.cpp"
        "${MACLIB_ROOT}/Shared/CRC.cpp"
        "${MACLIB_ROOT}/Shared/GlobalFunctions.cpp"
        "${MACLIB_ROOT}/Shared/MemoryIO.cpp"
        "${MACLIB_ROOT}/Shared/Semaphore.cpp"
        "${MACLIB_ROOT}/Shared/StdLibFileIO.cpp"
        "${MACLIB_ROOT}/Shared/Thread.cpp"
        "${MACLIB_ROOT}/Shared/WholeFileIO.cpp")

    if(ANDROID_ABI STREQUAL "arm64-v8a" OR ANDROID_ABI STREQUAL "armeabi-v7a")
        list(APPEND MACLIB_SOURCES "${MACLIB_ROOT}/MACLib/NNFilterNeon.cpp")
    elseif(ANDROID_ABI STREQUAL "x86_64" OR ANDROID_ABI STREQUAL "x86")
        list(APPEND MACLIB_SOURCES
            "${MACLIB_ROOT}/MACLib/NNFilterSSE2.cpp"
            "${MACLIB_ROOT}/MACLib/NNFilterSSE4.1.cpp"
            "${MACLIB_ROOT}/MACLib/NNFilterAVX2.cpp"
            "${MACLIB_ROOT}/MACLib/NNFilterAVX512.cpp")
        set_source_files_properties("${MACLIB_ROOT}/MACLib/NNFilterSSE2.cpp"
            PROPERTIES COMPILE_FLAGS "-msse2")
        set_source_files_properties("${MACLIB_ROOT}/MACLib/NNFilterSSE4.1.cpp"
            PROPERTIES COMPILE_FLAGS "-msse4.1")
        set_source_files_properties("${MACLIB_ROOT}/MACLib/NNFilterAVX2.cpp"
            PROPERTIES COMPILE_FLAGS "-mavx2")
        set_source_files_properties("${MACLIB_ROOT}/MACLib/NNFilterAVX512.cpp"
            PROPERTIES COMPILE_FLAGS "-mavx512dq -mavx512bw")
    endif()

    add_library(maclib STATIC ${MACLIB_SOURCES})
    target_include_directories(maclib PUBLIC "${MACLIB_ROOT}/Shared" "${MACLIB_ROOT}/MACLib")
    target_compile_definitions(maclib PRIVATE PLATFORM_ANDROID)
    target_compile_options(maclib PRIVATE -fexceptions -frtti -w)

    # 安卓版：产物必须是 libjuce_jni.so -- JUCE 的 Java 入口 (modules/juce_core/native/javacore/
    # init/com/rmsl/juce/Java.java) 里写死了 System.loadLibrary ("juce_jni")，所以目标就叫 juce_jni。
    # Gradle 壳在 Builds/Android，只做 Java/Manifest/打包；本目录产出的 .so 由构建脚本放进 jniLibs。
    juce_add_gui_app(juce_jni
        PRODUCT_NAME      "VocalSpectrum"
        COMPANY_NAME      "VocalSpectrum"
        BUNDLE_ID         "com.vocalspectrum.analyzer"
        NEEDS_WEB_BROWSER FALSE
        NEEDS_CURL        FALSE)

    target_sources(juce_jni
        PRIVATE
            Source/Android/AndroidMain.cpp
            Source/Android/MainComponent.cpp
            Source/Android/AboutPanel.cpp
            Source/Android/KeyboardView.cpp
            Source/Android/LoadingOverlay.cpp
            Source/Android/LongTermView.cpp
            Source/Android/InstantSpectrumView.cpp
            Source/Android/ExportPanel.cpp
            Source/Android/SettingsPanel.cpp
            Source/Android/TransportButton.cpp
            Source/AppSettings.cpp
            Source/Language.cpp
            Source/Utf8Literal.h
            Source/Analysis/ColorMap.cpp
            Source/Analysis/FrequencyScale.cpp
            Source/Analysis/SpectrumProcessor.cpp
            Source/Analysis/PitchDetector.cpp
            Source/Analysis/SpectrogramData.cpp
            Source/Engine/AnalysisEngine.cpp
            Source/Engine/MacApeFormat.cpp
            Source/Engine/PianoTone.cpp)

    target_compile_definitions(juce_jni
        PRIVATE
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_DISPLAY_SPLASH_SCREEN=0
            # JUCE's JuceActivity (the Android entry point in javaopt/app) declares two native
            # callbacks that only get implementations when this push-notifications pair is defined
            # -- the Projucer's Android template defines both for every app, push or not. Without
            # them the activity dies on resume with UnsatisfiedLinkError: appOnResume.
            JUCE_PUSH_NOTIFICATIONS=1
            JUCE_PUSH_NOTIFICATIONS_ACTIVITY="com/rmsl/juce/JuceActivity"
            JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:juce_jni,JUCE_PRODUCT_NAME>"
            JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:juce_jni,JUCE_VERSION>")

    target_include_directories(juce_jni PRIVATE Source)

    #  The two wording tables are compiled into the library on Android: there is no i18n folder
    #  beside an executable to read them from. applyLanguage() picks one by the system language.
    juce_add_binary_data(VocalSpectrumI18n
        SOURCES
            "${CMAKE_SOURCE_DIR}/i18n/en.txt"
            "${CMAKE_SOURCE_DIR}/i18n/zh.txt")

    juce_generate_juce_header(juce_jni)

    target_link_libraries(juce_jni
        PRIVATE
            juce::juce_audio_basics
            juce::juce_audio_devices
            juce::juce_audio_formats
            juce::juce_dsp
            juce::juce_gui_basics
            juce::juce_gui_extra
            VocalSpectrumI18n
            maclib
            mediandk
        PUBLIC
            juce::juce_recommended_config_flags)
else()
    juce_add_gui_app(VocalSpectrum
        PRODUCT_NAME      "VocalSpectrum"
        COMPANY_NAME      "VocalSpectrum"
        BUNDLE_ID         "com.vocalspectrum.analyzer"
        NEEDS_WEB_BROWSER FALSE
        NEEDS_CURL        FALSE
        # JUCE's Windows audio backends talk to WASAPI/ASIO directly, no extra SDK needed
        # Media Foundation is what decodes m4a / aac / wma; it ships with Windows itself.
        # Extensions the file chooser offers; ape is decoded by MACDll64.dll below and the other
        # lossless containers go through an external ffmpeg. See AnalysisEngine::audioFileWildcard.
        DOCUMENT_EXTENSIONS "wav" "aif" "aiff" "flac" "mp3" "ogg" "m4a" "aac" "mp4" "wma" "ape"

        # juceaide reads this and writes its own icon.ico with 16/32/48/256 rows into JuceLibraryCode,
        # which is what the resource script picks up; JUCE's window class then takes that icon through
        # ExtractAssociatedIcon, so the title bar and the taskbar both follow the exe without any code.
        #
        # A PNG rather than the VocalSpectrum.ico it came from: juceaide links juce_core only, so it has
        # no ICO reader and fails on one without a word. Re-export the artwork as a 256 PNG when it
        # changes -- the small sizes are derived here, and getting them from one image is the point.
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Source/AppIcon.png")

    # Monkey's Audio's own decoder, which MacApeFormat loads at run time; it only works from the folder
    # the executable is in, so the build has to leave it there. BSD-3: LICENSE.txt travels with it.
    add_custom_command (TARGET VocalSpectrum POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_SOURCE_DIR}/ThirdParty/MACDll/MACDll64.dll"
                "$<TARGET_FILE_DIR:VocalSpectrum>")

    # The two language mapping files. The app reads them from i18n\ beside the executable, so an edit
    # to the wording needs no rebuild -- only a restart, and the copy above picks it up on the next build.
    add_custom_command (TARGET VocalSpectrum POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_SOURCE_DIR}/i18n"
                "$<TARGET_FILE_DIR:VocalSpectrum>/i18n")

    target_sources(VocalSpectrum
        PRIVATE
            Source/Main.cpp
            Source/AppSettings.cpp
            Source/Language.cpp
            Source/Utf8Literal.h
            Source/Analysis/ColorMap.cpp
            Source/Analysis/FrequencyScale.cpp
            Source/Analysis/SpectrumProcessor.cpp
            Source/Analysis/PitchDetector.cpp
            Source/Analysis/SpectrogramData.cpp
            Source/Engine/AnalysisEngine.cpp
            Source/Engine/MacApeFormat.cpp
            Source/Engine/PianoTone.cpp
            Source/UI/MainWindow.cpp
            Source/UI/ExportWindow.cpp
            Source/UI/SettingWindow.cpp
            Source/UI/SpectrogramView.cpp
            Source/UI/SpectrumView.cpp
            Source/UI/KeyboardView.cpp
            Source/UI/UiScale.h)

    target_compile_options(VocalSpectrum
        PRIVATE
            # The sources are UTF-8; MSVC would otherwise read them in the local ANSI codepage.
            $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

    target_compile_definitions(VocalSpectrum
        PRIVATE
            # mfapi.h pulls in windows.h, whose min/max macros would break std::min in the engine.
            NOMINMAX
            # Where this build was configured from, so the language files there can be edited and read
            # back on the next start without rebuilding. See vs::mappingFile.
            VS_I18N_DIR="${CMAKE_SOURCE_DIR}/i18n"
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_DISPLAY_SPLASH_SCREEN=0
            JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:VocalSpectrum,JUCE_PRODUCT_NAME>"
            JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:VocalSpectrum,JUCE_VERSION>")

    target_include_directories(VocalSpectrum PRIVATE Source)

    juce_generate_juce_header(VocalSpectrum)

    target_link_libraries(VocalSpectrum
        PRIVATE
            juce::juce_audio_basics
            juce::juce_audio_devices
            juce::juce_audio_formats
            juce::juce_dsp
            juce::juce_gui_extra
            # IMFSourceReader: MFCreateSourceReaderFromURL, MFStartup/MFCreateMediaType, the GUIDs
            mfreadwrite
            mfplat
            mfuuid
            # ChooseColorW: the system colour dialog behind the settings page's pitch-line swatch
            comdlg32
        PUBLIC
            juce::juce_recommended_config_flags
        )

    # The LTO interface is what adds /GL and /LTCG; linking it and asking for an incremental link are
    # mutually exclusive, so it only travels with the shipping build.
    if(VS_SHIP_BUILD)
        target_link_libraries(VocalSpectrum PUBLIC juce::juce_recommended_lto_flags)
    endif()
endif()
