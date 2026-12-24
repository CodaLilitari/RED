"""Unit tests for tools/engine-capture/openjkdf2_mcp_bridge.py using a synthetic stdio MCP server."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zlib

TOOLS_DIR = Path(__file__).resolve().parents[1]
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import openjkdf2_mcp_bridge as bridge  # noqa: E402


def _make_solid_png(width: int, height: int, rgb: tuple[int, int, int]) -> bytes:
    def chunk(tag: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    row = b"\x00" + bytes(rgb) * width
    idat = zlib.compress(row * height)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")


MOCK_MCP_SERVER_CODE = r"""
import hashlib, json, os, pathlib, struct, sys, zlib

def make_png(w, h, rgb):
    def chunk(tag, payload):
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    row = b"\x00" + bytes(rgb) * w
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(row * h)) + chunk(b"IEND", b"")

mode = os.environ.get("MOCK_MCP_MODE", "v13")
preset_env = os.environ.get("OPENJKDF2_GFX_PRESET", "classic")

for line in sys.stdin:
    line = line.strip()
    if not line:
        continue
    msg = json.loads(line)
    method = msg.get("method")
    req_id = msg.get("id")
    if req_id is None:
        continue
    if method == "initialize":
        res = {
            "protocolVersion": "2025-03-26",
            "capabilities": {"tools": {"listChanged": False}},
            "serverInfo": {"name": "mock-openjkdf2-mcp", "version": "1.3.0" if mode == "v13" else "1.0.0"},
        }
    elif method == "tools/list":
        cap_props = {"game": {}, "episode": {}, "map": {}, "shots": {}, "startup": {}}
        probe_props = {"game": {}, "episode": {}, "map": {}, "startup": {}, "frames": {}, "delay_ms": {}, "timeout_seconds": {}}
        net_props = {"game": {}, "episode": {}, "map": {}, "startup": {}}
        if mode == "v13":
            cap_props["gfx_preset"] = {"type": "string"}
            probe_props["gfx_preset"] = {"type": "string"}
            net_props["gfx_preset"] = {"type": "string"}
        if mode == "v13_jkgm":
            cap_props["gfx_preset"] = {"type": "string"}
            cap_props["jkgm_dir"] = {"type": "string"}
            probe_props["gfx_preset"] = {"type": "string"}
            probe_props["jkgm_dir"] = {"type": "string"}
        res = {
            "tools": [
                {"name": "engine_doctor", "inputSchema": {"type": "object", "properties": {}}},
                {"name": "capture_view", "inputSchema": {"type": "object", "properties": cap_props}},
                {"name": "render_probe", "inputSchema": {"type": "object", "properties": probe_props}},
                {"name": "network_graphics_run", "inputSchema": {"type": "object", "properties": net_props}},
            ]
        }
    elif method == "tools/call":
        name = msg["params"]["name"]
        args = msg["params"].get("arguments") or {}
        if name == "engine_doctor":
            payload = {"ok": True, "binary": {"sha256": "a" * 64}}
        elif name == "capture_view":
            preset = args.get("gfx_preset", preset_env)
            trace_file = os.environ.get("MOCK_MCP_TRACE")
            if trace_file:
                startup_path = args.get("startup")
                fog_exists = bool(startup_path and (pathlib.Path(startup_path) / "misc" / "fog.json").is_file())
                startup_marker = bool(startup_path and (pathlib.Path(startup_path) / "existing.txt").is_file())
                with open(trace_file, "a", encoding="utf-8") as tf:
                    tf.write(json.dumps({
                        "tool": "capture_view",
                        "startup": startup_path,
                        "fogExists": fog_exists,
                        "startupMarker": startup_marker,
                        "jkgm_dir": args.get("jkgm_dir"),
                    }) + "\n")
            out_dir = pathlib.Path(args["output_dir"])
            out_dir.mkdir(parents=True, exist_ok=True)
            shots_out = []
            for s in args["shots"]:
                if mode == "black":
                    rgb = (0, 0, 0)
                elif preset == "modern":
                    rgb = (120, 160, 200)
                else:
                    rgb = (60, 80, 100)
                png_bytes = make_png(16, 16, rgb)
                png_path = out_dir / f"{s['name']}.png"
                png_path.write_bytes(png_bytes)
                digest = hashlib.sha256(png_bytes).hexdigest()
                shots_out.append({
                    "name": s["name"],
                    "ok": True,
                    "width": 16,
                    "height": 16,
                    "pngPath": str(png_path),
                    "pngSha256": digest,
                    "ppmSha256": digest,
                    "sidecar": {
                        "gfxPreset": preset,
                        "graphics": {"glRenderer": "mock-llvmpipe", "sdlVideoDriver": "offscreen"},
                    },
                })
            payload = {"ok": True, "shots": shots_out}
        elif name == "render_probe":
            preset = args.get("gfx_preset", preset_env)
            trace_file = os.environ.get("MOCK_MCP_TRACE")
            if trace_file:
                with open(trace_file, "a", encoding="utf-8") as tf:
                    tf.write(json.dumps({
                        "tool": "render_probe",
                        "frames": args.get("frames"),
                        "delay_ms": args.get("delay_ms"),
                        "timeout_seconds": args.get("timeout_seconds"),
                        "jkgm_dir": args.get("jkgm_dir"),
                    }) + "\n")
            if mode == "probe_fail":
                payload = {
                    "ok": False,
                    "files": [],
                    "failures": ["RENDERPROBE_FAILED timeout before three captures"],
                    "jkgmUploads": [],
                }
            elif mode == "jkgm_decode_failed":
                payload = {
                    "ok": True,
                    "files": [],
                    "failures": [],
                    "jkgmUploads": [
                        {
                            "status": "decode_failed",
                            "kind": "emissive",
                            "material": "mat/bad01.mat",
                            "cel": 0,
                            "path": "jkgm/materials/hd/bad01_e.png",
                        }
                    ],
                }
            else:
                payload = {
                    "ok": True,
                    "files": [],
                    "failures": [],
                    "jkgmUploads": [
                        {
                            "status": "uploaded",
                            "kind": "albedo",
                            "material": "mat/stone01.mat",
                            "cel": 0,
                            "path": "jkgm/materials/hd/stone01.png",
                        }
                    ]
                    if preset == "modern"
                    else [],
                }
        elif name == "network_graphics_run":
            if mode == "net_fail":
                payload = {"ok": False, "failures": ["NET_GFX_DESYNC"], "error": "peer capture failed"}
            else:
                payload = {"ok": True, "failures": []}
        else:
            payload = {"ok": False, "error": f"unknown tool {name}"}
        res = {"content": [{"type": "text", "text": json.dumps(payload)}], "isError": False, "structuredContent": payload}
    else:
        res = {}
    sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": req_id, "result": res}) + "\n")
    sys.stdout.flush()
"""


class OpenJkdf2McpBridgeTests(unittest.TestCase):
    def test_png_luma_and_black_detection(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            p_bright = Path(tmp) / "bright.png"
            p_black = Path(tmp) / "black.png"
            p_bright.write_bytes(_make_solid_png(8, 8, (100, 150, 200)))
            p_black.write_bytes(_make_solid_png(8, 8, (0, 0, 0)))

            m_bright = bridge.inspect_image_luma(p_bright)
            self.assertFalse(m_bright["allBlack"])
            self.assertGreater(m_bright["meanLuma8"], 100.0)
            self.assertEqual(len(m_bright["sha256"]), 64)

            m_black = bridge.inspect_image_luma(p_black)
            self.assertTrue(m_black["allBlack"])
            self.assertEqual(m_black["meanLuma8"], 0.0)

    def test_paired_classic_and_modern_bridge_run(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            server_path = root / "mock_server.py"
            server_path.write_text(MOCK_MCP_SERVER_CODE, encoding="utf-8")
            out_dir = root / "out"
            plan = {
                "game": "jk",
                "episode": "redtest",
                "map": "arena.jkl",
                "includeRenderProbe": True,
                "presets": ["classic", "modern"],
                "shots": [
                    {
                        "name": "spawn-01",
                        "width": 16,
                        "height": 16,
                        "sector": 0,
                        "frame": 3,
                        "timeoutMs": 5000,
                        "pos": [1.0, 1.0, 0.2],
                        "pyr": [0.0, 90.0, 0.0],
                        "fov": 90.0,
                    }
                ],
            }
            receipt = bridge.run_verification_plan(
                plan,
                server_script=server_path,
                output_dir=out_dir,
                require_distinct_presets=True,
                min_expected_jkgm_uploads=1,
            )
            self.assertTrue(receipt["ok"])
            self.assertEqual(receipt["format"], bridge.RECEIPT_FORMAT)
            self.assertEqual(receipt["grade"]["totalShots"], 2)
            self.assertEqual(receipt["grade"]["passedShots"], 2)
            self.assertEqual(receipt["grade"]["presetPairsChecked"], 1)
            self.assertEqual(receipt["grade"]["identicalPresetPairs"], 0)
            self.assertEqual(receipt["grade"]["jkgmUploadCount"], 1)

    def test_all_black_capture_fails_grade(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            server_path = root / "mock_server.py"
            server_path.write_text(MOCK_MCP_SERVER_CODE, encoding="utf-8")
            plan = {
                "game": "jk",
                "episode": "redtest",
                "map": "arena.jkl",
                "includeRenderProbe": False,
                "presets": ["classic"],
                "shots": [
                    {
                        "name": "spawn-01",
                        "width": 16,
                        "height": 16,
                        "sector": 0,
                        "pos": [1.0, 1.0, 0.2],
                        "pyr": [0.0, 0.0, 0.0],
                    }
                ],
            }
            old_mode = bridge.os.environ.get("MOCK_MCP_MODE")
            bridge.os.environ["MOCK_MCP_MODE"] = "black"
            try:
                receipt = bridge.run_verification_plan(plan, server_script=server_path, output_dir=root / "out")
            finally:
                if old_mode is None:
                    bridge.os.environ.pop("MOCK_MCP_MODE", None)
                else:
                    bridge.os.environ["MOCK_MCP_MODE"] = old_mode
            self.assertFalse(receipt["ok"])
            self.assertEqual(receipt["grade"]["allBlackShots"], 1)

    def test_failed_jkgm_upload_and_failed_render_probe_and_net_gfx_fail_grade(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            server_path = root / "mock_server.py"
            server_path.write_text(MOCK_MCP_SERVER_CODE, encoding="utf-8")
            base_plan = {
                "game": "jk",
                "episode": "redtest",
                "map": "arena.jkl",
                "includeRenderProbe": True,
                "presets": ["classic"],
                "shots": [
                    {
                        "name": "spawn-01",
                        "width": 16,
                        "height": 16,
                        "sector": 0,
                        "pos": [1.0, 1.0, 0.2],
                        "pyr": [0.0, 0.0, 0.0],
                    }
                ],
            }

            for mode, expect_check in (
                ("jkgm_decode_failed", "jkgm"),
                ("probe_fail", "probe"),
                ("net_fail", "net"),
            ):
                old_mode = bridge.os.environ.get("MOCK_MCP_MODE")
                bridge.os.environ["MOCK_MCP_MODE"] = mode
                try:
                    receipt = bridge.run_verification_plan(
                        base_plan,
                        server_script=server_path,
                        output_dir=root / f"out-{mode}",
                        run_render_probe=(mode != "net_fail"),
                        run_network_graphics=(mode == "net_fail"),
                        min_expected_jkgm_uploads=(1 if mode == "jkgm_decode_failed" else 0),
                    )
                finally:
                    if old_mode is None:
                        bridge.os.environ.pop("MOCK_MCP_MODE", None)
                    else:
                        bridge.os.environ["MOCK_MCP_MODE"] = old_mode
                self.assertFalse(receipt["ok"], f"mode {mode} must fail receipt ok")
                self.assertFalse(receipt["grade"]["passed"], f"mode {mode} must fail grade.passed")
                if expect_check == "jkgm":
                    self.assertEqual(receipt["grade"]["jkgmUploadCount"], 0)
                    self.assertEqual(receipt["grade"]["jkgmFailedUploadCount"], 1)
                elif expect_check == "probe":
                    self.assertEqual(receipt["grade"]["renderProbesFailed"], 1)
                elif expect_check == "net":
                    self.assertEqual(receipt["grade"]["networkGraphicsFailed"], 1)

    def test_fog_json_staging_jkgm_dir_warning_and_render_probe_overrides(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            server_path = root / "mock_server.py"
            server_path.write_text(MOCK_MCP_SERVER_CODE, encoding="utf-8")
            fog_file = root / "custom_fog.json"
            fog_file.write_text('{"enabled": true}\n', encoding="utf-8")
            startup_src = root / "startup_src"
            startup_src.mkdir()
            (startup_src / "existing.txt").write_text("keep\n", encoding="utf-8")
            jkgm_dir = root / "jkgm_pack"
            jkgm_dir.mkdir()
            trace_file = root / "trace.jsonl"

            plan = {
                "game": "jk",
                "episode": "redtest",
                "map": "arena.jkl",
                "includeRenderProbe": True,
                "startupDir": str(startup_src),
                "fogJsonPath": str(fog_file),
                "jkgmDir": str(jkgm_dir),
                "presets": ["classic"],
                "shots": [
                    {
                        "name": "spawn-01",
                        "width": 16,
                        "height": 16,
                        "sector": 0,
                        "pos": [1.0, 1.0, 0.2],
                        "pyr": [0.0, 0.0, 0.0],
                    }
                ],
            }

            old_trace = bridge.os.environ.get("MOCK_MCP_TRACE")
            old_mode = bridge.os.environ.get("MOCK_MCP_MODE")
            bridge.os.environ["MOCK_MCP_TRACE"] = str(trace_file)
            bridge.os.environ["MOCK_MCP_MODE"] = "v13"
            try:
                receipt = bridge.run_verification_plan(
                    plan,
                    server_script=server_path,
                    output_dir=root / "out",
                    render_probe_frames=12,
                    render_probe_delay_ms=250,
                    render_probe_timeout_seconds=45.0,
                )
            finally:
                if old_trace is None:
                    bridge.os.environ.pop("MOCK_MCP_TRACE", None)
                else:
                    bridge.os.environ["MOCK_MCP_TRACE"] = old_trace
                if old_mode is None:
                    bridge.os.environ.pop("MOCK_MCP_MODE", None)
                else:
                    bridge.os.environ["MOCK_MCP_MODE"] = old_mode

            self.assertTrue(receipt["ok"])
            self.assertTrue(receipt["staging"]["fogJsonStaged"])
            self.assertFalse(receipt["staging"]["jkgmPassedToServer"])
            self.assertTrue(any("jkgmDir" in w for w in receipt["grade"]["warnings"]))

            events = [json.loads(line) for line in trace_file.read_text(encoding="utf-8").splitlines() if line.strip()]
            cap_event = next(e for e in events if e["tool"] == "capture_view")
            self.assertTrue(cap_event["fogExists"])
            self.assertTrue(cap_event["startupMarker"])
            # Temp staged startup directory must be cleaned up automatically after exit!
            self.assertFalse(Path(cap_event["startup"]).exists())

            probe_event = next(e for e in events if e["tool"] == "render_probe")
            self.assertEqual(probe_event["frames"], 12)
            self.assertEqual(probe_event["delay_ms"], 250)
            self.assertEqual(probe_event["timeout_seconds"], 45.0)

            # Missing fogJsonPath or jkgmDir must fail explicitly (never silently dropped).
            bad_fog_plan = dict(plan, fogJsonPath=str(root / "missing_fog.json"))
            with self.assertRaises(bridge.BridgeError):
                bridge.run_verification_plan(bad_fog_plan, server_script=server_path, output_dir=root / "out-bad")
            bad_jkgm_plan = dict(plan, jkgmDir=str(root / "missing_jkgm"))
            with self.assertRaises(bridge.BridgeError):
                bridge.run_verification_plan(bad_jkgm_plan, server_script=server_path, output_dir=root / "out-bad2")


if __name__ == "__main__":
    unittest.main()
