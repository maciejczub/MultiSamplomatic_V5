@echo off
setlocal
cd /d "%~dp0"
title Build MultiSamplomatic Live - 1.0.0

echo.
echo ============================================
echo   MultiSamplomatic Live - 1.0.0 VST3
echo ============================================
echo.
echo This builds the 64-bit Windows VST3 bundle.
echo The first build needs Git and internet access to download JUCE 8.0.6.
echo Install Visual Studio with Desktop development with C++ and CMake.
echo See docs\BUILD.md for toolchain and generator information.
echo.

where cmake >nul 2>nul
if errorlevel 1 (
  echo ERROR: CMake was not found on PATH.
  echo https://cmake.org/download/
  pause
  exit /b 1
)
where git >nul 2>nul
if errorlevel 1 (
  echo ERROR: Git was not found on PATH.
  echo https://git-scm.com/download/win
  pause
  exit /b 1
)

echo [1/2] Configuring project...
if "%~1"=="" (
  cmake -S . -B build -A x64
) else (
  cmake -S . -B build -G "%~1" -A x64
)
if errorlevel 1 goto failed

echo.
echo [2/2] Compiling VST3...
cmake --build build --config Release --target MultiSamplomaticV4_VST3
if errorlevel 1 goto failed

if not exist "build\MultiSamplomaticV4_artefacts\Release\VST3\MultiSamplomatic Live.vst3\" goto failed

echo.
echo BUILD FINISHED.
echo Copy the entire bundle from:
echo %CD%\build\MultiSamplomaticV4_artefacts\Release\VST3\MultiSamplomatic Live.vst3
echo to your VST3 folder, e.g. C:\Program Files\Common Files\VST3
echo Close REAPER before replacing an existing build.
echo Keep previous bundles backed up outside scanned folders.
echo Restart REAPER and rescan.
echo.
pause
exit /b 0

:failed
echo.
echo BUILD FAILED.
echo See docs\BUILD.md. If changing generators, use a clean build directory.
echo Save the complete error text for troubleshooting.
echo.
pause
exit /b 1
