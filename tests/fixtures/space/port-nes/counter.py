"""Authored input-counter programs and physical byte ranges for S.P.A.C.E."""
import hashlib
import json
from pathlib import Path

CORES = {"nes": "nes", "gb": "gameboy", "gg": "gamegear"}
ENTRY = {"nes": 0x8000, "gb": 0x100, "gg": 0}
MASKS = [0, 16, 16, 0, 32, 16]
EXPECTED = [0, 1, 2, 2, 2, 3]

# Each item is one CPU instruction. One iteration samples button 1, adds
# one to the RAM counter when pressed, and jumps back to the sample point.
INIT = {
    "nes": ["a900", "8520", "a901", "8d1640"],  # $20=0, strobe high
    "gb": ["c35001", "af", "ea00c0", "3e10", "e000"],  # select buttons
    "gg": ["af", "3200c0"],
}
LOOP = {
    "nes": ["ad1640", "2901", "f002", "e620", "4c0980"],
    "gb": ["f000", "e601", "2007", "fa00c0", "3c", "ea00c0", "c35801"],
    "gg": ["dbdc", "e610", "2007", "3a00c0", "3c", "3200c0", "c30400"],
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def canonical(obj):
    return json.dumps(obj, sort_keys=True, separators=(",", ":")).encode()


def image(system):
    """Return complete fixture bytes and the known non-fill intervals."""
    def code(ops):
        return bytes.fromhex("".join(ops))

    data = bytearray([255]) * (16400 if system == "nes" else 32768)
    regions = []

    def put(name, kind, start, payload):
        data[start:start+len(payload)] = payload
        regions.append((name, kind, start, start+len(payload)))

    if system == "nes":
        put("header", "header", 0, b"NES\x1a\x01" + bytes(11))
        put("init", "code", 16, code(INIT[system]))
        put("poll", "code", 25, code(LOOP[system]))
        put("vectors", "data", len(data)-6, b"\x00\x80"*3)
    elif system == "gb":
        put("entry", "code", 0x100, code(INIT[system][:1]))
        # Post-boot fixture. The header intentionally omits the boot ROM logo.
        put("header", "header", 0x103, bytes(0x150-0x103))
        put("init", "code", 0x150, code(INIT[system][1:]))
        put("poll", "code", 0x158, code(LOOP[system]))
        data[0x14d] = (-sum(data[0x134:0x14d])-25) & 255
        data[0x14e:0x150] = (sum(data) & 65535).to_bytes(2, "big")
    else:
        put("init", "code", 0, code(INIT[system]))
        put("poll", "code", 4, code(LOOP[system]))
        checksum = (sum(data[:0x7ff0]) & 65535).to_bytes(2, "little")
        put("header", "header", 0x7ff0, b"TMR SEGA  " + checksum + bytes([0,0,0,0x6c]))
    return bytes(data), regions


def build(out):
    source = Path(__file__).read_bytes()
    (out/"counter.py").write_bytes(source)
    (out/"canonical-art.json").write_bytes(canonical({"tiles": []}))
    manifest = {"sources": {"counter.py": sha(source)}, "roms": {}}
    for system in CORES:
        data, _ = image(system)
        (out/f"counter.{system}").write_bytes(data)
        manifest["roms"][system] = {"sha256": sha(data)}
    (out/"build.json").write_bytes(canonical(manifest))


def inventory(system, project):
    data, regions = image(system)
    start = 16 if system == "nes" else 0
    captured = {node["address"]: node for node in project["instructions"].values()}
    result = []

    def add(name, kind, a, b):
        bank, addr = divmod(a-start, 16384)
        if system == "nes":
            addr += 0x8000
            if a == 0:
                bank, addr = 0, 0
        else:
            addr = a
        instructions = []
        if kind == "code":
            i = a
            while i < b:
                node = captured[addr+i-a]
                n = node["length"]
                assert n and i+n <= b and node["bytes"] == data[i:i+n].hex()
                instructions.append(dict(id=node["id"], offset=str(i), length=str(n),
                                         location=node["location"], bytes=node["bytes"],
                                         fetchBackings=node["fetchBackings"]))
                i += n
        result.append(dict(id=name, kind=kind, offset=str(a), length=str(b-a),
                           bank=bank, address=addr, sha256=sha(data[a:b]), reviewed=True,
                           instructions=instructions, evidence=["counter.py", name]))

    cursor = 0
    for name, kind, a, b in regions + [("", "", len(data), len(data))]:
        while cursor < a:
            end = min(a, start + ((cursor-start)//16384+1)*16384)
            assert set(data[cursor:end]) == {255}
            add(f"fill-{cursor}", "padding", cursor, end)
            cursor = end
        assert cursor == a
        if name:
            add(name, kind, a, b)
        cursor = b
    return result


def ledger(out, src, dst, projects):
    def rom(system):
        data, _ = image(system)
        record = dict(core=CORES[system], sha256=sha(data), size=str(len(data)))
        if system == "nes":
            record.update(prgOffset="16", prgBytes="16384")
        return record

    source = inventory(src, projects[src])
    target = inventory(dst, projects[dst])
    contract = "Post-boot zero counter; sample button 1 per poll, add one modulo 256 when held."
    reviewed = dict(contracts=["counter"], implemented=True, reviewed=True,
                    evidence=["counter.py authored instruction sequences and capture comparison"])
    mappings = []
    for region in source:
        if region["kind"] == "padding":
            continue
        targets = []
        for r in target:
            if r["kind"] == "padding" or (r["id"] == "poll") != (region["id"] == "poll"):
                continue
            targets.append({k:r[k] for k in ("offset","length","address","bank","sha256")})
        mappings.append(dict(id="map-"+region["id"], sourceRegions=[region["id"]],
                             kind="translation" if region["id"]=="poll" else "replacement",
                             targets=targets, instructions=[i["id"] for i in region["instructions"]], **reviewed))
    manifest = (out/"build.json").read_bytes()
    return dict(version=1, revision="1", source=rom(src), target=rom(dst), inventory=source,
                mappings=mappings, contracts=[dict(id="counter", text=contract, sha256=sha(contract.encode()))],
                model=dict(banks=[0], entryPoints=[f"0:{ENTRY[src]:04x}"], reviewed=True,
                           evidence=["counter.py"], ramExecution=False, stackBytes=1),
                assumptions=["Post-boot, interrupts disabled, bounded input schedule, no graphics or sound."],
                hardware=[dict(id="controller", **reviewed)], controlFlow=[dict(id="poll-loop", **reviewed)],
                buildSha256=sha(manifest), sourceSha256=sha(canonical(json.loads(manifest)["sources"])),
                assetSha256=sha((out/"canonical-art.json").read_bytes()), supplementalEvidence=[],
                verification=[], requiredScenarios=["idle-press-hold-release-other-press"])
