@echo off
chcp 65001 >nul
setlocal
echo ================================================================
echo   TheCovertWeb v2 黑河商路：十字河湾 (L_BlackRiverTrade)
echo   5 区域商路封锁 / 12 NPC 生态 ^& LLM 原生双通道微树与四抽屉对话
echo ================================================================
echo 【场景分区与核心交互物】:
echo   * 北岸领主哨卡 : 万斯 / 黑尔 / 布拉姆 / 黑河吊桥铁闸(需商路特许状)
echo   * 黑河商队营地 : 奥林 / 罗尔夫(白天) / 托比 / 加雷斯 / 封扣货箱与暗账货台
echo   * 河湾药师棚   : 塞拉 / 莉娜 / 配药台 / 急症退热合剂补给线
echo   * 黑水暗渡码头 : 玛伦 / 克鲁(白天驿集) / 暗渡水门(需渡帮铜牌)
echo   * 河湾中转驿集 : 托马 / 封锁告示 / 驿栈长桌 / 四向路标
echo.
echo 【核心按键与机制】:
echo   [W/A/S/D] 移动   [CapsLock] 步行/慢跑   [C / Ctrl] 潜行蹲伏
echo   [E]       交互/勘验/阅读/对话   [Ctrl+E] 潜行扒窃与栽赃   [1~6] 对话选项
echo   [Tab/I]   背包筹码与属性   [J] 锚点任务日志   [F5] 快速存档   [F9] 快速读档
echo   [F8]      因果遥测看板   [Esc] 逐级返回/暂停
echo   [~ 控制台] cw.SetHour 20 1  快进到黄昏   cw.AdvanceHours 6  跨昼夜验证
echo ================================================================

echo [启动前检查] 正在校验大模型（LLM）API Key 配置...
powershell -NoProfile -ExecutionPolicy Bypass -Command "$cfgPath = Join-Path '%~dp0' 'Config\aiworld_llm.json'; $keys = @($env:CW_LLM_API_KEY); if (Test-Path $cfgPath) { try { $j = Get-Content -Raw -Encoding UTF8 $cfgPath | ConvertFrom-Json; if ($j.api_key) { $keys += [string]$j.api_key } } catch {} }; $keys += $env:OPENAI_API_KEY; $bad = @('sk-your-key-here','your-api-key','your_api_key','replace_me','changeme'); $valid = $false; foreach ($k in $keys) { if (-not [string]::IsNullOrWhiteSpace($k)) { $t = $k.Trim().ToLowerInvariant(); if (($bad -notcontains $t) -and (-not $t.Contains('your-key-here')) -and (-not $t.Contains('your_api_key'))) { $valid = $true; break } } }; if (-not $valid) { exit 2 }"
if errorlevel 1 (
    echo.
    echo ================================================================
    echo   [禁止进入游戏] 未检测到有效的大模型（LLM）API Key！
    echo ================================================================
    echo   《TheCovertWeb》以大模型深度结合为核心玩法，不再提供无 LLM 游玩通道。
    echo   请在启动前任选以下一种方式完成配置后再运行本脚本：
    echo.
    echo   方式 1（推荐）：
    echo     复制 Config\aiworld_llm.json.example 为 Config\aiworld_llm.json
    echo     并将 api_key 替换为真实可用 Key（同步填好 endpoint 与 model）。
    echo.
    echo   方式 2：
    echo     设置系统环境变量 CW_LLM_API_KEY（优先级高于配置文件）。
    echo ================================================================
    if "%~1"=="-pause" pause
    exit /b 1
)
echo [启动前检查] 已检测到有效 LLM API Key，准许启动游戏。

call "%~dp0Scripts\ResolveEngineRoot.bat"
if errorlevel 1 (
    if "%~1"=="-pause" pause
    exit /b 1
)
set "ENGINE_EXE=%UE_ENGINE_ROOT%\Engine\Binaries\Win64\UnrealEditor.exe"
set "ENGINE_CMD=%UE_ENGINE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
set "BUILD_CMD=%UE_ENGINE_ROOT%\Engine\Build\BatchFiles\Build.bat"
set "PROJECT_PATH=%~dp0TheCovertWeb.uproject"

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
        call "%~dp0Scripts\RepairLink.bat"
        if errorlevel 1 (
            echo [ERROR] 构建与链接修复失败，请查看上方编译输出。
            if "%~1"=="-pause" pause
            exit /b 1
        )
    )
)

echo.
echo [启动中] 正在进入《黑河商路：十字河湾》(/Game/World/Maps/L_BlackRiverTrade)...
"%LAUNCH_BIN%" "%PROJECT_PATH%" "/Game/World/Maps/L_BlackRiverTrade" -game -windowed -ResX=1280 -ResY=720 -log
set "LAUNCH_EXIT=%ERRORLEVEL%"
if %LAUNCH_EXIT% NEQ 0 (
    echo.
    echo [提示] 游戏运行异常退出 (ExitCode: %LAUNCH_EXIT%)
    if "%~1"=="-pause" pause
)
exit /b %LAUNCH_EXIT%
