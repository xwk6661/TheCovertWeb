@echo off
chcp 65001 >nul
setlocal EnableExtensions
for %%I in ("%~dp0..\..") do set "REPO_ROOT=%%~fI\"
set "CONFIG=Shipping"
set "DO_PAUSE=0"
for %%A in (%*) do (
    if /i "%%~A"=="-pause" (
        set "DO_PAUSE=1"
    ) else if /i "%%~A"=="Development" (
        set "CONFIG=Development"
    ) else if /i "%%~A"=="Test" (
        set "CONFIG=Test"
    ) else if /i "%%~A"=="Shipping" (
        set "CONFIG=Shipping"
    ) else (
        echo [WARN] 忽略未知参数: %%~A
    )
)

echo ================================================================
echo   TheCovertWeb Win64 %CONFIG% Build + Cook + Pak/IoStore Archive
echo ================================================================

call "%REPO_ROOT%Scripts\ResolveEngineRoot.bat"
if errorlevel 1 goto :fail_exit

set "RUNUAT=%UE_ENGINE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat"
set "PROJECT_PATH=%REPO_ROOT%TheCovertWeb.uproject"
set "ARCHIVE_DIR=%REPO_ROOT%Saved\ArchivedBuilds\Win64_%CONFIG%"
set "REPORT_DIR=%REPO_ROOT%Saved\BuildReports"
set "REPORT_FILE=%REPORT_DIR%\%CONFIG%BuildSummary.txt"
if not exist "%RUNUAT%" (
    echo [ERROR] 未找到 RunUAT.bat: %RUNUAT%
    goto :fail_exit
)
if not exist "%REPORT_DIR%" mkdir "%REPORT_DIR%"
if errorlevel 1 (
    echo [ERROR] 无法创建报告目录: %REPORT_DIR%
    goto :fail_exit
)

set "PS_EXE=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if not exist "%PS_EXE%" set "PS_EXE=powershell"

set "START_EPOCH="
rem 注意：for /f usebackq 的反引号命令若以引号开头，cmd 会剥掉首尾引号导致找不到命令；PS_EXE 路径不含空格，此处不加引号。
for /f "usebackq delims=" %%S in (`%PS_EXE% -NoProfile -Command "[DateTimeOffset]::UtcNow.ToUnixTimeSeconds()"`) do set "START_EPOCH=%%S"
set "START_TIME=%DATE% %TIME%"

call "%RUNUAT%" BuildCookRun ^
    -project="%PROJECT_PATH%" ^
    -noP4 ^
    -platform=Win64 ^
    -clientconfig=%CONFIG% ^
    -cook ^
    -build ^
    -stage ^
    -pak ^
    -iostore ^
    -compressed ^
    -prereqs ^
    -archive ^
    -archivedirectory="%ARCHIVE_DIR%" ^
    -utf8output
set "UAT_EXIT=%ERRORLEVEL%"

set "END_EPOCH="
for /f "usebackq delims=" %%E in (`%PS_EXE% -NoProfile -Command "[DateTimeOffset]::UtcNow.ToUnixTimeSeconds()"`) do set "END_EPOCH=%%E"
set "END_TIME=%DATE% %TIME%"
set "ELAPSED_SEC=N/A"
if defined START_EPOCH if defined END_EPOCH (
    for /f "usebackq delims=" %%D in (`%PS_EXE% -NoProfile -Command "[int64]$env:END_EPOCH - [int64]$env:START_EPOCH"`) do set "ELAPSED_SEC=%%Ds"
)

"%PS_EXE%" -NoProfile -Command "$lines = @('TheCovertWeb Build Summary', ('Config       : ' + $env:CONFIG), ('EngineRoot   : ' + $env:UE_ENGINE_ROOT), ('ArchiveDir   : ' + $env:ARCHIVE_DIR), ('StartTime    : ' + $env:START_TIME), ('EndTime      : ' + $env:END_TIME), ('ElapsedSec   : ' + $env:ELAPSED_SEC), ('ExitCode     : ' + $env:UAT_EXIT)); if ($env:UAT_EXIT -eq '0' -and (Test-Path -LiteralPath $env:ARCHIVE_DIR)) { $files = @(Get-ChildItem -LiteralPath $env:ARCHIVE_DIR -Recurse -File); $sum = ($files | Measure-Object -Property Length -Sum).Sum; if ($null -eq $sum) { $sum = 0 }; $mb = [math]::Round(($sum / 1MB), 2); $lines += ('TotalFiles   : ' + $files.Count); $lines += ('TotalSizeMB  : ' + $mb + ' MB'); $top = @($files | Where-Object { $_.Extension -in '.pak','.ucas','.utoc','.exe' } | Sort-Object Length -Descending | Select-Object -First 8); $lines += '--- Top Artifacts ---'; foreach ($f in $top) { $lines += ('  ' + [math]::Round($f.Length / 1MB, 2) + ' MB  ' + $f.Name) } }; [System.IO.File]::WriteAllLines($env:REPORT_FILE, [string[]]$lines, (New-Object System.Text.UTF8Encoding($false)))"

if "%UAT_EXIT%"=="0" goto :pkg_ok
echo [FAIL] BuildCookRun 退出码=%UAT_EXIT%
echo [INFO] 请排查 UAT 日志：%APPDATA%\Unreal Engine\AutomationTool\Logs\ 与 %UE_ENGINE_ROOT%\Engine\Programs\AutomationTool\Saved\Logs\Log.txt
goto :pkg_end

:pkg_ok
echo [PASS] 打包完成：%ARCHIVE_DIR%
echo [INFO] 构建报告：%REPORT_FILE%
if exist "%REPORT_FILE%" type "%REPORT_FILE%"

:pkg_end
if "%DO_PAUSE%"=="1" pause
exit /b %UAT_EXIT%

:fail_exit
if "%DO_PAUSE%"=="1" pause
exit /b 1
