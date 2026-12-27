# GEMINI.md — TheCovertWeb 云端协作入口

本仓库是私有工程，不是开源项目；放在 GitHub 只是为了让 Gemini 网页版能够访问仓库并协助完成任务，无须按开源项目的标准来规范。

本仓库对外名、内部 Unreal 工程与 C++ 模块名统一为 `TheCovertWeb`（UE 5.9 C++，Windows 单机）。
工程判断与可执行契约以 `AGENTS.md`、`README.md`、`Tests/` 与 `Scripts/` 为准；产品北极星目标、v2 新框架设计总纲（含旧框架清理与迁移路线）及带时间记录的统一待办见 `docs/PROJECT_GOALS.md`、`docs/FRAMEWORK_DESIGN.md` 与 `docs/TODO.md`。

## 云端只读校验（GitHub Actions / Linux 沙箱）

```bash
python -m pip install -r Scripts/requirements-test.txt
python Scripts/audit/audit_content_policy.py
python Scripts/audit/validate_content_packs.py
python Scripts/audit/audit_scene_assets.py --strict
python Scripts/audit/eval_live_llm_contracts.py
python -m pytest -c Scripts/pytest.ini -q Tests
```

本地 UE 无头回归与视觉探针入口（`Scripts/launch/Run_BlackRiver_Benchmark.bat`、`Scripts/launch/Run_BlackRiver_Probe.bat` 及产物路径）见 `README.md` 的「自动化测试与探针」；云端沙箱只执行上面的只读检查，不运行 UE。

## 安全与协作红线

1. 云端/Linux 环境下严禁修改或生成 `*.uasset` / `*.umap` 等 Unreal 二进制资产。
2. 严禁提交 API Key、Token 或本地私钥；本地 LLM 配置仅放在已忽略的 `Config/aiworld_llm.json`。
3. 本地设备只保留唯一远端 `origin`（腾讯工蜂 `git.code.tencent.com`）。
4. 后续本地双机与 AI 协作改动直接在当前共享分支 / `master` 主干提交推进，不再新建 `ai/*`（如 `ai/cw-standardization-refactor`）、`gemini/*` 或 `antigravity/*` 独立分支。
5. 双端同步由 `.github/workflows/sync-tgit.yml` 事件驱动；分叉时停机人工处理，禁止 `--force` 覆写 `master`。
