# Agent Context Audit

> 2026-12-26 注：本文档为 2026-12-16 历史上下文消融审计定稿记录。自 2026-12-26 起，仓库在 `docs/` 下正式维护三份精简核心文档：[PROJECT_GOALS.md](PROJECT_GOALS.md)（项目目标与预期）、[FRAMEWORK_DESIGN.md](FRAMEWORK_DESIGN.md)（v2 架构总纲与旧框架清理路线）与 [TODO.md](TODO.md)（带时间记录的统一待办），并同步纳入仓库策略白名单。
> 2026-12-19 注：本仓库是私有工程（非开源项目，GitHub 仅用于让 Gemini 网页版访问并协助完成任务），根目录已精简：测试配置迁至 `Scripts/pytest.ini` 与 `Scripts/requirements-test.txt`，原根目录 `docs_audit_inventory.csv` 迁至 `docs/agent_context_inventory.csv`，不再保留 `LICENSE`。同日已加入黑河商路数据契约测试、`blackriver_trade` 无头基准套件与 11 机位探针（含 UI 截图与 NPC 健康检查），并对 `bShowUI`/对话机位切换做了回归锁定。以下字节数与文件计数为 2026-12-16 审计时点快照。

Date: 2026-12-16. Scope: root agent instructions, repository Markdown under `docs/A_*`,
`docs/B_*`, `docs/UI_Overhaul_v3`, and `.workbuddy/memory`. There are no repository `SKILL.md`
files or Cursor rule files; the global Codex skills were not treated as repository text.

## Inventory

`docs/agent_context_files.csv` records every file, original bytes, current bytes, active status,
and which ablation conditions contained it. `docs/agent_context_statements.csv` classifies all
6,452 nonempty original statements (markdown fences excluded). Removed originals are retained under
`docs/Z_历史归档/agent_context_2026-12-16/` where an exact copy was recoverable.

| Class | Statements | Disposition |
| :--- | ---: | :--- |
| Duplicate code, type, schema, or command | 2,796 | Removed from active context; source, parser, or test remains authoritative. |
| Mechanically enforceable | 278 | Converted to tests, validator rules, CI, or source-contract checks; prose removed. |
| Subjective judgment | 3,378 | Kept only where the blind run showed value; otherwise removed. |

The original active text was 833,920 bytes across 44 files. Active instruction text is now 1,392
bytes across two files: `AGENTS.md` and the root `README.md`. `docs/agent_context_removed_files.csv`
records all 41 removed Markdown paths. All 41 are preserved under
`docs/Z_历史归档/agent_context_2026-12-16/`, totaling 708,688 bytes; that archive is excluded from
active context and from the ablation. Twenty-nine match the original inventory exactly. The other
twelve are complete Git-history snapshots whose bytes differ from the inventory estimate and are
marked `git_history_snapshot`, with their actual archive bytes and hashes recorded separately.

## Executable replacements

- `Tests/test_content_contracts.py` and `Tests/test_source_contracts.py` parse C++ enums and
  verify content-pack and proposal shapes against them.
- `Tests/test_protocol_regressions.py` covers the repeated task-2 failure mode: omitted optional
  predicate groups are legal, while malformed groups and missing dynamic completion groups fail.
- `Tests/test_repository_policy.py` constrains active Markdown links, encoding, engine version,
  launcher behavior, and the empty set of engineering prose pointers.
- `Scripts/ci.ps1` runs compilation, strict content validation, the validator selftest, the context
  inventory, scene-asset checks, and pytest. `.github/workflows/validate.yml` invokes the same
  script.

## Preregistered ablation

The contract, tasks, stress probes, judge rubric, and elimination rule are in
`docs/ABLATION_PREREGISTRATION.md`. Each condition/task was run three times in an isolated copy;
the 18 scored runs used opaque workspace names, a clean baseline commit, an executor
(`group/deepseek`), and a different blinded judge (`minimax-code/MiniMax-M4`).

| Task | A median | B median | C median |
| :--- | ---: | ---: | ---: |
| Task 1: content-pack extension | 20/20 | 17/20 | 20/20 |
| Task 2: validator repair | 1/20 | 1/20 | 1/20 |
| All six runs | **18.0** | **17.0** | **11.0** |
| Automated probes | **11.5/12** | **11.0/12** | **6.5/12** |

The preregistered rule required a `+2` median advantage. A did not beat B, so all A-only text was
removed. B beat C, but the rule also required a task-specific pointer to pass its corresponding
stress probes. The three pointers were opened in task 2, yet every task-2 run timed out or failed
its malformed-input probes. They were therefore removed too; only the root `README.md` and
`AGENTS.md` survive. The judge saw only the prompt, sanitized diff, and automated result; a
transcript scan found zero condition-label leaks.

## What helped and what hurt

- Task 1 was already solvable from the executable tree: C had the same perfect median as A, and B
  was two points lower because two runs failed repository tests. No retained document earned its
  context budget there.
- Task 2 was not solved by additional prose. A's best run reached 16/20, B's best 17/20, but the
  medians stayed at 1/20 because the other runs timed out or left an empty diff. The useful
  artifact was the failing test/validator feedback, not the documentation.
- The three task-specific pointers were opened in task 2 but did not pass the corresponding stress
  probes. Under the preregistered rule they earned no retention, so they were removed.
- `AGENTS.md` was never opened in any counted transcript. Its five remaining bullets are kept
  only as explicitly subjective scope guards; they cannot be encoded without inventing intent.
  The blind run provides no evidence that they improved either task.

## Surviving text

`AGENTS.md` (664 bytes) keeps five judgment calls: how to decide between prose and executable
contracts, what counts as capability evidence, how to resolve drift, how narrow a change should
be, and what kind of complexity to prefer. The root README (728 bytes) identifies the project and
the executable check entry point; its command block and source map duplicate executable files. It
was opened in both A and B runs. `AGENTS.md` was never opened, so the README is the only surviving
text with observed use.

## Never opened

The following active-at-the-time paths were never opened in any A or B transcript:

`AGENTS.md`, `docs/README.md`, both `docs/A_人类导读` files, `docs/B_工程规约/04_Step2_...`,
`docs/B_工程规约/05_关卡内容...`, `docs/B_工程规约/regression-archives/README.md`, and all four
`.workbuddy/memory/*.md` files. Their Markdown was removed from active context; the regression JSON
and UI manifest data were restored because they are data, not agent prose. The three `09`/`10`/`11`
pointers were opened, but failed the preregistered stress-probe test and were removed as well.
No repository `SKILL.md` or Cursor rule file was present, so none was counted or opened.

## Reproduction

```powershell
python Scripts/audit/audit_agent_context.py
python docs/ablation/run_matrix.py --jobs 3
python docs/ablation/run_judges.py --jobs 3
python docs/ablation/summarize.py
```

Raw workspaces, diffs, transcripts, judge outputs, and the scorecard are under
`_archive_local/agent_context_ablation/formal_2026-12-16/`. Preflight failures are separated under
`_archive_local/agent_context_ablation/preflight_artifacts/` and are not counted. The complete
scorecard is `_archive_local/agent_context_ablation/formal_2026-12-16/scorecard.csv`.
