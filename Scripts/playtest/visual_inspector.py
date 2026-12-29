#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
visual_inspector.py — 关键节点自动截图的“画面、界面、镜头与地编找茬”审查器。

支持两种省额度模式：
1. batch（默认，最省额度）：整轮试玩结束后，把留存的关键节点截图按批次对照当时文字局势集中体检；
2. realtime（按需实时）：每当触发关键节点截图（如卡住、新界面打开、新区域进入）时立刻看图反馈。

找茬原则：
- 只报告明显影响体验的问题：地编穿帮/模型悬空穿模/过道堵塞/严重光影异常、UI 排版重叠截断、镜头拍歪或遮挡、账本状态与画面明显不符；
- 忽略极轻微的美术瑕疵或主观审美挑刺。
"""
from __future__ import annotations

import base64
import json
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any

TRIGGER_FOCUS_MAP: dict[str, str] = {
    "zone_or_landmark": "重点检查地编与场景：模型是否悬空或穿模、地面/建筑接缝是否穿帮、过道是否被异常堵塞、光影是否过暗/过曝失真。",
    "stuck_or_path_anomaly": "重点检查碰撞与阻挡：角色前方是否存在明显障碍物、窄道卡死、空气墙、或角色掉入地形/模型内部。",
    "ui_panel_opened": "重点检查界面与镜头：对话窗/商店货架/背包/提示界面是否存在文字重叠、截断、越界遮挡，以及对话过肩镜头是否拍歪或被人物/墙体挡住。",
    "major_state_change": "重点核对账本与画面一致性：开打、倒地、门禁开启、交易结算或通缉变化后，实际画面表现（人物姿态、门体开关、血条/通知/金额）是否与文字局势一致。",
    "walk_random_view": "重点检查步行自然视野下的关卡完备性：远近景地面/水面/远岸是否连续无切断，屋顶/山墙/门窗接缝是否封闭无透光，是否存在悬空/穿模道具、灰盒占位建筑、空气墙或异常光影遮挡。",
    "on_demand": "综合检查当前画面、镜头与界面是否存在明显穿帮、遮挡或布局故障。",
}

VISUAL_SYSTEM_PROMPT = """你是虚幻引擎 5 角色扮演游戏《黑河商路》的实机画面与地编质检员。
请严格对照“当时游戏文字局势”与“实机截图”，只挑出明显影响游玩体验的大问题，忽略微小审美瑕疵。

只关注以下 4 类问题：
1. 地编与场景（level_design）：模型悬空、穿模、地面破洞/穿帮、过道堵塞、严重光影异常；
2. 碰撞与寻路（collision_nav）：明显卡墙、卡在道具堆里、角色悬空或半截埋入地面；
3. 界面排版（ui_layout）：文字重叠、截断、超出边框、按钮被遮挡、黑块/缺失贴图；
4. 镜头与状态一致（camera_or_state）：镜头完全拍歪/被墙体挡死、或文字说门已开/人已倒地/界面已开但画面明显不符。

必须只输出合法 JSON，格式如下：
{
  "overall": "pass" | "has_major_issues",
  "findings": [
    {
      "severity": "P0" | "P1",
      "category": "level_design" | "collision_nav" | "ui_layout" | "camera_or_state",
      "title": "一句话问题标题",
      "evidence": "在图中具体看到什么异常，与文字局势有何冲突",
      "suggested_fix": "简短排查方向"
    }
  ]
}
如果画面基本正常、没有明显大问题，请输出 {"overall": "pass", "findings": []}。
"""


def _encode_image_data_uri(image_path: Path) -> str:
    size_bytes = image_path.stat().st_size
    if size_bytes > 8 * 1024 * 1024:
        raise ValueError(f"截图体积过大 ({size_bytes / (1024 * 1024):.1f}MB > 8MB)，请降低分辨率后重试")
    raw = image_path.read_bytes()
    b64 = base64.b64encode(raw).decode("ascii")
    suffix = image_path.suffix.lower().lstrip(".")
    mime = "image/png" if suffix not in ("jpg", "jpeg", "webp") else f"image/{'jpeg' if suffix == 'jpg' else suffix}"
    return f"data:{mime};base64,{b64}"


def _extract_json_object(text: str) -> dict[str, Any]:
    cleaned = text.strip()
    if cleaned.startswith("```"):
        lines = cleaned.splitlines()
        cleaned = "\n".join(lines[1:-1] if lines and lines[-1].strip().startswith("```") else lines[1:]).strip()
    start = cleaned.find("{")
    end = cleaned.rfind("}")
    if start != -1 and end != -1 and end > start:
        cleaned = cleaned[start : end + 1]
    return json.loads(cleaned)


def build_inspection_item(shot: dict[str, Any], text_frame: str) -> dict[str, Any]:
    trigger = str(shot.get("trigger", "on_demand"))
    return {
        "step_seq": shot.get("step_seq", 0),
        "trigger": trigger,
        "reason": shot.get("reason", ""),
        "focus": TRIGGER_FOCUS_MAP.get(trigger, TRIGGER_FOCUS_MAP["on_demand"]),
        "path": shot.get("path", ""),
        "zone_id": shot.get("zone_id", ""),
        "active_ui": shot.get("active_ui", ""),
        "text_frame_excerpt": text_frame[:700],
    }


def inspect_screenshot_with_vlm(
    item: dict[str, Any],
    *,
    endpoint: str,
    model: str,
    api_key: str,
    timeout_seconds: float = 45.0,
) -> dict[str, Any]:
    """调用支持看图的 OpenAI 兼容接口审查单张关键节点截图。"""
    img_path = Path(str(item.get("path", "")))
    if not img_path.is_file():
        return {
            "status": "missing_file",
            "path": str(img_path),
            "trigger": item.get("trigger", ""),
            "findings": [],
        }

    try:
        data_uri = _encode_image_data_uri(img_path)
    except (OSError, ValueError) as exc:
        return {
            "status": "vlm_error",
            "error": str(exc),
            "path": str(img_path),
            "step_seq": item.get("step_seq", 0),
            "trigger": item.get("trigger", ""),
            "reason": item.get("reason", ""),
            "findings": [],
        }
    user_text = (
        f"触发节点：{item.get('trigger')}（{item.get('reason')}）\n"
        f"检查重点：{item.get('focus')}\n"
        f"当时文字局势：\n{item.get('text_frame_excerpt', '')}"
    )
    payload = {
        "model": model,
        "temperature": 0.1,
        "max_tokens": 900,
        "messages": [
            {"role": "system", "content": VISUAL_SYSTEM_PROMPT},
            {
                "role": "user",
                "content": [
                    {"type": "text", "text": user_text},
                    {"type": "image_url", "image_url": {"url": data_uri}},
                ],
            },
        ],
    }

    headers = {"Content-Type": "application/json"}
    if api_key:
        headers["Authorization"] = f"Bearer {api_key}"
    req = urllib.request.Request(
        endpoint,
        data=json.dumps(payload).encode("utf-8"),
        headers=headers,
        method="POST",
    )

    try:
        with urllib.request.urlopen(req, timeout=timeout_seconds) as resp:
            body = json.loads(resp.read().decode("utf-8"))
        content = body["choices"][0]["message"]["content"]
        if not isinstance(content, str) or not content.strip():
            raise ValueError("看图模型返回了空内容")
        parsed = _extract_json_object(content)
        findings = parsed.get("findings", [])
        if not isinstance(findings, list):
            findings = []
        return {
            "status": "inspected",
            "overall": parsed.get("overall", "pass"),
            "path": str(img_path),
            "step_seq": item.get("step_seq", 0),
            "trigger": item.get("trigger", ""),
            "reason": item.get("reason", ""),
            "findings": findings,
        }
    except urllib.error.HTTPError as exc:
        err_body = ""
        try:
            err_body = exc.read().decode("utf-8", errors="replace")[:400]
        except Exception:
            pass
        return {
            "status": "vlm_error",
            "error": f"HTTP {exc.code}: {err_body or exc.reason}",
            "path": str(img_path),
            "step_seq": item.get("step_seq", 0),
            "trigger": item.get("trigger", ""),
            "reason": item.get("reason", ""),
            "findings": [],
        }
    except (urllib.error.URLError, TimeoutError, KeyError, IndexError, AttributeError, TypeError, ValueError, json.JSONDecodeError) as exc:
        return {
            "status": "vlm_error",
            "error": str(exc),
            "path": str(img_path),
            "step_seq": item.get("step_seq", 0),
            "trigger": item.get("trigger", ""),
            "reason": item.get("reason", ""),
            "findings": [],
        }


def inspect_batch(
    items: list[dict[str, Any]],
    *,
    endpoint: str = "",
    model: str = "",
    api_key: str = "",
    max_images: int = 12,
    timeout_seconds: float = 45.0,
) -> dict[str, Any]:
    """
    对整轮试玩留存的关键节点截图执行集中体检（按触发优先级筛选，控制额度消耗）。
    若未提供看图模型配置，则返回待审查队列，供用户手动或通过 MCP 交由任意多模态模型查看。
    """
    priority = {
        "stuck_or_path_anomaly": 0,
        "major_state_change": 1,
        "ui_panel_opened": 2,
        "zone_or_landmark": 3,
        "on_demand": 4,
    }
    ordered = sorted(items, key=lambda x: (priority.get(str(x.get("trigger", "")), 9), int(x.get("step_seq", 0))))
    selected = ordered[: max(1, max_images)] if ordered else []

    is_local = any(h in endpoint.lower() for h in ("localhost", "127.0.0.1", "0.0.0.0"))
    if not endpoint or not model or (not api_key and not is_local):
        return {
            "mode": "queued_offline",
            "total_captured": len(items),
            "selected_count": len(selected),
            "queue": selected,
            "results": [],
            "major_findings": [],
        }

    results: list[dict[str, Any]] = []
    major_findings: list[dict[str, Any]] = []
    for item in selected:
        res = inspect_screenshot_with_vlm(
            item,
            endpoint=endpoint,
            model=model,
            api_key=api_key,
            timeout_seconds=timeout_seconds,
        )
        results.append(res)
        for finding in res.get("findings", []):
            enriched = dict(finding)
            enriched["screenshot"] = res.get("path", "")
            enriched["step_seq"] = res.get("step_seq", 0)
            enriched["trigger"] = res.get("trigger", "")
            major_findings.append(enriched)

    return {
        "mode": "vlm_batch",
        "total_captured": len(items),
        "selected_count": len(selected),
        "results": results,
        "major_findings": major_findings,
    }
