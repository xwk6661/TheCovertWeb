@echo off
chcp 65001 >nul
setlocal
for %%I in ("%~dp0..\..") do set "REPO_ROOT=%%~fI\"
echo ================================================================
echo   TheCovertWeb 实机智能体模拟玩家试玩 (L_BlackRiverTrade)
echo   已启用非侵入式试玩桥接 (-cwliveplaytest) 与四类关键节点自动截图
echo ================================================================
echo.
echo [说明] 游戏本体 LLM 生态继续沿用仓库既有 Config\aiworld_llm.json / CW_LLM_API_KEY。
echo [说明] 本次新增的「实机试玩操控端」无需再额外配置任何第三方 API 或 MCP：
echo         进入黑河商路后，本地智能体读 Scripts\playtest\AGENT_PROMPT.md
echo         直接用 python Scripts\playtest\playtest_cli.py 开玩并用子代理看图即可。
echo.

echo [启动前检查] 正在校验游戏本体大模型（LLM）API Key 配置...
set "_CW_ROOT=%REPO_ROOT%"
powershell -NoProfile -ExecutionPolicy Bypass -Command "$cfgPath = Join-Path $env:_CW_ROOT 'Config\aiworld_llm.json'; $keys = @($env:CW_LLM_API_KEY); if (Test-Path $cfgPath) { try { $j = Get-Content -Raw -Encoding UTF8 $cfgPath | ConvertFrom-Json; if ($j.api_key) { $keys += [string]$j.api_key } } catch {} }; $keys += $env:OPENAI_API_KEY; $bad = @('sk-your-key-here','your-api-key','your_api_key','replace_me','changeme'); $valid = $false; foreach ($k in $keys) { if (-not [string]::IsNullOrWhiteSpace($k)) { $t = $k.Trim().ToLowerInvariant(); if (($bad -notcontains $t) -and (-not $t.Contains('your-key-here')) -and (-not $t.Contains('your_api_key'))) { $valid = $true; break } } }; if (-not $valid) { exit 2 }"
if errorlevel 1 (
    echo.
    echo [禁止进入游戏] 未检测到游戏本体所需的有效大模型（LLM）API Key！
    echo 请保持使用项目原有方式：复制 Config\aiworld_llm.json.example 为 Config\aiworld_llm.json 并填入有效 Key，
    echo 或设置系统环境变量 CW_LLM_API_KEY。
    if "%~1"=="-pause" pause
    exit /b 1
)
echo [启动前检查] 已检测到游戏本体 LLM API Key。

call "%REPO_ROOT%Scripts\ResolveEngineRoot.bat"
if errorlevel 1 (
    if "%~1"=="-pause" pause
    exit /b 1
)
set "ENGINE_EXE=%UE_ENGINE_ROOT%\Engine\Binaries\Win64\UnrealEditor.exe"
set "ENGINE_CMD=%UE_ENGINE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
set "BUILD_CMD=%UE_ENGINE_ROOT%\Engine\Build\BatchFiles\Build.bat"
set "PROJECT_PATH=%REPO_ROOT%TheCovertWeb.uproject"

if exist "%ENGINE_EXE%" (
    set "LAUNCH_BIN=%ENGINE_EXE%"
) else (
    set "LAUNCH_BIN=%ENGINE_CMD%"
)

if not exist "%LAUNCH_BIN%" (
    echo [ERROR] Unreal Engine executable not found at %LAUNCH_BIN%
    if "%~1"=="-pause" pause
    exit /b 1
)

tasklist /FI "IMAGENAME eq UnrealEditor.exe" 2>NUL | find /I /N "UnrealEditor.exe">NUL
if "%ERRORLEVEL%"=="0" (
    echo [提示] 虚幻引擎编辑器正在运行，跳过离线编译。
) else (
    echo [自动构建] 正在核对并增量编译最新 C++ 源码...
    call "%BUILD_CMD%" TheCovertWebEditor Win64 Development -project="%PROJECT_PATH%" -WaitMutex -NoHotReload
    if errorlevel 1 (
        echo [修复] 命中 UBT 导入库工艺缺陷，执行 RepairLink ...
        call "%REPO_ROOT%Scripts\RepairLink.bat"
        if errorlevel 1 (
            echo [ERROR] 构建与链接修复失败，请查看上方编译输出。
            if "%~1"=="-pause" pause
            exit /b 1
        )
    )
)

echo.
echo [启动中] 正在以实机试玩桥接模式启动《黑河商路：十字河湾》...
echo [桥接目录] %REPO_ROOT%Saved\TheCovertWeb\LivePlaytest
"%LAUNCH_BIN%" "%PROJECT_PATH%" "/Game/World/Maps/L_BlackRiverTrade" -game -windowed -ResX=1280 -ResY=720 -cwliveplaytest -log
set "LAUNCH_EXIT=%ERRORLEVEL%"
if %LAUNCH_EXIT% NEQ 0 (
    echo.
    echo [提示] 游戏运行异常退出 (ExitCode: %LAUNCH_EXIT%)
    if "%~1"=="-pause" pause
)
exit /b %LAUNCH_EXIT%
