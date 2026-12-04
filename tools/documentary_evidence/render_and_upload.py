#!/usr/bin/env python3
"""Validate, render, verify and upload the Documentary Evidence suite.

The pack emitter writes six native RenderPlan V3 documents at 1920x1080,
30 fps, 240 frames (8 s).  This driver:

  1. validates every plan with the project's chronon3d_cli;
  2. renders each plan (Vulkan first, software fallback);
  3. verifies resolution / frame rate / duration with ffprobe;
  4. uploads every MP4 to the shared Drive folder and records the link.

Usage:
    python3 tools/documentary_evidence/render_and_upload.py
    python3 tools/documentary_evidence/render_and_upload.py --only 01 05
    python3 tools/documentary_evidence/render_and_upload.py --skip-upload
    python3 tools/documentary_evidence/render_and_upload.py --skip-render
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve()
ROOT = HERE.parents[3]
TEMPLATE = ROOT / "ChrononTemplate"
OUT = TEMPLATE / "tools" / "documentary_evidence" / "out"
DRIVE_FOLDER = "1J_xUGo_bchzXDIGqSX04CU44c_Dm3SxS"
DRIVE_SUBFOLDER = "documentary_evidence_20261204"

CLI_CANDIDATES = [
    Path(os.environ["CHRONON_CLI"]) if os.environ.get("CHRONON_CLI") else None,
    ROOT / "Chronon3d/build/chronon/linux-video-fast-dev/apps/chronon3d_cli/chronon3d_cli",
    ROOT / "Chronon3d/build/chronon/linux-video-release/apps/chronon3d_cli/chronon3d_cli",
    ROOT / "Chronon3d/build/chronon/linux-fast-dev/apps/chronon3d_cli/chronon3d_cli",
]

UPLOADER = ROOT / "RenderingGen" / "bin" / "drive-upload"
CREDENTIALS = ROOT / "refactored" / "credentials.json"
TOKEN = ROOT / "refactored" / "token.json"


def find_cli() -> Path:
    for candidate in CLI_CANDIDATES:
        if candidate and candidate.is_file() and os.access(candidate, os.X_OK):
            return candidate
    raise SystemExit(
        "chronon3d_cli not found. Build it with:\n"
        "  cmake --preset linux-video-fast-dev\n"
        "  cmake --build --preset linux-video-fast-dev"
    )


def run(command: list[str], *, capture: bool = True) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [str(part) for part in command],
        cwd=ROOT,
        check=False,
        capture_output=capture,
        text=True,
    )


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def probe(path: Path) -> dict:
    result = run([
        "ffprobe", "-v", "error", "-select_streams", "v:0",
        "-show_entries", "stream=width,height,r_frame_rate,nb_frames,duration",
        "-of", "json", path,
    ])
    if result.returncode != 0:
        raise RuntimeError(f"ffprobe failed for {path}: {result.stderr.strip()}")
    payload = json.loads(result.stdout)
    streams = payload.get("streams") or []
    if not streams:
        raise RuntimeError(f"ffprobe found no video stream in {path}")
    stream = streams[0]
    numerator, _, denominator = stream.get("r_frame_rate", "0/1").partition("/")
    fps = float(numerator) / float(denominator or 1)
    duration = float(stream.get("duration") or 0.0)
    return {
        "width": int(stream.get("width") or 0),
        "height": int(stream.get("height") or 0),
        "fps": fps,
        "frames": int(stream.get("nb_frames") or 0),
        "duration": duration,
    }


def render(cli: Path, plan: Path, video: Path, backend: str) -> None:
    command = [
        cli, "render", "--plan", plan, "--assets-root", ROOT,
        "--backend", backend, "--profile", "production", "--fps", "30",
        "--ffmpeg-mode", "pipe", "--encoder-backend", "pipe",
        "--hardware", "none", "--rate-control", "crf", "--crf", "18",
        "--preset", "medium", "-o", video,
    ]
    result = subprocess.run([str(part) for part in command], cwd=ROOT, check=False,
                            capture_output=True, text=True)
    if result.returncode != 0:
        raise RuntimeError(
            f"render failed ({backend}) for {plan.name}\n"
            f"stdout:\n{result.stdout[-3000:]}\nstderr:\n{result.stderr[-3000:]}"
        )


UPLOAD_RE = re.compile(
    r"DRIVE_UPLOAD_PASS id=(?P<id>\S+) link=(?P<link>\S+) parent=(?P<parent>\S+) "
    r"sha256=(?P<sha256>\S+) bytes=(?P<bytes>\d+)"
)


def upload(path: Path) -> dict:
    if not UPLOADER.is_file():
        raise RuntimeError(f"drive-upload not found at {UPLOADER}")
    if not CREDENTIALS.is_file() or not TOKEN.is_file():
        raise RuntimeError(
            "Drive credentials are missing: expected refactored/credentials.json "
            "and refactored/token.json"
        )
    digest = sha256(path)
    result = run([
        UPLOADER, "-credentials", CREDENTIALS, "-token", TOKEN,
        "-folder", DRIVE_FOLDER, "-subfolder", DRIVE_SUBFOLDER,
        "-file", path, "-name", path.name, "-sha256", digest,
    ])
    output = "\n".join(part.strip() for part in (result.stdout, result.stderr) if part.strip())
    match = UPLOAD_RE.search(output)
    if result.returncode != 0 or not match:
        raise RuntimeError(f"upload failed for {path.name}:\n{output[-3000:]}")
    return {
        "drive_file_id": match.group("id"),
        "drive_url": match.group("link"),
        "drive_parent_id": match.group("parent"),
        "sha256": digest,
        "bytes": int(match.group("bytes")),
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--only", nargs="*", help="file prefixes to process, e.g. 01 05")
    parser.add_argument("--backend", default="vulkan", choices=["vulkan", "software"])
    parser.add_argument("--skip-render", action="store_true")
    parser.add_argument("--skip-upload", action="store_true")
    parser.add_argument("--force", action="store_true", help="re-render existing MP4s")
    args = parser.parse_args()

    manifest_path = OUT / "manifest.json"
    if not manifest_path.is_file():
        raise SystemExit(f"missing {manifest_path}; run chronontemplate_emit_documentary_evidence first")
    entries = json.loads(manifest_path.read_text())

    cli = None if args.skip_render else find_cli()
    results = []
    for entry in entries:
        prefix = entry["file"].split("_")[0]
        if args.only and prefix not in args.only:
            continue
        plan = ROOT / entry["plan"]
        video = ROOT / entry["video"]
        record = dict(entry)
        record["plan_sha256"] = sha256(plan)
        print(f"[{prefix}] {entry['title']}")

        if not args.skip_render:
            validation = run([cli, "validate", "--plan", plan, "--assets-root", ROOT])
            if validation.returncode != 0:
                raise SystemExit(
                    f"validation failed for {plan.name}:\n"
                    f"{validation.stdout[-3000:]}\n{validation.stderr[-3000:]}"
                )
            if video.is_file() and not args.force:
                print("  render: existing MP4 kept (use --force to rebuild)")
            else:
                try:
                    render(cli, plan, video, args.backend)
                except RuntimeError as error:
                    if args.backend == "vulkan":
                        print(f"  vulkan failed, retrying software: {error}")
                        render(cli, plan, video, "software")
                    else:
                        raise
                print(f"  render: {video.relative_to(ROOT)}")

        if not video.is_file():
            raise SystemExit(f"missing video {video}")
        metadata = probe(video)
        if (metadata["width"], metadata["height"]) != (1920, 1080):
            raise SystemExit(f"{video.name} is {metadata['width']}x{metadata['height']}, not 1920x1080")
        if abs(metadata["fps"] - 30.0) > 0.01:
            raise SystemExit(f"{video.name} is {metadata['fps']:.3f} fps, not 30")
        if metadata["duration"] > 10.05:
            raise SystemExit(f"{video.name} is {metadata['duration']:.3f}s, over the 10s cap")
        record["video_metadata"] = metadata
        record["video_sha256"] = sha256(video)
        print(f"  verified: {metadata['width']}x{metadata['height']} "
              f"{metadata['fps']:.2f}fps {metadata['duration']:.2f}s")

        if not args.skip_upload:
            record.update(upload(video))
            print(f"  uploaded: {record['drive_url']}")
        results.append(record)

    report = OUT / ("upload_manifest.json" if not args.skip_upload else "render_manifest.json")
    report.write_text(json.dumps(results, indent=2) + "\n")
    print(f"wrote {report.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
