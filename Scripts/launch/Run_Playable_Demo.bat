@echo off
chcp 65001 >nul
setlocal
for %%I in ("%~dp0..\..") do set "REPO_ROOT=%%~fI\"
echo ================================================================
echo   TheCovertWeb [Step 1] 北门哨卡城镇沙盒与类魂战斗 (L_Town)
echo   启动独立窗口化体验 (1280x720)
echo ================================================================
echo 【类魂格斗与解剖学判定 (Souls-Like Combat)】:
echo   [Q / 鼠标中键]  目标锁定 (Lock-On): 镜头自适应对准前锋敌人，切换八向平移
echo   [鼠标微滑]      左右切换锁定目标 (Cycle Targets)
echo   [鼠标左键]      徒手连招 (直拳 25 -^> 勾拳 30 -^> 飞踢 45): 消耗精力，开局首击 100%% 直拳无武器残留
echo   [X 键]          霸体蓄力重拳 (Heavy Attack): 消耗精力，高额削韧破防
echo   [V 键]          升龙回旋踢战技 (Unarmed Art): 消耗精力，霸体腾空飞踢
echo   [鼠标右键 按住] 格挡架势 (Block): 徒手格挡减免伤害，受击抵扣精力槽
echo   [F 键]          极速弹反/招架 (Parry): 受击瞬间反震敌人，触发弹刀破防
echo   [空格 / Alt]    战术滑步闪避 (Dodge Roll / Dash): 0.35s 无敌帧，中断后摇位移
echo.
echo 【系统与角色交互】:
echo   [W/A/S/D] 角色移动控制 (锁定状态下为环绕敌人的八向平移)
echo   [CapsLock]切换移动步态 (沉稳步行 200cm/s ^<--^> 标准慢跑 480cm/s)
echo   [C/Ctrl]  切换潜行姿态 (顺滑过渡动作下蹲/站起，纯空手半蹲待机与行走，绕背扒窃)
echo   [E]       准星拾取地面道具 / 对准生者开启对话博弈 / 潜行绕背扒窃 / 搜刮战利品
echo   [1/2/3]   对话模式下选择交涉方案
echo   [Tab/I/K] 开启老滚式属性与随身行囊面板 (SPECIAL 属性/技能加点与羊皮纸书信阅读)
echo   [Esc]     系统暂停菜单 (存档/读档/行囊/设置)
echo   [N]       切换NPC视野与感知范围可视化 (青色=视锥/黄色=听觉圈/绿红=视线射线)
echo   [F9]      快捷快速读取最新存档
echo ----------------------------------------------------------------
echo 【核心机制提示】:
echo   1. 屏幕左下方实时展示：[生命值]、[AP点数]、[精力值(绿)]、[架势条(黄)] 与动作状态角标
echo   2. 锁定敌人时其胸口将显示金色 [◆ 锁定] 准星，屏幕顶端罗盘下方显示其血条与架势条
echo   3. 解剖学立体扫掠：拳脚招式均基于手部拳峰与脚尖骨骼解剖学 Sweep 检测，拒绝拖尾光效假碰撞！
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
    echo [提示] 虚幻引擎编辑器正在运行中，跳过离线DLL构建（若改动了C++代码请在编辑器内按 Ctrl+Alt+F11 热重载）。
) else (
    echo [自动构建] 编辑器已关闭，正在检查并增量编译最新 C++ 源码以更新 DLL...
    call "%BUILD_CMD%" TheCovertWebEditor Win64 Development "%PROJECT_PATH%" -WaitMutex
)

echo.
echo [启动中] 正在启动独立测试视口 (L_Town 城镇微型系统沙盒)...
"%LAUNCH_BIN%" "%PROJECT_PATH%" "/Game/World/Maps/L_Town" -game -windowed -ResX=1280 -ResY=720 -log
if %ERRORLEVEL% NEQ 0 (
    echo.
    echo [提示] 游戏运行异常退出 (ExitCode: %ERRORLEVEL%)
    if "%~1"=="-pause" pause
)
