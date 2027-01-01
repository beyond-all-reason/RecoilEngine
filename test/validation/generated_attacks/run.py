#!/usr/bin/env python3
# This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
"""Run generated attack regressions in a fresh BAR overlay."""
import argparse
from pathlib import Path
import shutil
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("engine", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--game", type=Path, required=True, help="BAR development checkout")
parser.add_argument("--map", type=Path, required=True, help="Quicksilver Remake 1.24 archive")
args = parser.parse_args()
root = args.output.resolve()
root.mkdir(parents=True, exist_ok=False)
overlay = root / "games/validation.sdd"
(overlay / "luarules/gadgets").mkdir(parents=True)
(root / "games/BAR.sdd").symlink_to(args.game.resolve(strict=True))
(root / "maps").mkdir()
(root / "maps" / args.map.name).symlink_to(args.map.resolve(strict=True))
(overlay / "modinfo.lua").write_text(
    'return {name="Generated Attacks", version="1", modtype=1, depend={"Beyond All Reason $VERSION"}}\n'
)
(overlay / "luaui.lua").write_text("-- Run without player widgets.\n")
shutil.copyfile(Path(__file__).with_name("check.lua"), overlay / "luarules/gadgets/test_generated_attacks.lua")
(root / "springsettings.cfg").write_text("NoSound=1\nWorkerThreadCount=4\n")
script = root / "startscript.txt"
script.write_text("""[GAME] {
    MapName=Quicksilver Remake 1.24;
    GameType=Generated Attacks 1;
    IsHost=1; HostIP=127.0.0.1; HostPort=0; MyPlayerName=Validation;
    GameStartDelay=0; StartPosType=0; FixedRNGSeed=1; RecordDemo=0;
    [MODOPTIONS] {deathmode=neverend;}
    [PLAYER0] {Name=Validation; Team=0;}
    [TEAM0] {TeamLeader=0; AllyTeam=0;}
    [TEAM1] {TeamLeader=0; AllyTeam=1;}
    [ALLYTEAM0] {}
    [ALLYTEAM1] {}
}
""")
run = [str(args.engine.resolve()), "--only-local", "--isolation", "--write-dir", str(root), str(script)]
log = root / "console.log"
with log.open("w") as output:
    subprocess.run(run, cwd=root, stdout=output, stderr=subprocess.STDOUT, timeout=180, check=True)
text = log.read_text(errors="replace")
for line in text.splitlines():
    if "[GeneratedAttacks]" in line:
        print(line)
if "[GeneratedAttacks] PASS" not in text or "RunCallInTraceback" in text:
    raise SystemExit(f"Validation failed. See {log}")
