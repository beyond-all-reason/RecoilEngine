#!/bin/bash
#
# Headless midgame-snapshot save/load roundtrip harness.
#
# Run 1: starts a local game with a fixed seed, finds the commander, issues
#        move orders (including a burst right before the snapshot so the unit
#        has pending path state), writes a raw midgame snapshot at frame T1
#        (via /MidgameSave, the same serializer used by live midgame joins),
#        then dumps the full synced game state at frame T2.
#
# Run 2: starts a fresh game loading that snapshot from T1 (SaveFile=.mgss),
#        and dumps the game state again at frame T2.
#
# The two state dumps must be identical (apart from the lazily-mutated COB
# opcode cache checksum, which is normalized away). This reproduces state
# restore bugs such as moving units diverging in pathfinding after a join.
#
# Usage:
#   run-snapshot-roundtrip.sh [options]
#
# Options:
#   --client <path>    spring-headless binary (default: build-amd64-linux/spring-headless)
#   --ta-dir <dir>     Tech Annihilation checkout/archive (default: cloned into --cache)
#   --game <name>      gametype (default: "Tech Annihilation $VERSION")
#   --map <name>       mapname (default: SpeedMetalQuattroV2)
#   --spring-data <d>  SpringData directory (default: $HOME/.spring)
#   --t1 <n>           frame to take the snapshot (default: 60)
#   --t2 <n>           frame to compare state (default: 120)
#   --port <n>         UDP port for the local game (default: 8459)
#   --timeout <n>      per-run timeout in seconds (default: 180)
#   --cache <dir>      persistent cache dir for TA checkout + archive cache
#                      (default: /tmp/snapshot-roundtrip-cache)
#   --keep             keep the workdir on exit
#   --prefix <dir>     parent for the workdir (default: /tmp)
#   -h|--help          show this help

set -u

REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"

CLIENT="${SNAPSHOT_CLIENT:-}"
TA_DIR="${SNAPSHOT_TA_DIR:-}"
GAME="${SNAPSHOT_GAME:-Tech Annihilation \$VERSION}"
MAP="${SNAPSHOT_MAP:-SpeedMetalQuattroV2}"
SPRING_DATA="${SNAPSHOT_SPRING_DATA:-$HOME/.spring}"
T1=60
T2=120
PORT=8459
TIMEOUT=180
KEEP=0
PREFIX="/tmp"
CACHE=""

while [ $# -gt 0 ]; do
	case "$1" in
		--client)      CLIENT="$2";      shift 2 ;;
		--ta-dir)      TA_DIR="$2";      shift 2 ;;
		--game)        GAME="$2";        shift 2 ;;
		--map)         MAP="$2";         shift 2 ;;
		--spring-data) SPRING_DATA="$2"; shift 2 ;;
		--t1)          T1="$2";          shift 2 ;;
		--t2)          T2="$2";          shift 2 ;;
		--port)        PORT="$2";        shift 2 ;;
		--timeout)     TIMEOUT="$2";     shift 2 ;;
		--cache)       CACHE="$2";       shift 2 ;;
		--keep)        KEEP=1;           shift ;;
		--prefix)      PREFIX="$2";      shift 2 ;;
		-h|--help)     grep '^#' "$0" | sed -n '4,45p'; exit 0 ;;
		*) echo "unknown option: $1" >&2; exit 2 ;;
	esac
done

if [ -z "$CLIENT" ]; then
	for candidate in \
		"$REPO_ROOT/build-amd64-linux/spring-headless" \
		"$REPO_ROOT/build/spring-headless"; do
		if [ -x "$candidate" ]; then
			CLIENT="$candidate"
			break
		fi
	done
fi
if [ -z "$CLIENT" ] || [ ! -x "$CLIENT" ]; then
	echo "spring-headless not found/executable: ${CLIENT:-<auto>}" >&2
	exit 2
fi

if [ ! -d "$SPRING_DATA" ]; then
	echo "SpringData directory not found: $SPRING_DATA" >&2
	exit 2
fi

CACHE="${CACHE:-$PREFIX/snapshot-roundtrip-cache}"
mkdir -p "$CACHE"

if [ -z "$TA_DIR" ]; then
	TA_DIR="$CACHE/TA.sdd"
	if [ ! -f "$TA_DIR/modinfo.lua" ]; then
		echo "== cloning Tech Annihilation master into $TA_DIR =="
		if ! git clone --depth 1 https://github.com/techannihilation/TA "$TA_DIR"; then
			echo "FAIL: could not clone TA; pass --ta-dir <checkout>" >&2
			exit 2
		fi
	fi
fi
if [ ! -f "$TA_DIR/modinfo.lua" ]; then
	echo "TA directory has no modinfo.lua: $TA_DIR" >&2
	exit 2
fi

WORK=$(mktemp -d "$PREFIX/snapshot-roundtrip.XXXXXX")
WRITE="$WORK/write"
SNAP="$WORK/snap1.mgss"

cleanup() {
	if [ "$KEEP" != "1" ]; then
		rm -rf "$WORK"
	else
		echo "kept workdir: $WORK"
	fi
}
trap cleanup EXIT

echo "== snapshot roundtrip rig =="
echo "   client: $CLIENT"
echo "   TA dir: $TA_DIR"
echo "   game:   $GAME   map: $MAP"
echo "   frames: snapshot T1=$T1, compare T2=$T2"
echo "   work:   $WORK"

mkdir -p "$WRITE/LuaUI/Widgets" "$WRITE/games"
ln -sfn "$TA_DIR" "$WRITE/games/TA.sdd"

# LuaUI's TA entry point loads the engine's base LuaUI files from the raw
# filesystem; provide them in the write-dir (first raw data directory).
cp -a "$REPO_ROOT/cont/LuaUI/." "$WRITE/LuaUI/"

if [ -d "$CACHE/archive-cache" ]; then
	mkdir -p "$WRITE/cache"
	cp -a "$CACHE/archive-cache/." "$WRITE/cache/"
fi

# Scripted actions live in a LuaUI widget. Its GameFrame callin runs at exact
# simulation frames; order messages sent before T1 are captured by the
# snapshot, and after T1 neither run issues any orders.
cat > "$WRITE/LuaUI/Widgets/zz_snapshot_roundtrip.lua" <<EOF
function widget:GetInfo()
	return {
		name = "SnapshotRoundtripHarness",
		desc = "Headless midgame snapshot save/load roundtrip harness",
		author = "recoil validation",
		license = "GPL v2 or later",
		layer = 0,
		enabled = true,
	}
end

local T1 = $T1
local T2 = $T2
local SNAP = "$SNAP"

local commander
local restored = false

local function log(s) Spring.Echo("HARNESS " .. s) end

function widget:Initialize()
	local f = Spring.GetGameFrame()
	restored = (f > 0)
	log("init frame=" .. tostring(f) .. " restored=" .. tostring(restored))
end

function widget:GameStart()
	log("gamestart")
end

function widget:GameFrame(n)
	if not restored and n == 2 then
		Spring.SendCommands("cheat")
		return
	end

	if not restored and n == 5 then
		local units = Spring.GetTeamUnits(Spring.GetMyTeamID())
		log("frame5 units=" .. tostring(#units))
		for _, id in ipairs(units) do
			local def = Spring.GetUnitDefID(id)
			local x, y, z = Spring.GetUnitPosition(id)
			local ud = UnitDefs and UnitDefs[def]
			log("unit " .. id .. " " .. tostring(ud and ud.name) .. string.format(" pos=%.1f,%.1f,%.1f", x, y, z))
			if not commander then commander = id end
		end
		if commander then
			local ux, _, uz = Spring.GetUnitPosition(commander)
			Spring.GiveOrderToUnit(commander, CMD.MOVE, {ux + 600, 0, uz}, {})
		end
		return
	end

	if not restored and n == 15 and commander then
		local ux, _, uz = Spring.GetUnitPosition(commander)
		Spring.GiveOrderToUnit(commander, CMD.MOVE, {ux, 0, uz + 500}, {})
		return
	end

	-- Burst of move orders right before T1: keeps a pending lookahead path
	-- (CGroundMoveType::nextPathId / deletePathId) active when the snapshot is
	-- written, which is what diverges for moving units after a restore.
	if not restored and n >= T1 - 5 and n < T1 and commander then
		local ux, _, uz = Spring.GetUnitPosition(commander)
		local dx = ((n % 2) == 0) and 400 or -400
		local dz = ((n % 3) - 1) * 250
		Spring.GiveOrderToUnit(commander, CMD.MOVE, {ux + dx, 0, uz + dz}, {})
		return
	end

	if not restored and n == T1 then
		log("taking snapshot at frame " .. tostring(n))
		Spring.SendCommands("MidgameSave " .. SNAP)
		return
	end

	if n == T2 then
		log("dumping state at frame " .. tostring(n))
		Spring.SendCommands("DumpState " .. T2 .. " " .. T2 .. " 1 true")
		return
	end

	if n == T2 + 5 then
		Spring.SendCommands("quitforce")
	end
end
EOF

cat > "$WORK/run1.sdf" <<EOF
[GAME]
{
	HostIP=127.0.0.1;
	HostPort=$PORT;
	IsHost=1;
	MyPlayerName=Harness;
	Gametype=$GAME;
	MapName=$MAP;
	StartPosType=0;
	FixedRNGSeed=123123;
	NumPlayers=1;
	[player0]
	{
		Name=Harness;
		Team=0;
		Side=ARM;
	}
	[team0]
	{
		TeamLeader=0;
		AllyTeam=0;
	}
	[allyteam0]
	{
		NumAllies=0;
	}
	[modoptions]
	{
		LuaGaia=0;
	}
}
EOF

cat > "$WORK/run2.sdf" <<EOF
[GAME]
{
	SaveFile=$SNAP;
}
EOF

make_cfg() {
	cat > "$1" <<EOF
SpringLogPath=$2
LogFlushLevel=0
SpringData=$SPRING_DATA
EOF
}

run_engine() { # run-name script cfg log
	local name="$1" script="$2" cfg="$3" log="$4"
	local rc
	SPRING_ISOLATED= timeout "$TIMEOUT" "$CLIENT" --nocolor \
		--config "$cfg" --write-dir "$WRITE" "$script" >"$log" 2>&1
	rc=$?
	if [ "$rc" != "0" ]; then
		echo "FAIL: $name exited with code $rc" >&2
		tail -n 30 "$log" >&2 2>/dev/null
		tail -n 40 "${cfg%.cfg}-infolog.txt" >&2 2>/dev/null
		exit 1
	fi
}

collect_dump() { # run-name dest
	local name="$1" dest="$2" f
	local found=""
	for f in "$WRITE"/ServerGameState-*.txt; do
		[ -e "$f" ] || continue
		found="$f"
		break
	done
	if [ -z "$found" ]; then
		echo "FAIL: $name did not produce a state dump" >&2
		exit 1
	fi
	mv -- "$found" "$dest"
}

echo "== [$((SECONDS))s] run 1: playing + snapshot at frame $T1 =="
make_cfg "$WORK/run1.cfg" "$WORK/run1-infolog.txt"
run_engine "run 1" "$WORK/run1.sdf" "$WORK/run1.cfg" "$WORK/run1.log"

if [ ! -s "$SNAP" ]; then
	echo "FAIL: snapshot was not written: $SNAP" >&2
	tail -n 40 "$WORK/run1-infolog.txt" >&2 2>/dev/null
	exit 1
fi
grep -q "wrote midgame snapshot for frame $T1" "$WORK/run1-infolog.txt" || {
	echo "FAIL: snapshot log line missing (snapshot may be from the wrong frame)" >&2
	exit 1
}
collect_dump "run 1" "$WORK/state_original.txt"

# persist archive scan cache for subsequent runs
mkdir -p "$CACHE/archive-cache"
cp -a "$WRITE/cache/." "$CACHE/archive-cache/" 2>/dev/null || true

echo "== [$((SECONDS))s] run 2: restoring snapshot and comparing at frame $T2 =="
make_cfg "$WORK/run2.cfg" "$WORK/run2-infolog.txt"
run_engine "run 2" "$WORK/run2.sdf" "$WORK/run2.cfg" "$WORK/run2.log"
grep -q "LoadMidgameSnapshot.*trailer frame=$T1" "$WORK/run2-infolog.txt" || {
	echo "WARN: snapshot load log line not found" >&2
}
collect_dump "run 2" "$WORK/state_restored.txt"

# The COB script interpreter lazily rewrites CALL opcodes to LUA_CALL/REAL_CALL
# in its shared CCobFile cache; this cache is not (and need not be) part of the
# saved state, so normalize its checksum out of the comparison.
normalize_dump() {
	sed -E 's/(code cs) [0-9]+/\1 <cache>/' "$1" > "$2"
}
normalize_dump "$WORK/state_original.txt" "$WORK/state_original.norm"
normalize_dump "$WORK/state_restored.txt" "$WORK/state_restored.norm"

if diff -u "$WORK/state_original.norm" "$WORK/state_restored.norm" > "$WORK/state.diff"; then
	echo "PASS: restored state matches original state at frame $T2"
	exit 0
fi

echo "FAIL: state at frame $T2 differs after loading the snapshot" >&2
head -n 120 "$WORK/state.diff" >&2
exit 1
