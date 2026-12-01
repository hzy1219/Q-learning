@echo off
chcp 65001 >nul
setlocal
cd /d "%~dp0"

if not exist "build\robot.exe" (
  echo Cannot find build\robot.exe. Run build.bat first.
  pause
  exit /b 1
)

rem With arguments, pass them straight through to robot.exe.
if not "%~1"=="" goto forward

rem Demo output goes to demo_data\, or to %TEMP% if the project folder is read-only.
set "DEMO=demo_data"
if not exist "%DEMO%\" mkdir "%DEMO%" 2>nul
if not exist "%DEMO%\" (
  set "DEMO=%TEMP%\qlearning-demo"
  mkdir "%TEMP%\qlearning-demo" 2>nul
  echo demo_data is not writable here. Using %DEMO%
)
if not exist "%DEMO%\maps\gen-default\" mkdir "%DEMO%\maps\gen-default"
if not exist "%DEMO%\maps\l1\" mkdir "%DEMO%\maps\l1"
if not exist "%DEMO%\train\" mkdir "%DEMO%\train"
if not exist "%DEMO%\eval\" mkdir "%DEMO%\eval"
if not exist "%DEMO%\ext\" mkdir "%DEMO%\ext"

:menu
echo.
type "%~dp0menu.txt"
set "choice="
set /p "choice=Select 0-8: "
if not defined choice goto menu
if "%choice%"=="1" goto run_robot
if "%choice%"=="2" goto demo_maps
if "%choice%"=="3" goto demo_train
if "%choice%"=="4" goto demo_eval_same
if "%choice%"=="5" goto demo_eval_cross
if "%choice%"=="6" goto demo_ext
if "%choice%"=="7" goto open_demo
if "%choice%"=="8" goto open_results
if "%choice%"=="0" goto done
echo Invalid choice: %choice%
goto menu

:run_robot
echo.
build\robot.exe
set "rc=%errorlevel%"
echo.
echo robot.exe exit code: %rc%
pause
goto menu

:demo_maps
echo.
echo Generating 5 demo maps with mapgen.exe ...
build\mapgen.exe --tag=default --out-dir="%DEMO%\maps\gen-default"
set "rc=%errorlevel%"
if not "%rc%"=="0" goto fail
echo.
echo Maps: %DEMO%\maps\gen-default\
echo Index: %DEMO%\maps\gen-default\manifest.csv
pause
goto menu

:demo_train
echo.
echo Training 2000 episodes on data\maps\baseline.txt (seed=1) ...
build\robot_ext.exe --task=train --map=data\maps\baseline.txt --seed=1 --quiet --save-q="%DEMO%\train\q_s1.txt" --episodes="%DEMO%\train\episodes_s1.csv"
set "rc=%errorlevel%"
if not "%rc%"=="0" goto fail
echo.
echo Q table: %DEMO%\train\q_s1.txt
echo Episodes: %DEMO%\train\episodes_s1.csv
pause
goto menu

:demo_eval_same
if not exist "%DEMO%\train\q_s1.txt" goto need_train
echo.
echo Evaluating the same map with the saved Q table ...
build\robot_ext.exe --task=eval --init-q="%DEMO%\train\q_s1.txt" --map=data\maps\baseline.txt --out="%DEMO%\eval\eval_same.csv" --group=L0 --trace="%DEMO%\eval\trace_same.csv"
set "rc=%errorlevel%"
if not "%rc%"=="0" goto fail
echo.
echo Metrics: %DEMO%\eval\eval_same.csv
echo Trace: %DEMO%\eval\trace_same.csv
pause
goto menu

:demo_eval_cross
if not exist "%DEMO%\train\q_s1.txt" goto need_train
echo.
echo Generating 3 L1 variants, then evaluating them with the same Q table ...
build\robot_ext.exe --task=perturb --level=l1 --count=3 --base=data\maps\baseline.txt --out-dir="%DEMO%\maps\l1"
if errorlevel 1 goto fail
for %%f in ("%DEMO%\maps\l1\*.txt") do (
  echo.
  echo Variant: %%~nxf
  build\robot_ext.exe --task=eval --init-q="%DEMO%\train\q_s1.txt" --map="%%~f" --allow-layout-mismatch --group=L1 --out="%DEMO%\eval\cross_%%~nf.csv"
)
echo.
echo Variants: %DEMO%\maps\l1\
echo Metrics: %DEMO%\eval\cross_*.csv
pause
goto menu

rem Extension preview: G1 (start moved), G2 (walls), portal, shaping, SARSA.
:demo_ext
if not exist "%DEMO%\train\q_s1.txt" goto need_train
echo.
echo Extension preview: G1 start perturbation (3 levels) ...
for %%L in (g1a g1b g1c) do (
  build\robot_ext.exe --task=perturb --level=%%L --base=data\maps\baseline.txt --out-dir="%DEMO%\maps\g1\%%L"
  if errorlevel 1 goto fail
  build\robot_ext.exe --task=eval --init-q="%DEMO%\train\q_s1.txt" --map="%DEMO%\maps\g1\%%L\%%L.txt" --allow-layout-mismatch --group=G1-%%L --out="%DEMO%\eval\cross_%%L.csv"
  if errorlevel 1 goto fail
)
echo.
echo Extension preview: G2 wall perturbation L1 / L2 / L3 (3 maps each) ...
for %%L in (l1 l2 l3) do (
  build\robot_ext.exe --task=perturb --level=%%L --count=3 --base=data\maps\baseline.txt --out-dir="%DEMO%\maps\g2\%%L"
  if errorlevel 1 goto fail
  for %%f in ("%DEMO%\maps\g2\%%L\*.txt") do (
    echo.
    echo %%L variant: %%~nxf
    build\robot_ext.exe --task=eval --init-q="%DEMO%\train\q_s1.txt" --map="%%~f" --allow-layout-mismatch --group=G2-%%L --out="%DEMO%\eval\cross_%%L_%%~nf.csv"
    if errorlevel 1 goto fail
  )
)
echo.
echo Extension preview: portal environment (one-way door + teleporter) ...
build\robot_ext.exe --task=bfs --env=portal --map=data\maps\ext\portal\portal.txt
if errorlevel 1 goto fail
echo.
echo Extension preview: potential shaping (phi=0.5) and SARSA training ...
build\robot_ext.exe --task=train --phi=0.5 --quiet --episodes="%DEMO%\ext\shaping_episodes.csv"
if errorlevel 1 goto fail
build\robot_ext.exe --task=train --algo=sarsa --quiet --episodes="%DEMO%\ext\sarsa_episodes.csv"
if errorlevel 1 goto fail
echo.
echo Extension metrics: %DEMO%\eval\cross_g1a.csv .. cross_g1c.csv, cross_l1_*.csv .. cross_l3_*.csv
echo Extension logs: %DEMO%\ext\
pause
goto menu

:open_demo
echo.
echo Demo data folder: %DEMO%
explorer "%DEMO%"
goto menu

:open_results
echo.
if not exist "results\README.md" (
  echo results\README.md not found.
  pause
  goto menu
)
start "" notepad "results\README.md"
goto menu

:need_train
echo.
echo Q table not found. Run option 3 first.
pause
goto menu

:fail
echo.
echo Step failed. See messages above.
pause
goto menu

:done
echo.
exit /b 0

:forward
build\robot.exe %*
exit /b %errorlevel%
