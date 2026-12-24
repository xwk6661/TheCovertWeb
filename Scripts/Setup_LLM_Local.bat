@echo off
chcp 65001 >nul
setlocal

echo ========================================================
echo  TheCovertWeb 本地 LLM 配置初始化向导
echo ========================================================
echo.

if not exist "TheCovertWeb.uproject" (
    echo [错误] 请将本交接包解压并覆盖到 TheCovertWeb 仓库根目录后再运行本脚本。
    pause
    exit /b 1
)

if exist "Config\aiworld_llm.json" (
    echo [提示] 检测到已存在 Config\aiworld_llm.json，未做覆盖。
    echo       如需重新初始化，请先手动备份或删除 Config\aiworld_llm.json。
) else (
    copy /Y "Config\aiworld_llm.gemini.template.json" "Config\aiworld_llm.json" >nul
    echo [已生成] Config\aiworld_llm.json（默认模板：Google AI Studio / gemini-3.5-flash-lite）
    echo.
    echo 请现在用记事本或 IDE 打开 Config\aiworld_llm.json，将 api_key 替换为你自己的 Key。
    echo 填好保存后按任意键运行双管线连通性自检...
    pause >nul
)

echo.
echo [自检] 正在测试 Pipeline B 与 Pipeline A...
python Scripts\verify_llm_endpoint.py --config Config\aiworld_llm.json
echo.
pause
