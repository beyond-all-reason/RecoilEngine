#!/usr/bin/env python3
# This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
"""Compare QTPFS cache hits and rebuilds on two headless loopback clients."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import time

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("engine", type=Path)
parser.add_argument("game", type=Path, help="Beyond-All-Reason checkout")
parser.add_argument("map", type=Path, help="All That Glitters v2.2.3 archive")
parser.add_argument("output", type=Path, help="new directory for both clients")
args = parser.parse_args()
output = args.output.resolve()
output.mkdir(parents=True, exist_ok=False)
host, guest = output / "host", output / "guest"
for root in (host, guest):
    overlay = root / "games/check.sdd"
    (overlay / "luarules/gadgets").mkdir(parents=True)
    (root / "games/BAR.sdd").symlink_to(args.game.resolve(), target_is_directory=True)
    (root / "maps").mkdir()
    (root / "maps" / args.map.name).symlink_to(args.map.resolve())
    (overlay / "modinfo.lua").write_text('return {name="QTPFS Test", version="test-300-abcdef0", modtype=1, depend={"Beyond All Reason $VERSION"}}\n')
    (overlay / "luaui.lua").write_text("-- no widgets\n")
    shutil.copyfile(Path(__file__).with_name("check.lua"), overlay / "luarules/gadgets/check.lua")
    (root / "springsettings.cfg").write_text("LogFlush=1\nNoSound=1\nWorkerThreadCount=4\nPathingThreadCount=4\n")

(host / "start.txt").write_text("""[GAME] {
    MapName=All That Glitters v2.2.3; GameType=QTPFS Test test-300-abcdef0;
    IsHost=1; HostIP=127.0.0.1; HostPort=0; MyPlayerName=Host;
    GameStartDelay=0; StartPosType=0; FixedRNGSeed=123; RecordDemo=0;
    MaxSpeed=10; MinSpeed=10;
    [MODOPTIONS] { deathmode=neverend; }
    [PLAYER0] { Name=Host; Team=0; }
    [PLAYER1] { Name=Guest; Team=1; }
    [TEAM0] { TeamLeader=0; AllyTeam=0; }
    [TEAM1] { TeamLeader=1; AllyTeam=1; }
    [ALLYTEAM0] {}
    [ALLYTEAM1] {}
}
""")


def start(root, log):
    command = [str(args.engine.resolve()), "--isolation", "--write-dir", str(root), str(root / "start.txt")]
    with log.open("w") as stream:
        return subprocess.Popen(command, cwd=root, stdout=stream, stderr=subprocess.STDOUT)


def run(label, host_hit, guest_hit):
    logs = [root / (label + ".log") for root in (host, guest)]
    clients = [start(host, logs[0])]
    try:
        deadline = time.monotonic() + 120
        while True:
            match = re.search(r"successfully bound socket on port (\d+)", logs[0].read_text(errors="replace"))
            if match:
                break
            if clients[0].poll() is not None or time.monotonic() > deadline:
                raise RuntimeError(f"Host did not start, see {logs[0]}")
            time.sleep(0.1)
        (guest / "start.txt").write_text(
            f"[GAME] {{ IsHost=0; HostIP=127.0.0.1; HostPort={match[1]}; MyPlayerName=Guest; }}"
        )
        clients.append(start(guest, logs[1]))
        for client, log in zip(clients, logs):
            if client.wait(timeout=180) != 0:
                raise RuntimeError(f"Client failed, see {log}")
    finally:
        for client in clients:
            if client.poll() is None:
                client.kill()
                client.wait()

    results = []
    for path, hit in zip(logs, (host_hit, guest_hit)):
        log = path.read_text(errors="replace")
        expected = "[QTPFS] Restored " if hit else "[QTPFS] Initial cache miss, saved"
        checksum = re.search(r"pfs-checksum: ([0-9a-fA-F]+)", log)
        trace = re.findall(r"\[QTPFS test\] (\d+) (.+)", log)
        if expected not in log or not checksum or re.search("DESYNC|Sync error|RunCallInTraceback", log):
            raise RuntimeError(f"Expected {expected} and no sync errors, see {path}")
        if [int(f) for f, _ in trace] != list(range(30, 361, 30)) or len({p for _, p in trace}) < 2:
            raise RuntimeError(f"Missing movement samples, see {path}")
        results.append((checksum[1], trace))
    if results[0] != results[1]:
        raise RuntimeError(f"Clients disagree in {label}")
    print(f"{label} passed with checksum {results[0][0]}", flush=True)
    return results[0]


reference = run("cold", False, False)
for root, label in ((guest, "host-hit"), (host, "guest-hit")):
    snapshot, = (root / "cache/paths").glob("qtpfs-*.gz")
    with snapshot.open("r+b") as stream:
        stream.truncate(128)
    if run(label, root == guest, root == host) != reference:
        raise RuntimeError(f"{label} differs from cold start")


def fill_cache(root, spare):
    directory = root / "cache/paths"
    active, = directory.glob("qtpfs-*.gz")
    match = re.fullmatch(r"qtpfs-(\d+\.\d+\.\d+)-([0-9a-f]{16})-300-([0-9a-f]{16}-[0-9a-f]{16}\.gz)", active.name)
    if not match:
        raise RuntimeError(f"Expected release and game build in {active.name}")
    release, engine, archives = match.groups()
    mib = 1 << 20
    limit = (active.stat().st_size + mib - 1) // mib + spare
    with (root / "springsettings.cfg").open("a") as settings:
        settings.write(f"\nQTPFSCacheMaxMB={limit}\n")

    # Newest files first by write time, oldest first by release and game build.
    candidates = [
        directory / f"qtpfs-{archives}",
        directory / f"qtpfs-0.0.1-{engine}-999-{archives}",
        directory / f"qtpfs-{release}-{engine}-99-{archives}",
        directory / f"qtpfs-{release}-{engine}-100-{archives}",
        directory / f"qtpfs-9999.1.1-{engine}-1-{archives}",
    ]
    for index, path in enumerate(candidates):
        with path.open("xb") as stream:
            stream.truncate(mib)
        os.utime(path, (10000 - index, 10000 - index))
    os.utime(active, (1, 1))
    unrelated = directory / "qtpfs-other.gz"
    unrelated.write_bytes(b"keep")
    link = directory / f"qtpfs-0.0.2-{engine}-1-{archives}"
    link.symlink_to(unrelated)
    return candidates[:-spare], [active, unrelated, link] + candidates[-spare:]


# The host must keep the active file even though both other survivors have newer timestamps.
# The guest must keep both older game builds ahead of an older engine.
checks = [fill_cache(host, 2), fill_cache(guest, 3)]
if run("prune", True, True) != reference:
    raise RuntimeError("Pruning changed the simulation")
for removed, kept in checks:
    if any(path.exists() for path in removed) or not all(path.exists() for path in kept):
        raise RuntimeError(f"Unexpected cache contents in {kept[0].parent}")
