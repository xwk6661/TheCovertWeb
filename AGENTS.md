# Agent Judgment Calls

这本质不是一个开源项目：放在 GitHub 只是为了让 Gemini 网页版能够访问并协助完成任务，无须按开源项目的标准来规范。

Executable code, generated artifacts, and tests are the repository's contracts.

- Add prose only for judgment code cannot express; encode recurring rules as checks or tests.
- Evidence is an implementation path plus an executable check, never a document.
- If behavior and prose disagree, fix the executable contract and regenerate or delete the text.
- Keep changes narrow; preserve unrelated contracts, data, and user work.
- Work directly on `master`; do not create `ai/*` side branches such as `ai/cw-standardization-refactor`.
- Run only traditional gatekeeping tests by default; run `docs/BLACKBOX_SIM_TEST_GUIDE.md` only when explicitly requested.
- Keep C++ architecture gates green (`audit_scene_assets.py --strict` 11 gates & `Tests/test_architecture_contracts.py`).
