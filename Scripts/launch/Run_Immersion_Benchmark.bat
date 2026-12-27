@echo off
chcp 65001 >nul
setlocal
for %%I in ("%~dp0..\..") do set "REPO_ROOT=%%~fI\"
echo ================================================================
echo   TheCovertWeb 无头自动化回归测试 (7 场景: Step 1 + WP-05~WP-10)
echo   当前主线为黑河商路；黑盐修道院(Step 2/Step 3)已归档，不再在此执行
echo   1. Step 1 基线 14 套基准回归 (-aiwscenario=tes_features)
echo   2. WP-05 v2 任务收敛/通用不可达/值级锚定 (-aiwscenario=wp05_questweb)
echo   3. WP-06 三层记忆/封闭谓词/存档往返 (-aiwscenario=wp06_memory)
echo   4. WP-07 确定性 HTN/五维效用/计划栈 (-aiwscenario=wp07_htn)
echo   5. WP-08 v2 认知隔离/微树协议/启动前 Key 门禁 (-aiwscenario=wp08_strategy_ab)
echo   6. WP-09 空间分区/距离降频/40-NPC 72h 压测 (-aiwscenario=wp09_stress)
echo   7. WP-10 场景文案数据驱动/权威判定单入口 (-aiwscenario=wp10_i18n)
echo ================================================================

call "%REPO_ROOT%Scripts\ResolveEngineRoot.bat"
if errorlevel 1 exit /b 1
set "ENGINE_CMD=%UE_ENGINE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
set "PROJECT_PATH=%REPO_ROOT%TheCovertWeb.uproject"

if not exist "%ENGINE_CMD%" (
    echo [ERROR] UnrealEditor-Cmd.exe not found at %ENGINE_CMD%
    if "%~1"=="-pause" pause
    exit /b 1
)

echo [1/7] 正在执行 Step 1 (14 套回归)...
"%ENGINE_CMD%" "%PROJECT_PATH%" -game -nullrhi -unattended -nosplash -aiwbench -aiwscenario=tes_features
set "STEP1_EXIT=%ERRORLEVEL%"

echo.
echo [2/7] 正在执行 WP-05 (v2 任务收敛 / 通用不可达 / 锚点同步 / 值级门禁回归)...
"%ENGINE_CMD%" "%PROJECT_PATH%" -game -nullrhi -unattended -nosplash -aiwbench -aiwscenario=wp05_questweb
set "WP05_EXIT=%ERRORLEVEL%"

echo.
echo [3/7] 正在执行 WP-06 (三层记忆 / 72h 防挤出检索 / 封闭谓词 / 存档往返)...
"%ENGINE_CMD%" "%PROJECT_PATH%" -game -nullrhi -unattended -nosplash -aiwbench -aiwscenario=wp06_memory
set "WP06_EXIT=%ERRORLEVEL%"

echo.
echo [4/7] 正在执行 WP-07 (48h 确定性 HTN / 五维效用 / GuardZone / 计划栈双向闭环)...
"%ENGINE_CMD%" "%PROJECT_PATH%" -game -nullrhi -unattended -nosplash -aiwbench -aiwscenario=wp07_htn
set "WP07_EXIT=%ERRORLEVEL%"

echo.
echo [5/7] 正在执行 WP-08 (v2 认知隔离 / 微树协议 / 启动前 LLM Key 门禁回归)...
"%ENGINE_CMD%" "%PROJECT_PATH%" -game -nullrhi -unattended -nosplash -aiwbench -aiwscenario=wp08_strategy_ab
set "WP08_EXIT=%ERRORLEVEL%"

echo.
echo [6/7] 正在执行 WP-09 (空间分区 / 距离降频 / 40-NPC 72h 压测 / 软预算优先弃策)...
"%ENGINE_CMD%" "%PROJECT_PATH%" -game -nullrhi -unattended -nosplash -aiwbench -aiwscenario=wp09_stress
set "WP09_EXIT=%ERRORLEVEL%"
echo.
echo [7/7] 正在执行 WP-10 (内容包文案/SaveLandmarks/权威判定单入口 数据驱动回归)...
"%ENGINE_CMD%" "%PROJECT_PATH%" -game -nullrhi -unattended -nosplash -aiwbench -aiwscenario=wp10_i18n
set "WP10_EXIT=%ERRORLEVEL%"

echo.
echo ================================================================
echo   STEP 1 SUMMARY
echo ================================================================
if exist "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary.json" (
    type "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary.json"
)
echo.
echo ================================================================
echo   WP-05 SUMMARY
echo ================================================================
if exist "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP05.json" (
    type "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP05.json"
)
echo.
echo ================================================================
echo   WP-06 SUMMARY
echo ================================================================
if exist "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP06.json" (
    type "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP06.json"
)
echo.
echo ================================================================
echo   WP-07 SUMMARY
echo ================================================================
if exist "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP07.json" (
    type "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP07.json"
)
echo.
echo ================================================================
echo   WP-08 SUMMARY & A/B REPORT
echo ================================================================
if exist "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP08.json" (
    type "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP08.json"
)
if exist "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP08_AB.json" (
    type "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP08_AB.json"
)
echo.
echo ================================================================
echo   WP-09 SUMMARY & STRESS METRICS
echo ================================================================
if exist "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP09.json" (
    type "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP09.json"
)
if exist "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP09_Metrics.json" (
    type "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP09_Metrics.json"
)
echo.
echo ================================================================
echo   WP-10 SUMMARY
echo ================================================================
if exist "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP10.json" (
    type "%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary_WP10.json"
)
echo.
echo ================================================================
echo   ARCHIVE: 归档回归报告到 docs\B_工程规约\regression-archives
echo ================================================================
set "ARCHIVE_DIR=%REPO_ROOT%docs\B_工程规约\regression-archives"
if not exist "%ARCHIVE_DIR%" mkdir "%ARCHIVE_DIR%"
set "STAMP="
for /f %%i in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd"') do set "STAMP=%%i"
if not defined STAMP set "STAMP=manual"
for %%F in ("%REPO_ROOT%Saved\TheCovertWeb\Regression_Summary*.json") do (
    copy /y "%%~fF" "%ARCHIVE_DIR%\%%~nF_%STAMP%.json" >nul
)
echo   [ARCHIVE] 已归档至 %ARCHIVE_DIR% (日期后缀 %STAMP%)
echo ================================================================

if "%~1"=="-pause" (
    pause
)
if %STEP1_EXIT% NEQ 0 exit /b %STEP1_EXIT%
if %WP05_EXIT% NEQ 0 exit /b %WP05_EXIT%
if %WP06_EXIT% NEQ 0 exit /b %WP06_EXIT%
if %WP07_EXIT% NEQ 0 exit /b %WP07_EXIT%
if %WP08_EXIT% NEQ 0 exit /b %WP08_EXIT%
if %WP09_EXIT% NEQ 0 exit /b %WP09_EXIT%
if %WP10_EXIT% NEQ 0 exit /b %WP10_EXIT%
exit /b 0
