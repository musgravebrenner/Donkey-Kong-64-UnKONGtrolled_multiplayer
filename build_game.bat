@echo off
REM Build the DK64 Recompiled host executable.
REM
REM The MSVC/Windows-SDK include paths must be in the environment before
REM building: the RecompiledFuncs sources are compiled by clang targeting
REM Windows and pull in <stdlib.h> via N64Recomp's recomp.h, so without
REM vcvarsall the build fails with "'stdlib.h' file not found" on every
REM translation unit.
REM
REM NOTE: this only compiles. If us.toml changed, run `N64Recomp.exe us.toml`
REM first to regenerate RecompiledFuncs\ - CMake globs that directory rather
REM than generating it (CMakeLists.txt:87), so a us.toml edit alone has no
REM effect on the build.

setlocal
cd /d "%~dp0"

call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat" x64
if errorlevel 1 exit /b 1

cmake --build build-cmake --target DK64Recompiled
exit /b %errorlevel%
