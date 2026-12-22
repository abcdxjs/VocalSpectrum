@echo off
rem  从零到 APK：用 NDK 工具链编 libjuce_jni.so（arm64-v8a 与 x86_64），剥离后放进 Gradle 的
rem  jniLibs，再由 Builds\Android 的 Gradle 壳打成 debug APK。
rem  需要：VS2019（宿主编 juceaide 用 cl）、D:\Program Files\Andriod\sdk 里的 cmake 3.22.1 / NDK 28.1 /
rem  JDK 17；环境变量取值见 docs\android-setup.md。
setlocal
set "ROOT=%~dp0..\.."
set "SDK=D:\Program Files\Andriod\sdk"
set "CMAKE=%SDK%\cmake\3.22.1\bin\cmake.exe"
set "NINJA=%SDK%\cmake\3.22.1\bin\ninja.exe"
set "STRIP=%SDK%\ndk\28.1.13356709\toolchains\llvm\prebuilt\windows-x86_64\bin\llvm-strip.exe"
set "TOOLCHAIN=%SDK%\ndk\28.1.13356709\build\cmake\android.toolchain.cmake"
set "JAVA_HOME=D:\Program Files\Andriod\jdk-17.0.21.1+2"
set "ANDROID_HOME=%SDK%"
set "GRADLE_USER_HOME=D:\Program Files\Andriod\gradle-home"

call "D:\Visual Studio 2019\VC\Auxiliary\Build\vcvars64.bat"

for %%A in (arm64-v8a x86_64) do (
    call :build_abi %%A
    if errorlevel 1 exit /b 1
)

pushd "%ROOT%\Builds\Android"
call gradlew.bat --no-daemon --console=plain assembleDebug || (popd & exit /b 1)
popd
echo APK: %ROOT%\Builds\Android\app\build\outputs\apk\debug\app-debug.apk
exit /b 0

:build_abi
set "ABI=%~1"
if "%ABI%"=="arm64-v8a" (set "BUILD_DIR=%ROOT%\build-android") else (set "BUILD_DIR=%ROOT%\build-android-%ABI%")
"%CMAKE%" -S "%ROOT%" -B "%BUILD_DIR%" -G Ninja -DCMAKE_MAKE_PROGRAM="%NINJA%" -DCMAKE_TOOLCHAIN_FILE="%TOOLCHAIN%" -DANDROID_ABI=%ABI% -DANDROID_PLATFORM=android-24 -DANDROID_STL=c++_static -DANDROID_WEAK_API_DEFS=ON -DCMAKE_BUILD_TYPE=Release || exit /b 1
"%CMAKE%" --build "%BUILD_DIR%" || exit /b 1
if not exist "%ROOT%\Builds\Android\app\src\main\jniLibs\%ABI%" mkdir "%ROOT%\Builds\Android\app\src\main\jniLibs\%ABI%"
"%STRIP%" --strip-unneeded "%BUILD_DIR%\juce_jni_artefacts\Release\libjuce_jni.so" -o "%ROOT%\Builds\Android\app\src\main\jniLibs\%ABI%\libjuce_jni.so" || exit /b 1
exit /b 0
