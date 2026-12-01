@echo off
rem build.bat -- configure and build robot.exe / mapgen.exe / robot_ext.exe
rem Single toolchain: CMake + Ninja + MinGW-w64 g++ from PATH.
rem Optional: set ROBOT_WERROR=1 to treat compiler warnings as errors.
setlocal EnableExtensions
cd /d "%~dp0"

set "BUILD_DIR=build"

where cmake >nul 2>nul
if errorlevel 1 goto :no_cmake

rem Pass ROBOT_WERROR explicitly so a stale build\CMakeCache.txt cannot keep
rem strict mode switched on from an earlier run.
set "WERR=OFF"
if /i "%ROBOT_WERROR%"=="1"  set "WERR=ON"
if /i "%ROBOT_WERROR%"=="ON" set "WERR=ON"

echo Configuring ...
cmake -S . -B "%BUILD_DIR%" -G Ninja -DROBOT_WERROR=%WERR%
if errorlevel 1 goto :fail

echo Building ...
cmake --build "%BUILD_DIR%"
if errorlevel 1 goto :fail

for %%t in (robot mapgen robot_ext) do (
  if not exist "%BUILD_DIR%\%%t.exe" goto :missing
)

echo.
echo Built: %BUILD_DIR%\robot.exe %BUILD_DIR%\mapgen.exe %BUILD_DIR%\robot_ext.exe
exit /b 0

:no_cmake
echo.
echo cmake was not found on PATH.
exit /b 1

:missing
echo.
echo Build reported success but an executable is missing in %BUILD_DIR%.
exit /b 1

:fail
echo.
echo Build failed. Read the messages above.
echo         If build\ was configured with a different generator or compiler,
echo         delete the build\ folder and run build.bat again.
exit /b 1
