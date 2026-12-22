@echo off
chcp 65001 >nul
setlocal EnableExtensions
for %%I in ("%~dp0..\..") do set "REPO_ROOT=%%~fI\"
set "MODE=game"
set "DO_PAUSE=0"
if "%~1"=="-pause" set "DO_PAUSE=1"
for %%A in (%*) do (
    if /i "%%~A"=="-pause" (
        set "DO_PAUSE=1"
    ) else if /i "%%~A"=="stress" (
        set "MODE=stress"
    ) else (
        echo [WARN] 忽略未知参数: %%~A
    )
)

echo ================================================================
echo   TheCovertWeb Unreal Insights 性能剖析采集 (CPU / Frame / Memory / LoadTime)
echo ================================================================

set "RUN_EXIT=1"
call "%REPO_ROOT%Scripts\ResolveEngineRoot.bat"
if errorlevel 1 goto :exit_script

set "ENGINE_EXE=%UE_ENGINE_ROOT%\Engine\Binaries\Win64\UnrealEditor.exe"
set "ENGINE_CMD=%UE_ENGINE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
set "PROJECT_PATH=%REPO_ROOT%TheCovertWeb.uproject"
set "PROF_DIR=%REPO_ROOT%Saved\Profiling"
if not exist "%PROF_DIR%" mkdir "%PROF_DIR%"
if errorlevel 1 (
    echo [ERROR] 无法创建剖析输出目录: %PROF_DIR%
    goto :exit_script
)

set "PS_EXE=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if not exist "%PS_EXE%" set "PS_EXE=powershell"

set "TS="
rem 注意：for /f usebackq 的反引号命令若以引号开头，cmd 会剥掉首尾引号导致找不到命令；PS_EXE 路径不含空格，此处不加引号。
for /f "usebackq delims=" %%T in (`%PS_EXE% -NoProfile -Command "Get-Date -Format yyyyMMdd_HHmmss"`) do set "TS=%%T"
if not defined TS set "TS=manual"
set "TRACE_FILE=%PROF_DIR%\BlackRiver_%TS%.utrace"

if /i "%MODE%"=="stress" (
    if not exist "%ENGINE_CMD%" (
        echo [ERROR] 未找到 UnrealEditor-Cmd.exe: %ENGINE_CMD%
        goto :exit_script
    )
) else (
    if not exist "%ENGINE_EXE%" (
        echo [ERROR] 未找到 UnrealEditor.exe: %ENGINE_EXE%
        goto :exit_script
    )
)

echo [INFO] 采集输出文件: %TRACE_FILE%
echo [INFO] 采集通道: cpu,frame,memory,loadtime,bookmark,counters
echo [INFO] 进入游戏后可按 ~ 输入 stat TheCovertWeb / cw.Streaming.DumpStats 查看实时指标

if /i "%MODE%"=="stress" (
    "%ENGINE_CMD%" "%PROJECT_PATH%" ^
        -game -nullrhi -unattended -nosplash -aiwbench -aiwscenario=wp09_stress ^
        -trace=cpu,frame,memory,loadtime,bookmark,counters ^
        -tracefile="%TRACE_FILE%"
) else (
    "%ENGINE_EXE%" "%PROJECT_PATH%" -game -windowed -ResX=1600 -ResY=900 ^
        -trace=cpu,frame,memory,loadtime,bookmark,counters ^
        -tracefile="%TRACE_FILE%"
)
set "RUN_EXIT=%ERRORLEVEL%"
echo [INFO] 采集结束 (Exit=%RUN_EXIT%)，请使用 UnrealInsights.exe 打开：%TRACE_FILE%

:exit_script
if "%~1"=="-pause" set "DO_PAUSE=1"
if "%DO_PAUSE%"=="1" pause
exit /b %RUN_EXIT%
