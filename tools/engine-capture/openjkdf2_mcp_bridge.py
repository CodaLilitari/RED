#!/usr/bin/env python3
"""Stdlib-only JSON-RPC stdio bridge from RED verification plans to OpenJKDF2 MCP 1.3.0."""
from __future__ import annotations

import argparse
import contextlib
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
from typing import Any
import zlib

RECEIPT_FORMAT = "red-openjkdf2-verify-receipt-v1"
SUPPORTED_PRESETS = ("classic", "modern", "ultra", "pathtrace")
DEFAULT_PROTOCOL_VERSION = "2025-03-26"
MAX_IMAGE_BYTES = 32 * 1024 * 1024


class BridgeError(RuntimeError):
    """Structured error raised by the OpenJKDF2 MCP bridge."""


def _sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        while True:
            chunk = stream.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def _paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def _decode_png_rgb_metrics(data: bytes) -> dict[str, Any]:
    """Decode an 8-bit RGB/RGBA/Grayscale PNG using stdlib zlib and compute luma metrics."""
    if len(data) < 33 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise BridgeError("Invalid PNG signature")
    pos = 8
    width = 0
    height = 0
    bit_depth = 0
    color_type = -1
    idat_parts: list[bytes] = []
    while pos + 12 <= len(data):
        length = struct.unpack(">I", data[pos : pos + 4])[0]
        ctype = data[pos + 4 : pos + 8]
        chunk_start = pos + 8
        chunk_end = chunk_start + length
        if chunk_end + 4 > len(data):
            raise BridgeError("Truncated PNG chunk")
        chunk = data[chunk_start:chunk_end]
        pos = chunk_end + 4
        if ctype == b"IHDR":
            if length != 13:
                raise BridgeError("Invalid PNG IHDR length")
            width, height, bit_depth, color_type, comp, filt, interlace = struct.unpack(">IIBBBBB", chunk)
            if comp != 0 or filt != 0 or interlace != 0:
                raise BridgeError("Unsupported PNG compression/filter/interlace mode")
        elif ctype == b"IDAT":
            idat_parts.append(chunk)
        elif ctype == b"IEND":
            break

    if width <= 0 or height <= 0 or bit_depth != 8:
        raise BridgeError(f"Unsupported PNG format: {width}x{height} depth={bit_depth}")
    bpp_map = {0: 1, 2: 3, 6: 4}
    if color_type not in bpp_map:
        raise BridgeError(f"Unsupported PNG color_type={color_type}")
    bpp = bpp_map[color_type]
    stride = width * bpp
    expected_raw = height * (1 + stride)
    raw = zlib.decompress(b"".join(idat_parts))
    if len(raw) < expected_raw:
        raise BridgeError("Decompressed PNG payload is shorter than expected")

    prev = bytearray(stride)
    luma_sum = 0.0
    non_black = 0
    offset = 0
    for _ in range(height):
        filt = raw[offset]
        offset += 1
        row = bytearray(raw[offset : offset + stride])
        offset += stride
        if filt == 1:
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
        elif filt == 2:
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif filt == 3:
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + ((left + prev[i]) >> 1)) & 0xFF
        elif filt == 4:
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                up = prev[i]
                up_left = prev[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + _paeth(left, up, up_left)) & 0xFF
        elif filt != 0:
            raise BridgeError(f"Unknown PNG filter type {filt}")

        if bpp == 1:
            for i in range(width):
                v = row[i]
                luma_sum += v
                if v > 0:
                    non_black += 1
        else:
            for i in range(0, stride, bpp):
                r = row[i]
                g = row[i + 1]
                b = row[i + 2]
                luma_sum += 0.2126 * r + 0.7152 * g + 0.0722 * b
                if r or g or b:
                    non_black += 1
        prev = row

    pixels = width * height
    return {
        "width": width,
        "height": height,
        "meanLuma8": round(luma_sum / float(pixels), 4),
        "allBlack": non_black == 0,
        "nonBlackPixelRatio": round(non_black / float(pixels), 6),
        "sha256": _sha256_bytes(data),
    }


def _decode_ppm_metrics(data: bytes) -> dict[str, Any]:
    """Decode a binary P6 PPM image and compute luma metrics."""
    if not data.startswith(b"P6"):
        raise BridgeError("Unsupported PPM header (expected P6)")
    idx = 2
    tokens: list[bytes] = []
    n = len(data)
    while len(tokens) < 3 and idx < n:
        ch = data[idx : idx + 1]
        if ch in b" \t\r\n":
            idx += 1
            continue
        if ch == b"#":
            nl = data.find(b"\n", idx)
            idx = n if nl < 0 else nl + 1
            continue
        start = idx
        while idx < n and data[idx : idx + 1] not in b" \t\r\n#":
            idx += 1
        tokens.append(data[start:idx])
    if len(tokens) != 3:
        raise BridgeError("Truncated PPM header")
    width = int(tokens[0])
    height = int(tokens[1])
    maxval = int(tokens[2])
    if width <= 0 or height <= 0 or maxval != 255:
        raise BridgeError(f"Unsupported PPM geometry {width}x{height} maxval={maxval}")
    if idx < n and data[idx : idx + 1] in b" \t\r\n":
        idx += 1
    needed = width * height * 3
    if idx + needed > n:
        raise BridgeError("Truncated PPM pixel payload")
    payload = data[idx : idx + needed]
    luma_sum = 0.0
    non_black = 0
    for i in range(0, needed, 3):
        r = payload[i]
        g = payload[i + 1]
        b = payload[i + 2]
        luma_sum += 0.2126 * r + 0.7152 * g + 0.0722 * b
        if r or g or b:
            non_black += 1
    pixels = width * height
    return {
        "width": width,
        "height": height,
        "meanLuma8": round(luma_sum / float(pixels), 4),
        "allBlack": non_black == 0,
        "nonBlackPixelRatio": round(non_black / float(pixels), 6),
        "sha256": _sha256_bytes(data),
    }


def inspect_image_luma(path: Path) -> dict[str, Any]:
    """Compute exact width, height, meanLuma8, allBlack, and SHA-256 for a PNG or PPM file."""
    size = path.stat().st_size
    if size <= 0 or size > MAX_IMAGE_BYTES:
        raise BridgeError(f"Image size out of bounds ({size} bytes): {path}")
    data = path.read_bytes()
    if data[:8] == b"\x89PNG\r\n\x1a\n":
        return _decode_png_rgb_metrics(data)
    if data[:2] == b"P6":
        return _decode_ppm_metrics(data)
    raise BridgeError(f"Unsupported image format: {path}")


def _stop_process_group(child: subprocess.Popen[bytes] | None, grace: float = 3.0) -> None:
    if child is None:
        return
    if child.poll() is not None:
        return
    try:
        os.killpg(child.pid, signal.SIGTERM)
    except (ProcessLookupError, PermissionError, AttributeError):
        try:
            child.terminate()
        except OSError:
            pass
    deadline = time.monotonic() + grace
    while time.monotonic() < deadline:
        if child.poll() is not None:
            return
        time.sleep(0.02)
    try:
        os.killpg(child.pid, signal.SIGKILL)
    except (ProcessLookupError, PermissionError, AttributeError):
        try:
            child.kill()
        except OSError:
            pass
    try:
        child.wait(timeout=3.0)
    except subprocess.TimeoutExpired:
        pass


class StdioMcpClient:
    """Minimal JSON-RPC 2.0 NDJSON stdio client for OpenJKDF2 MCP servers."""

    def __init__(
        self,
        server_cmd: list[str],
        *,
        env: dict[str, str] | None = None,
        cwd: Path | None = None,
    ) -> None:
        self._cmd = list(server_cmd)
        self._env = env
        self._cwd = cwd
        self._proc: subprocess.Popen[bytes] | None = None
        self._next_id = 1
        self.server_info: dict[str, Any] = {}
        self.tools: dict[str, dict[str, Any]] = {}

    def __enter__(self) -> "StdioMcpClient":
        self.start()
        return self

    def __exit__(self, _exc_type: Any, _exc: Any, _tb: Any) -> None:
        self.close()

    def start(self) -> None:
        self._proc = subprocess.Popen(
            self._cmd,
            cwd=str(self._cwd) if self._cwd is not None else None,
            env=self._env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            start_new_session=True,
        )
        init_res = self._request(
            "initialize",
            {
                "protocolVersion": DEFAULT_PROTOCOL_VERSION,
                "capabilities": {},
                "clientInfo": {"name": "red-openjkdf2-mcp-bridge", "version": "1.0.0"},
            },
        )
        if isinstance(init_res, dict):
            self.server_info = dict(init_res.get("serverInfo") or {})
        self._notify("notifications/initialized", {})
        listed = self._request("tools/list", {})
        if isinstance(listed, dict) and isinstance(listed.get("tools"), list):
            for entry in listed["tools"]:
                if isinstance(entry, dict) and isinstance(entry.get("name"), str):
                    self.tools[entry["name"]] = entry

    def close(self) -> None:
        proc = self._proc
        self._proc = None
        if proc is None:
            return
        try:
            if proc.stdin is not None and not proc.stdin.closed:
                proc.stdin.close()
        except OSError:
            pass
        try:
            proc.wait(timeout=3.0)
        except subprocess.TimeoutExpired:
            _stop_process_group(proc)
        finally:
            for stream in (proc.stdout, proc.stderr):
                if stream is not None:
                    try:
                        stream.close()
                    except OSError:
                        pass

    def _send(self, payload: dict[str, Any]) -> None:
        if self._proc is None or self._proc.stdin is None:
            raise BridgeError("MCP process is not running")
        line = json.dumps(payload, separators=(",", ":"), allow_nan=False).encode("utf-8") + b"\n"
        self._proc.stdin.write(line)
        self._proc.stdin.flush()

    def _notify(self, method: str, params: dict[str, Any]) -> None:
        self._send({"jsonrpc": "2.0", "method": method, "params": params})

    def _request(self, method: str, params: dict[str, Any]) -> Any:
        if self._proc is None or self._proc.stdout is None:
            raise BridgeError("MCP process is not running")
        req_id = self._next_id
        self._next_id += 1
        self._send({"jsonrpc": "2.0", "id": req_id, "method": method, "params": params})
        while True:
            raw = self._proc.stdout.readline()
            if not raw:
                stderr_tail = ""
                if self._proc.stderr is not None:
                    try:
                        stderr_tail = self._proc.stderr.read(4096).decode("utf-8", errors="replace").strip()
                    except OSError:
                        pass
                raise BridgeError(f"MCP server closed stdout while waiting for {method}: {stderr_tail}")
            stripped = raw.strip()
            if not stripped:
                continue
            try:
                msg = json.loads(stripped.decode("utf-8"))
            except (UnicodeDecodeError, ValueError) as exc:
                raise BridgeError(f"Invalid JSON-RPC response from MCP server: {exc}") from exc
            if msg.get("id") != req_id:
                continue
            if "error" in msg and msg["error"] is not None:
                err = msg["error"]
                raise BridgeError(f"MCP JSON-RPC error ({err.get('code')}): {err.get('message')}")
            return msg.get("result")

    def tool_supports_arg(self, tool_name: str, arg_name: str) -> bool:
        spec = self.tools.get(tool_name)
        if not isinstance(spec, dict):
            return False
        schema = spec.get("inputSchema")
        if not isinstance(schema, dict):
            return False
        props = schema.get("properties")
        return isinstance(props, dict) and arg_name in props

    def call_tool(self, tool_name: str, arguments: dict[str, Any]) -> dict[str, Any]:
        result = self._request("tools/call", {"name": tool_name, "arguments": arguments})
        if not isinstance(result, dict):
            raise BridgeError(f"Unexpected non-object tools/call result for {tool_name}")
        structured = result.get("structuredContent")
        if isinstance(structured, dict):
            payload = dict(structured)
        else:
            payload = {}
            for block in result.get("content") or []:
                if isinstance(block, dict) and block.get("type") == "text":
                    try:
                        parsed = json.loads(block.get("text", ""))
                        if isinstance(parsed, dict):
                            payload = parsed
                            break
                    except ValueError:
                        payload = {"rawText": block.get("text", "")}
        if result.get("isError"):
            payload.setdefault("ok", False)
            payload["mcpIsError"] = True
        return payload


def _is_sha256_hex(value: Any) -> bool:
    if not isinstance(value, str) or len(value) != 64:
        return False
    return all(c in "0123456789abcdefABCDEF" for c in value)


def _is_jkgm_upload_ok(record: dict[str, Any]) -> bool:
    """Return True only when a RENDERPROBE_JKGM_UPLOAD record reports success."""
    status = record.get("status")
    if isinstance(status, str) and status.strip():
        return status.strip().lower() == "uploaded"
    uploaded = record.get("uploaded")
    if isinstance(uploaded, bool):
        return uploaded
    return False


def grade_verification_receipt(
    shots: list[dict[str, Any]],
    jkgm_uploads: list[dict[str, Any]],
    *,
    min_mean_luma8: float = 2.0,
    require_sha256: bool = True,
    require_non_black: bool = True,
    require_distinct_presets: bool = False,
    min_expected_jkgm_uploads: int = 0,
    render_probe_results: list[dict[str, Any]] | None = None,
    network_graphics_results: list[dict[str, Any]] | None = None,
    extra_warnings: list[str] | None = None,
) -> dict[str, Any]:
    """Grade captured shot, JKGM upload, render_probe, and network_graphics receipts."""
    failures: list[str] = []
    warnings: list[str] = list(extra_warnings or [])
    passed_shots = 0
    all_black_shots = 0
    missing_sha256_shots = 0

    if not shots:
        failures.append("Verification receipt contains zero shots.")

    by_name: dict[str, list[dict[str, Any]]] = {}
    for shot in shots:
        name = str(shot.get("name", "<unnamed>"))
        preset = str(shot.get("preset", "classic"))
        by_name.setdefault(name, []).append(shot)
        shot_ok = bool(shot.get("ok", False))
        if not shot_ok:
            failures.append(f"Shot '{name}' ({preset}) failed: {shot.get('error', 'unknown error')}")
            continue
        is_black = bool(shot.get("allBlack", False))
        luma = shot.get("meanLuma8")
        if is_black or (isinstance(luma, (int, float)) and float(luma) < min_mean_luma8):
            all_black_shots += 1
            if require_non_black:
                failures.append(f"Shot '{name}' ({preset}) rendered black or below meanLuma8 threshold ({luma}).")
                continue
        has_hash = _is_sha256_hex(shot.get("pngSha256")) or _is_sha256_hex(shot.get("ppmSha256"))
        if require_sha256 and not has_hash:
            missing_sha256_shots += 1
            failures.append(f"Shot '{name}' ({preset}) missing valid 64-hex SHA-256 digest.")
            continue
        passed_shots += 1

    preset_pairs_checked = 0
    identical_preset_pairs = 0
    for name in sorted(by_name):
        group = by_name[name]
        for i in range(len(group)):
            for j in range(i + 1, len(group)):
                a = group[i]
                b = group[j]
                if a.get("preset") == b.get("preset"):
                    continue
                ha = a.get("pngSha256") or a.get("ppmSha256") or ""
                hb = b.get("pngSha256") or b.get("ppmSha256") or ""
                if not ha or not hb:
                    continue
                preset_pairs_checked += 1
                if ha == hb:
                    identical_preset_pairs += 1
                    msg = (
                        f"Shot '{name}' produced identical SHA-256 across presets "
                        f"'{a.get('preset')}' and '{b.get('preset')}'."
                    )
                    if require_distinct_presets:
                        failures.append(msg)
                    else:
                        warnings.append(msg)

    ok_jkgm_uploads = 0
    failed_jkgm_uploads = 0
    for up in jkgm_uploads:
        if isinstance(up, dict) and _is_jkgm_upload_ok(up):
            ok_jkgm_uploads += 1
        else:
            failed_jkgm_uploads += 1
            if isinstance(up, dict):
                target = up.get("material") or up.get("path") or "<unknown>"
                status = up.get("status") or ("failed" if up.get("uploaded") is False else "unknown")
                kind = up.get("kind") or "unknown"
                preset = up.get("preset")
                preset_suffix = f", preset={preset}" if preset else ""
                failures.append(
                    f"RENDERPROBE_JKGM_UPLOAD failed for '{target}' "
                    f"(status={status}, kind={kind}{preset_suffix})."
                )
            else:
                failures.append("Malformed RENDERPROBE_JKGM_UPLOAD record encountered.")

    if ok_jkgm_uploads < min_expected_jkgm_uploads:
        failures.append(
            f"Expected at least {min_expected_jkgm_uploads} successful RENDERPROBE_JKGM_UPLOAD record(s), "
            f"observed {ok_jkgm_uploads}."
        )

    probe_list = list(render_probe_results or [])
    failed_probes = 0
    for probe in probe_list:
        if not isinstance(probe, dict):
            failed_probes += 1
            failures.append("Malformed render_probe result entry.")
            continue
        preset = str(probe.get("preset", "classic"))
        probe_failures = [str(f) for f in (probe.get("failures") or []) if f]
        if not bool(probe.get("ok", False)) or probe_failures:
            failed_probes += 1
            detail = "; ".join(probe_failures) if probe_failures else "ok=false"
            failures.append(f"render_probe ({preset}) failed: {detail}")

    net_list = list(network_graphics_results or [])
    failed_net = 0
    for entry in net_list:
        if not isinstance(entry, dict):
            failed_net += 1
            failures.append("Malformed network_graphics_run result entry.")
            continue
        preset = str(entry.get("preset", "classic"))
        res = entry.get("result") if isinstance(entry.get("result"), dict) else entry
        net_failures = [str(f) for f in (res.get("failures") or []) if f]
        net_error = str(res.get("error") or "")
        if not bool(res.get("ok", False)) or net_failures or net_error:
            failed_net += 1
            parts = list(net_failures)
            if net_error:
                parts.append(net_error)
            detail = "; ".join(parts) if parts else "ok=false"
            failures.append(f"network_graphics_run ({preset}) failed: {detail}")

    return {
        "passed": len(failures) == 0 and len(shots) > 0,
        "totalShots": len(shots),
        "passedShots": passed_shots,
        "allBlackShots": all_black_shots,
        "missingSha256Shots": missing_sha256_shots,
        "jkgmUploadCount": ok_jkgm_uploads,
        "jkgmFailedUploadCount": failed_jkgm_uploads,
        "renderProbesTotal": len(probe_list),
        "renderProbesFailed": failed_probes,
        "networkGraphicsTotal": len(net_list),
        "networkGraphicsFailed": failed_net,
        "presetPairsChecked": preset_pairs_checked,
        "identicalPresetPairs": identical_preset_pairs,
        "failures": failures,
        "warnings": warnings,
    }


def _normalize_plan_shots(raw_shots: list[dict[str, Any]]) -> list[dict[str, Any]]:
    normalized: list[dict[str, Any]] = []
    for idx, s in enumerate(raw_shots[:16], 1):
        normalized.append({
            "name": str(s.get("name", f"shot-{idx:02d}")),
            "width": int(s.get("width", 960)),
            "height": int(s.get("height", 640)),
            "sector": int(s.get("sector", 0)),
            "frame": int(s.get("frame", 3)),
            "timeout_ms": int(s.get("timeoutMs", s.get("timeout_ms", 30000))),
            "pos": [float(v) for v in s["pos"]],
            "pyr": [float(v) for v in s["pyr"]],
            "fov": float(s.get("fov", 90.0)),
        })
    return normalized


def _extract_presets(plan: dict[str, Any], override_presets: list[str] | None) -> list[dict[str, Any]]:
    if override_presets:
        out: list[dict[str, Any]] = []
        for p in override_presets:
            low = p.strip().lower()
            if low not in SUPPORTED_PRESETS:
                raise BridgeError(f"Unsupported gfx preset '{p}'; expected one of {SUPPORTED_PRESETS}")
            out.append({"preset": low, "bloom": low != "classic", "ssao": low != "classic"})
        return out
    raw = plan.get("presets")
    if isinstance(raw, list) and raw:
        out = []
        for entry in raw:
            if isinstance(entry, str):
                low = entry.strip().lower()
                out.append({"preset": low, "bloom": low != "classic", "ssao": low != "classic"})
            elif isinstance(entry, dict):
                low = str(entry.get("preset", entry.get("presetName", "classic"))).strip().lower()
                out.append({
                    "preset": low,
                    "bloom": bool(entry.get("bloom", low != "classic")),
                    "ssao": bool(entry.get("ssao", low != "classic")),
                })
        return out
    return [{"preset": "classic", "bloom": False, "ssao": False}]


def run_verification_plan(
    plan: dict[str, Any],
    *,
    server_script: Path,
    python_executable: str | None = None,
    binary: str | None = None,
    data_root: str | None = None,
    jk_root: str | None = None,
    mots_root: str | None = None,
    sessions_dir: str | None = None,
    output_dir: Path | None = None,
    presets_override: list[str] | None = None,
    run_render_probe: bool | None = None,
    run_network_graphics: bool | None = None,
    render_probe_frames: int | None = None,
    render_probe_delay_ms: int | None = None,
    render_probe_timeout_seconds: float | None = None,
    min_mean_luma8: float = 2.0,
    require_distinct_presets: bool = False,
    min_expected_jkgm_uploads: int = 0,
) -> dict[str, Any]:
    """Execute a RED verification plan against an OpenJKDF2 MCP server over stdio."""
    py = python_executable or sys.executable
    game = str(plan.get("game", "jk")).lower()
    if game not in ("jk", "mots"):
        raise BridgeError(f"Unsupported plan game '{game}' (expected 'jk' or 'mots')")
    episode = str(plan.get("episode", ""))
    map_name = str(plan.get("map", ""))
    if not episode or not map_name:
        raise BridgeError("Plan must specify non-empty 'episode' and 'map'")
    shots = _normalize_plan_shots(list(plan.get("shots") or []))
    if not shots:
        raise BridgeError("Plan must contain at least one shot")
    presets = _extract_presets(plan, presets_override)

    do_probe = bool(plan.get("includeRenderProbe", False)) if run_render_probe is None else run_render_probe
    do_net_gfx = (
        bool(plan.get("includeNetworkGraphicsRun", False))
        if run_network_graphics is None
        else run_network_graphics
    )

    backend = str(plan.get("backend", "sdl-offscreen"))
    software = bool(plan.get("software", True))
    no_hud = bool(plan.get("noHud", True))
    startup_dir = plan.get("startupDir") or None
    episode_files = [str(p) for p in (plan.get("episodeFiles") or []) if p]
    fog_json_raw = plan.get("fogJsonPath") or None
    jkgm_dir_raw = plan.get("jkgmDir") or None

    fog_json_path: Path | None = None
    if fog_json_raw:
        fog_json_path = Path(str(fog_json_raw)).resolve()
        if not fog_json_path.is_file():
            raise BridgeError(f"Plan fogJsonPath does not exist or is not a file: {fog_json_raw}")

    jkgm_dir_path: Path | None = None
    if jkgm_dir_raw:
        jkgm_dir_path = Path(str(jkgm_dir_raw)).resolve()
        if not jkgm_dir_path.is_dir():
            raise BridgeError(f"Plan jkgmDir does not exist or is not a directory: {jkgm_dir_raw}")

    if startup_dir:
        startup_src = Path(str(startup_dir)).resolve()
        if not startup_src.is_dir():
            raise BridgeError(f"Plan startupDir does not exist or is not a directory: {startup_dir}")
        startup_dir = str(startup_src)

    server_cmd = [py, "-B", str(server_script)]
    if binary:
        server_cmd.extend(["--binary", str(binary)])
    if jk_root:
        server_cmd.extend(["--jk-root", str(jk_root)])
    if mots_root:
        server_cmd.extend(["--mots-root", str(mots_root)])
    if sessions_dir:
        server_cmd.extend(["--sessions-dir", str(sessions_dir)])

    doctor_report: dict[str, Any] | None = None
    server_info: dict[str, Any] = {}
    all_shot_receipts: list[dict[str, Any]] = []
    all_jkgm_uploads: list[dict[str, Any]] = []
    render_probe_results: list[dict[str, Any]] = []
    network_graphics_results: list[dict[str, Any]] = []
    staging_warnings: list[str] = []
    fog_json_staged = False
    jkgm_passed_to_server = False

    with contextlib.ExitStack() as stack:
        effective_startup_dir = startup_dir
        if fog_json_path is not None:
            temp_startup = Path(stack.enter_context(tempfile.TemporaryDirectory(prefix="red-mcp-startup-")))
            if startup_dir:
                shutil.copytree(Path(startup_dir), temp_startup, dirs_exist_ok=True)
            misc_dir = temp_startup / "misc"
            misc_dir.mkdir(parents=True, exist_ok=True)
            shutil.copy2(fog_json_path, misc_dir / "fog.json")
            effective_startup_dir = str(temp_startup.resolve())
            fog_json_staged = True

        for preset_cfg in presets:
            preset_name = preset_cfg["preset"]
            child_env = os.environ.copy()
            child_env["OPENJKDF2_GFX_PRESET"] = preset_name

            with StdioMcpClient(server_cmd, env=child_env) as client:
                if not server_info:
                    server_info = dict(client.server_info)
                if doctor_report is None and "engine_doctor" in client.tools:
                    doc_args: dict[str, Any] = {}
                    if binary:
                        doc_args["binary"] = str(binary)
                    doctor_report = client.call_tool("engine_doctor", doc_args)

                capture_args: dict[str, Any] = {
                    "game": game,
                    "episode": episode,
                    "map": map_name,
                    "shots": shots,
                    "backend": backend,
                    "software": software,
                    "no_hud": no_hud,
                }
                if binary:
                    capture_args["binary"] = str(binary)
                if data_root:
                    capture_args["data_root"] = str(data_root)
                if effective_startup_dir:
                    capture_args["startup"] = str(effective_startup_dir)
                if episode_files:
                    capture_args["episode_files"] = episode_files
                if jkgm_dir_path is not None and client.tool_supports_arg("capture_view", "jkgm_dir"):
                    capture_args["jkgm_dir"] = str(jkgm_dir_path)
                    jkgm_passed_to_server = True
                if output_dir is not None:
                    preset_out = output_dir / preset_name / "capture"
                    preset_out.mkdir(parents=True, exist_ok=True)
                    capture_args["output_dir"] = str(preset_out.resolve())
                if client.tool_supports_arg("capture_view", "gfx_preset"):
                    capture_args["gfx_preset"] = preset_name

                cap_result = client.call_tool("capture_view", capture_args)
                for item in cap_result.get("shots") or []:
                    if not isinstance(item, dict):
                        continue
                    sidecar = item.get("sidecar") if isinstance(item.get("sidecar"), dict) else {}
                    graphics = sidecar.get("graphics") if isinstance(sidecar.get("graphics"), dict) else {}
                    shot_receipt: dict[str, Any] = {
                        "name": item.get("name", ""),
                        "preset": preset_name,
                        "ok": bool(item.get("ok", False)),
                        "width": int(item.get("width", 0) or 0),
                        "height": int(item.get("height", 0) or 0),
                        "pngPath": item.get("pngPath"),
                        "sidecarPath": item.get("sidecarPath"),
                        "pngSha256": item.get("pngSha256") or "",
                        "ppmSha256": item.get("ppmSha256") or "",
                        "glRenderer": graphics.get("glRenderer") or sidecar.get("glRenderer") or "",
                        "sdlVideoDriver": graphics.get("sdlVideoDriver") or sidecar.get("sdlVideoDriver") or "",
                        "error": item.get("error") or "",
                    }
                    if "meanLuma8" in sidecar and isinstance(sidecar["meanLuma8"], (int, float)):
                        shot_receipt["meanLuma8"] = float(sidecar["meanLuma8"])
                    if "allBlack" in sidecar and isinstance(sidecar["allBlack"], bool):
                        shot_receipt["allBlack"] = sidecar["allBlack"]

                    png_path_str = item.get("pngPath")
                    if shot_receipt["ok"] and isinstance(png_path_str, str) and Path(png_path_str).is_file():
                        metrics = inspect_image_luma(Path(png_path_str))
                        shot_receipt.setdefault("meanLuma8", metrics["meanLuma8"])
                        shot_receipt.setdefault("allBlack", metrics["allBlack"])
                        shot_receipt["nonBlackPixelRatio"] = metrics["nonBlackPixelRatio"]
                        if not shot_receipt["pngSha256"]:
                            shot_receipt["pngSha256"] = metrics["sha256"]
                        if not shot_receipt["width"]:
                            shot_receipt["width"] = metrics["width"]
                        if not shot_receipt["height"]:
                            shot_receipt["height"] = metrics["height"]
                    all_shot_receipts.append(shot_receipt)

                if do_probe and "render_probe" in client.tools:
                    probe_args: dict[str, Any] = {
                        "game": game,
                        "episode": episode,
                        "map": map_name,
                        "bloom": bool(preset_cfg["bloom"]),
                        "ssao": bool(preset_cfg["ssao"]),
                        "software": software,
                    }
                    if binary:
                        probe_args["binary"] = str(binary)
                    if data_root:
                        probe_args["data_root"] = str(data_root)
                    if effective_startup_dir:
                        probe_args["startup"] = str(effective_startup_dir)
                    if episode_files:
                        probe_args["episode_files"] = episode_files
                    if jkgm_dir_path is not None and client.tool_supports_arg("render_probe", "jkgm_dir"):
                        probe_args["jkgm_dir"] = str(jkgm_dir_path)
                        jkgm_passed_to_server = True
                    if render_probe_frames is not None and client.tool_supports_arg("render_probe", "frames"):
                        probe_args["frames"] = int(render_probe_frames)
                    if render_probe_delay_ms is not None and client.tool_supports_arg("render_probe", "delay_ms"):
                        probe_args["delay_ms"] = int(render_probe_delay_ms)
                    if (
                        render_probe_timeout_seconds is not None
                        and client.tool_supports_arg("render_probe", "timeout_seconds")
                    ):
                        probe_args["timeout_seconds"] = float(render_probe_timeout_seconds)
                    if output_dir is not None:
                        probe_out = output_dir / preset_name / "render_probe"
                        probe_out.mkdir(parents=True, exist_ok=True)
                        probe_args["output_dir"] = str(probe_out.resolve())
                    if client.tool_supports_arg("render_probe", "gfx_preset"):
                        probe_args["gfx_preset"] = preset_name
                    probe_res = client.call_tool("render_probe", probe_args)
                    uploads = probe_res.get("jkgmUploads") or []
                    ok_uploads_here = 0
                    failed_uploads_here = 0
                    if isinstance(uploads, list):
                        for up in uploads:
                            if isinstance(up, dict):
                                enriched = dict(up)
                                enriched["preset"] = preset_name
                                all_jkgm_uploads.append(enriched)
                                if _is_jkgm_upload_ok(enriched):
                                    ok_uploads_here += 1
                                else:
                                    failed_uploads_here += 1
                    render_probe_results.append({
                        "preset": preset_name,
                        "ok": bool(probe_res.get("ok", False)),
                        "jkgmUploadCount": ok_uploads_here,
                        "jkgmFailedUploadCount": failed_uploads_here,
                        "files": probe_res.get("files") or [],
                        "failures": probe_res.get("failures") or [],
                    })

                if do_net_gfx and "network_graphics_run" in client.tools:
                    net_args: dict[str, Any] = {
                        "game": game,
                        "episode": episode,
                        "map": map_name,
                        "software": software,
                    }
                    if binary:
                        net_args["binary"] = str(binary)
                    if data_root:
                        net_args["data_root"] = str(data_root)
                    if effective_startup_dir:
                        net_args["startup"] = str(effective_startup_dir)
                    if episode_files:
                        net_args["episode_files"] = episode_files
                    if jkgm_dir_path is not None and client.tool_supports_arg("network_graphics_run", "jkgm_dir"):
                        net_args["jkgm_dir"] = str(jkgm_dir_path)
                        jkgm_passed_to_server = True
                    if client.tool_supports_arg("network_graphics_run", "gfx_preset"):
                        net_args["gfx_preset"] = preset_name
                    net_res = client.call_tool("network_graphics_run", net_args)
                    network_graphics_results.append({"preset": preset_name, "result": net_res})

    if jkgm_dir_path is not None and not jkgm_passed_to_server:
        staging_warnings.append(
            f"Plan jkgmDir '{jkgm_dir_path}' was validated on disk, but the connected MCP server does not "
            "accept a 'jkgm_dir' tool argument; mount jkgm/materials/ under data_root or use an MCP server "
            "with jkgm_dir support."
        )

    grade = grade_verification_receipt(
        all_shot_receipts,
        all_jkgm_uploads,
        min_mean_luma8=min_mean_luma8,
        require_sha256=True,
        require_non_black=True,
        require_distinct_presets=require_distinct_presets,
        min_expected_jkgm_uploads=min_expected_jkgm_uploads,
        render_probe_results=render_probe_results,
        network_graphics_results=network_graphics_results,
        extra_warnings=staging_warnings,
    )

    return {
        "schemaVersion": 1,
        "format": RECEIPT_FORMAT,
        "mcpServer": server_info,
        "game": game,
        "episode": episode,
        "map": map_name,
        "presets": [p["preset"] for p in presets],
        "staging": {
            "fogJsonPath": str(fog_json_path) if fog_json_path is not None else None,
            "fogJsonStaged": fog_json_staged,
            "jkgmDir": str(jkgm_dir_path) if jkgm_dir_path is not None else None,
            "jkgmPassedToServer": jkgm_passed_to_server,
            "warnings": staging_warnings,
        },
        "engineDoctor": doctor_report,
        "shots": all_shot_receipts,
        "jkgmUploads": all_jkgm_uploads,
        "renderProbes": render_probe_results,
        "networkGraphicsRuns": network_graphics_results,
        "grade": grade,
        "ok": bool(grade["passed"]),
    }


def _atomic_write_json(path: Path, payload: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    raw = (json.dumps(payload, indent=2, ensure_ascii=False, allow_nan=False) + "\n").encode("utf-8")
    fd, tmp_name = tempfile.mkstemp(prefix=f".{path.name}.", suffix=".tmp", dir=str(path.parent))
    tmp_path = Path(tmp_name)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(raw)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(tmp_path, path)
    finally:
        tmp_path.unlink(missing_ok=True)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", help="Path to RED openjkdf2-verify-plan JSON file (or '-' for stdin).")
    parser.add_argument("--server", required=True, help="Path to openjkdf2-mcp server.py script.")
    parser.add_argument("--python", help="Python executable used to launch server.py (defaults to current interpreter).")
    parser.add_argument("--binary", help="Optional absolute path to openjkdf2 engine binary.")
    parser.add_argument("--data-root", help="Optional absolute path to JK or MotS data root.")
    parser.add_argument("--jk-root", help="Optional absolute path to JK1 data root.")
    parser.add_argument("--mots-root", help="Optional absolute path to MotS data root.")
    parser.add_argument("--sessions-dir", help="Optional isolated sessions directory for openjkdf2-mcp.")
    parser.add_argument("--output-dir", help="Optional directory where captured PNGs/sidecars are copied.")
    parser.add_argument("--receipt", help="Optional path to write the structured RED verification receipt JSON.")
    parser.add_argument(
        "--preset",
        action="append",
        choices=list(SUPPORTED_PRESETS),
        help="Override plan presets (repeatable, e.g. --preset classic --preset modern).",
    )
    parser.add_argument("--render-probe", dest="render_probe", action="store_true", default=None)
    parser.add_argument("--no-render-probe", dest="render_probe", action="store_false")
    parser.add_argument("--render-probe-frames", type=int, default=None, help="Optional frames override passed to render_probe.")
    parser.add_argument("--render-probe-delay-ms", type=int, default=None, help="Optional delay_ms override passed to render_probe.")
    parser.add_argument(
        "--render-probe-timeout-seconds",
        type=float,
        default=None,
        help="Optional timeout_seconds override passed to render_probe.",
    )
    parser.add_argument("--network-graphics", dest="network_graphics", action="store_true", default=None)
    parser.add_argument("--min-mean-luma8", type=float, default=2.0)
    parser.add_argument("--require-distinct-presets", action="store_true")
    parser.add_argument("--min-jkgm-uploads", type=int, default=0)
    args = parser.parse_args(argv)

    try:
        if args.plan == "-":
            plan_obj = json.loads(sys.stdin.read())
        else:
            plan_obj = json.loads(Path(args.plan).read_text(encoding="utf-8"))
        if not isinstance(plan_obj, dict):
            raise BridgeError("Plan input must be a JSON object")
        # Unwrap CLI envelope (`red-agent openjkdf2-verify-plan`) if caller passed full output.
        if "plan" in plan_obj and isinstance(plan_obj["plan"], dict):
            plan_obj = plan_obj["plan"]

        receipt = run_verification_plan(
            plan_obj,
            server_script=Path(args.server).resolve(),
            python_executable=args.python,
            binary=args.binary,
            data_root=args.data_root,
            jk_root=args.jk_root,
            mots_root=args.mots_root,
            sessions_dir=args.sessions_dir,
            output_dir=Path(args.output_dir).resolve() if args.output_dir else None,
            presets_override=args.preset,
            run_render_probe=args.render_probe,
            run_network_graphics=args.network_graphics,
            render_probe_frames=args.render_probe_frames,
            render_probe_delay_ms=args.render_probe_delay_ms,
            render_probe_timeout_seconds=args.render_probe_timeout_seconds,
            min_mean_luma8=args.min_mean_luma8,
            require_distinct_presets=args.require_distinct_presets,
            min_expected_jkgm_uploads=args.min_jkgm_uploads,
        )
    except (BridgeError, OSError, ValueError) as exc:
        err = {"ok": False, "error": str(exc)}
        print(json.dumps(err, indent=2), file=sys.stderr)
        return 2

    if args.receipt:
        _atomic_write_json(Path(args.receipt).resolve(), receipt)
    print(json.dumps(receipt, indent=2, ensure_ascii=False))
    return 0 if receipt["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
