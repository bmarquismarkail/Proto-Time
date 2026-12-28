#!/usr/bin/env python3
"""Run the authored counter pair in both directions with the real SPACE CLI."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent / "fixtures/space/port-nes"))
from counter import CORES, EXPECTED, INIT, LOOP, MASKS, build, canonical, image, ledger, sha


def call(tool, *args, reject=False):
    result = subprocess.run([tool, *args], capture_output=True, text=True, timeout=30)
    if reject:
        assert result.returncode and "error" in json.loads(result.stderr), result.stdout
        return
    if result.returncode:
        raise RuntimeError(f"{args}: {result.stdout} {result.stderr}")
    return [json.loads(s) for s in result.stdout.splitlines()]


def capture(tool, out, system, mode):
    commands = [{"op":"run", "count":len(INIT[system])}]
    for mask in MASKS:
        commands.extend([{"op":"input", "mask":mask},
                         {"op":"run", "count":len(LOOP[system]) if mask & 16 else 4},
                         {"op":"status"}])
    path = out / f"{system}-{mode}.json"
    script = out / f"{system}.jsonl"
    script.write_text("".join(json.dumps(cmd)+"\n" for cmd in commands))
    results = call(tool, "explore", "--rom", out/f"counter.{system}", "--core", CORES[system],
                   "--project", path, "--execution", mode, "--commands", script)
    assert all(r["ok"] and not r.get("paused") for r in results)
    key = f"m:{(3 << 32) + (0x20 if system == 'nes' else 0xc000)}"
    states = [r for r in results if r["op"] == "status"]
    trace = [r["history"]["values"][key] for r in states]
    assert trace == EXPECTED, (system, mode, trace)
    doc = json.loads(path.read_text())
    assert not doc["gaps"] and doc["core"] == CORES[system]
    assert len(doc["instructions"]) == len(INIT[system]) + len(LOOP[system])
    return doc, {"counter":trace, "fingerprints":[r["fingerprint"] for r in states]}


def proof(tool, out):
    build(out)
    projects, report = {}, {}
    for system in CORES:
        assert (out/f"counter.{system}").read_bytes() == image(system)[0]
        projects[system], report[system] = capture(tool, out, system, "baseline")
        _, replay = capture(tool, out, system, "snapshot")
        assert replay == report[system], (system, "snapshot replay mismatch")
    artifact = out/"counter-results.json"
    artifact.write_bytes(canonical(report))
    tool_hash = sha(tool.read_bytes())
    for src,dst in [("nes","gb"),("gb","nes"),("nes","gg"),("gg","nes")]:
        pair = f"{src}-to-{dst}"
        project = out/f"{pair}.json"
        project.write_bytes(canonical(projects[src]))
        args = ["--project",project,"--rom",out/f"counter.{src}","--target",out/f"counter.{dst}"]
        record = ledger(out, src, dst, projects)
        path = out/f"{pair}-ledger.json"
        path.write_bytes(canonical(record))
        check = call(tool, "port", "init", *args, "--input", path)[0]["result"]
        assert check["complete"] and not check["stage5Gate"], check
        verification = dict(id="counter-behavior", binding=check["binding"], type="behavioral",
                            status="passed", contracts=["counter"], scenarios=record["requiredScenarios"],
                            tools=[dict(name="time-space",version=tool_hash[:12],sha256=tool_hash)],
                            artifacts=[dict(path=artifact.name,sha256=sha(artifact.read_bytes()))],
                            evidence=["Counter trace and matching per-core baseline/snapshot fingerprints"])
        vpath = out/f"{pair}-verification.json"
        vpath.write_bytes(canonical(verification))
        call(tool,"port","record-verification",*args,"--input",vpath)
        final = call(tool,"port","check",*args)[0]["result"]
        assert final["complete"] and final["verification"][0]["status"]=="passed"
        assert final["liveAcceptance"]=="not run" and not final["stage5Gate"]
        analyzed = out/f"{pair}-analyzed.json"
        call(tool,"analyze","--project",project,"--output",analyzed)
        call(tool,"export","--project",analyzed,"--html",out/f"{pair}.html")
        assert not json.loads(analyzed.read_text())["analysis"]["incomplete"]
        before = project.read_bytes()
        record["source" if src=="nes" else "target"]["prgOffset"]="528"
        bad = out/f"{pair}-bad.json"
        bad.write_bytes(canonical(record))
        call(tool,"port","init",*args,"--input",bad,reject=True)
        assert before==project.read_bytes()
        print(pair, "passed byte inventory, input trace and replay. Independent/live not run.")


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("tool",type=Path)
    parser.add_argument("--output",type=Path)
    options=parser.parse_args()
    if options.output:
        options.output.mkdir(parents=True,exist_ok=False)
        proof(options.tool.resolve(),options.output)
    else:
        with tempfile.TemporaryDirectory(prefix="time-nes-counter-") as temp:
            proof(options.tool.resolve(),Path(temp))
