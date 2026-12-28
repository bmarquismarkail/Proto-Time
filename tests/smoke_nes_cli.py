"""End-to-end synthetic NES tone, execution modes and analysis capture."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix="time-nes-") as directory:
    root = Path(directory)
    image = bytearray(16 + 16384)
    image[:5] = b"NES\x1a\x01"
    # Enable pulse 1, set volume and period, then loop on INX / JMP.
    code = bytes.fromhex("a901 8d1540 a9bf 8d0040 a964 8d0240 a908 8d0340 e8 4c1480")
    image[16:16 + len(code)] = code
    image[-3] = 0x80
    (root / "tone.nes").write_bytes(image)

    def run(*args, ok=True):
        result = subprocess.run([exe, "--core", "nes", "--rom", "tone.nes",
                                 "--unthrottled", "--headless", *args], cwd=root,
                                capture_output=True, text=True, timeout=60)
        assert (result.returncode == 0) == ok, result.stdout + result.stderr

    states = set()
    for mode in ("baseline", "ir", "block"):
        run("--cpu-mode", mode, "--steps", "25000", "--diagnostics-report", "report.json",
            "--audio-backend", "file", "--audio-file", mode + ".pcm", "--midi-file", mode + ".mid")
        report = json.loads((root / "report.json").read_text().splitlines()[-1])
        assert report["retired_instructions"] == 25000 and report["emulated_cycles"] == 62504
        state = report["deterministic_state"]
        assert state["schema"] == "nes-v1" and len(state["fingerprint"]) == 64
        states.add(state["fingerprint"])
        assert (report["nes_ir"]["executions"] > 0) == (mode != "baseline")
        assert any((root / (mode + ".pcm")).read_bytes())
        midi = (root / (mode + ".mid")).read_bytes()
        assert midi.startswith(b"MThd") and b"MTrk" in midi and b"\x90" in midi
    assert len(states) == 1
    run("--steps", "100", "--no-audio", "--space-project", "capture.json")
    project = json.loads((root / "capture.json").read_text())
    assert project["core"] == "nes" and project["blocks"]
    (root / "tone.nes").write_bytes(image[:-1])
    run("--steps", "1", "--no-audio", ok=False)
