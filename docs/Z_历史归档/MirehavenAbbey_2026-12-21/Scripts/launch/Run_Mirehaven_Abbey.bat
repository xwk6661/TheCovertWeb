@echo off
chcp 65001 >nul
setlocal
for %%I in ("%~dp0..\..") do set "REPO_ROOT=%%~fI\"
echo ================================================================
echo   TheCovertWeb [Step 2] 黑盐修道院：雾锁驿站 (L_MirehavenAbbey)
echo   7-Slot 通用语义交互 ^& 双层状态博弈独立窗口 (1280x720)
echo ================================================================
echo 【场景分区与核心交互物】:
echo   * 大堂 (Zone_GreatHall)   : 告示牌 / 信使遗体 / 大堂壁炉(焚毁密匣) / 维尔 / 院长
echo   * 草药地窖 (Zone_Cellar)  : 药商涅拉(鉴毒/开锁器/假诊断书) / 私酒账本 / 地窖铁栅(需潜行)
echo   * 马厩与书房 (Zone_Yard)  : 商队领队多恩(交易/诱饵掉包/跨NPC挑拨) / 书房门与保险柜
echo.
echo 【核心按键与机制】:
echo   [W/A/S/D] 移动   [CapsLock] 步行/慢跑   [C / Ctrl] 潜行蹲伏 (过通风口 / 绕背塞物)
echo   [E]       交互/勘验/阅读/对话 (面向NPC进入 通用筹码组合盘：意图 + 0~2筹码 + 目标)
echo   [Ctrl+E]  潜行绕背接近 NPC 扒窃或切换 [潜行塞入/栽赃 (Plant)] 标签页
echo   [Tab/I]   查看背包筹码与属性   [Esc] 取消异步沉吟或打开暂停菜单
echo   [J]       完整任务图谱   [F5] 快速存档   [F9] 快速读档   [F8] 因果遥测
echo   [~ 控制台] cw.Cognitive.Mode 0=LiveLLM / 1=DeterministicUtility / 2=RecordedReplay
echo   [~ 控制台] cw.SetHour 20 1  快进到黄昏   cw.AdvanceHours 6  跨昼夜验证
echo ================================================================

call "%REPO_ROOT%Scripts\ResolveEngineRoot.bat"
if errorlevel 1 exit /b 1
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
    )
)

echo.
echo [启动中] 正在进入《黑盐修道院：雾锁驿站》(/Game/World/Maps/L_MirehavenAbbey)...
"%LAUNCH_BIN%" "%PROJECT_PATH%" "/Game/World/Maps/L_MirehavenAbbey" -game -windowed -ResX=1280 -ResY=720 -log
if %ERRORLEVEL% NEQ 0 (
    echo.
    echo [提示] 游戏运行异常退出 (ExitCode: %ERRORLEVEL%)
    if "%~1"=="-pause" pause
)
