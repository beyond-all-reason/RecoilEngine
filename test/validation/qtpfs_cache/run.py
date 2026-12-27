#!/usr/bin/env python3
# This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
"""Compare QTPFS cache hits and rebuilds on two headless loopback clients."""
import argparse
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
    (overlay / "modinfo.lua").write_text('return {name="QTPFS Test", version="1", modtype=1, depend={"Beyond All Reason $VERSION"}}\n')
    (overlay / "luaui.lua").write_text("-- no widgets\n")
    shutil.copyfile(Path(__file__).with_name("check.lua"), overlay / "luarules/gadgets/check.lua")
    (root / "springsettings.cfg").write_text("LogFlush=1\nNoSound=1\nWorkerThreadCount=4\nPathingThreadCount=4\n")

(host / "start.txt").write_text("""[GAME] {
    MapName=All That Glitters v2.2.3; GameType=QTPFS Test 1;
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
