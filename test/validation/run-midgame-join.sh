#!/bin/bash
#
# Midgame-join snapshot test rig.
#
# Launches a dedicated server, a playing client (provider), then a second
# client (joiner) that connects mid-game so the host-side HTTP snapshot
# transport is exercised end to end:
#
#   joiner connects -> server elects provider -> provider serializes+zstd+
#   POSTs state to host HTTP server -> host caches + notifies joiner over UDP
#   -> joiner GETs + applies snapshot
#
# Exits 0 on a completed midgame join (detected in the server log), 1 on a
# failed transfer, 2 on infra errors (missing binary/content, timeouts).
#
# Usage:
#   run-midgame-join.sh [options]
#
# Options:
#   --server <path>   spring-dedicated binary   (default: $REPO/build/spring-dedicated)
#   --client <path>   spring-headless binary    (default: $REPO/build/spring-headless)
#   --port <n>        UDP+HTTP port             (default: 8452)
#   --game <name>     gametype                  (default: Tech Annihilation test-12035-aaa42a4)
#   --map <name>      mapname                   (default: SpeedMetalQuattroV2)
#   --delay <n>       seconds after game start before the joiner connects (default: 100)
#   --timeout <n>     max seconds to wait for the transfer to complete     (default: 360)
#   --keep            keep workdir and processes on failure (for inspection)
#   --prefix <dir>    parent for the workdir (default: /tmp)
#   --cache <dir>     persistent parent for client write-dirs (default: $PREFIX/midgame-clients-cache).
#                     Client archive-scanner caches live here and survive between runs, so
#                     subsequent runs skip the multi-minute cold scan.
#
# Environment: MIDGAME_SERVER, MIDGAME_CLIENT override the binaries.

set -u

REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"

SERVER="${MIDGAME_SERVER:-$REPO_ROOT/build/spring-dedicated}"
CLIENT="${MIDGAME_CLIENT:-$REPO_ROOT/build/spring-headless}"
PORT=8452
GAME="Tech Annihilation test-12035-aaa42a4"
MAP="SpeedMetalQuattroV2"
PROVIDER="Player1"
JOINER="Joiner"
JOIN_DELAY=100
TIMEOUT=360
KEEP=0
PREFIX="/tmp"
CACHE=""

while [ $# -gt 0 ]; do
	case "$1" in
		--server)   SERVER="$2";   shift 2 ;;
		--client)   CLIENT="$2";   shift 2 ;;
		--port)     PORT="$2";     shift 2 ;;
		--game)     GAME="$2";     shift 2 ;;
		--map)      MAP="$2";      shift 2 ;;
		--delay)    JOIN_DELAY="$2"; shift 2 ;;
		--timeout)  TIMEOUT="$2";  shift 2 ;;
		--keep)     KEEP=1;         shift ;;
		--prefix)   PREFIX="$2";   shift 2 ;;
		--cache)    CACHE="$2";    shift 2 ;;
		-h|--help)  grep '^#' "$0" | sed -n '4,30p'; exit 0 ;;
		*) echo "unknown option: $1" >&2; exit 2 ;;
	esac
done

if [ ! -x "$SERVER" ]; then echo "spring-dedicated not found/executable: $SERVER" >&2; exit 2; fi
if [ ! -x "$CLIENT" ]; then echo "spring-headless not found/executable: $CLIENT" >&2; exit 2; fi

WORK=$(mktemp -d "$PREFIX/midgame-join.XXXXXX")
CACHE=${CACHE:-"$PREFIX/midgame-clients-cache"}
for N in 1 2; do
	mkdir -p "$CACHE/d$N"
done

declare -a PIDS=()
cleanup() {
	local p
	for p in "${PIDS[@]}"; do
		kill -TERM "$p" 2>/dev/null
	done
	sleep 2
	for p in "${PIDS[@]}"; do
		kill -KILL "$p" 2>/dev/null
	done
	if [ "$KEEP" != "1" ]; then
		rm -rf "$WORK"
	else
		echo "kept workdir: $WORK"
	fi
}
trap cleanup EXIT

echo "== midgame-join rig =="
echo "   server: $SERVER"
echo "   client: $CLIENT"
echo "   port:   $PORT   game: $GAME   map: $MAP"
echo "   joiner connects $JOIN_DELAY s after game start, transfer timeout ${TIMEOUT}s"

# ---------------------------------------------------------------------------
# 1. write the start scripts + per-process configs
# ---------------------------------------------------------------------------
cat > "$WORK/server.sdf" <<EOF
[GAME]
{
	HostIP=0.0.0.0;
	HostPort=$PORT;
	IsHost=1;
	MyPlayerName=$PROVIDER;
	Gametype=$GAME;
	MapName=$MAP;
	StartPosType=3;
	fixedrngseed=123123;
	NumPlayers=1;
	AllowSpectatorJoin=1;
	[player0]
	{
		Name=$PROVIDER;
		Team=0;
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
}
EOF

# clients need to be able to see the running server (specify 127.0.0.1)
for N in 1 2; do
	cat > "$WORK/c$N.txt" <<EOF
[GAME]
{
	HostIP=127.0.0.1;
	HostPort=$PORT;
	IsHost=0;
	MyPlayerName=$([ "$N" = "1" ] && echo "$PROVIDER" || echo "$JOINER");
}
EOF
	cat > "$WORK/c$N.cfg" <<EOF
# exclusive config for test client $N
SpringLogPath=$WORK/c$N-infolog.txt
LogFlushLevel=0
SpringData=/home/tiziano/.spring
EOF
done

# dedicated server: the anonymous mid-game joiner must be allowed to join with
# a name that is not in the start script. CONFIG cannot express this for called
# dedicated binaries: `AllowSpectatorJoin=1` equals the serialized bool default
# and gets stripped by RemoveDefaults, any other spelling (true/on) fails the
# bool istringstream parse in Clamp(). So it is carried in the SCRIPT (GAME\
# AllowSpectatorJoin), which the engine currently reads only via a temporary
# uncommitted hook in GameServer::Initialize. InitialNetworkTimeout is the
# window (seconds) the server waits for its first client before shutting down.
cat > "$WORK/server.cfg" <<EOF
# exclusive config for the dedicated test server
InitialNetworkTimeout=300
SpringLogPath=$WORK/server-infolog.txt
LogFlushLevel=0
SpringData=/home/tiziano/.spring
EOF


# ---------------------------------------------------------------------------
# helpers
# ---------------------------------------------------------------------------
wait_log() { # file regex timeout_seconds -> 0 on match, 1 on timeout
	local file="$1" re="$2" timeout_s="$3" t0
	t0=$(date +%s)
	while true; do
		if [ -f "$file" ] && grep -qE "$re" "$file" 2>/dev/null; then
			return 0
		fi
		if [ $(( $(date +%s) - t0 )) -ge "$timeout_s" ]; then
			return 1
		fi
		sleep 1
	done
}

wait_port() { # port timeout_seconds -> 0 when TCP connect succeeds
	local port="$1" timeout_s="$2" t0
	t0=$(date +%s)
	while true; do
		if (echo > /dev/tcp/127.0.0.1/"$port") 2>/dev/null; then
			return 0
		fi
		if [ $(( $(date +%s) - t0 )) -ge "$timeout_s" ]; then
			return 1
		fi
		sleep 1
	done
}

# ---------------------------------------------------------------------------
# 2. dedicated server
# ---------------------------------------------------------------------------
# SPRING_ISOLATED= puts the engine in isolation mode with an empty isolated
# dir: it then uses the binary's own dir (portable) plus SpringData (content
# in ~/.spring) as datadirs. This avoids picking up the compile-time
# SPRING_DATADIR (CMAKE_INSTALL_PREFIX=/home/tiziano/recoil_instajoin), whose
# base/spring would collide with build/base/spring ("duplicate base content").
echo "== [$((SECONDS))s] starting dedicated server =="
SPRING_ISOLATED= "$SERVER" --nocolor --sleeptime 1 --config "$WORK/server.cfg" "$WORK/server.sdf" >"$WORK/server.log" 2>&1 &
PIDS+=($!)

if ! wait_port "$PORT" 180; then
	echo "FAIL: server did not open port $PORT within 180s" >&2
	tail -n 20 "$WORK/server.log" >&2
	exit 2
fi
echo "== [$((SECONDS))s] server listening on port $PORT =="
grep -n "Server started\|SnapshotHttpServer" "$WORK/server-infolog.txt" "$WORK/server.log" 2>/dev/null | head -3

# ---------------------------------------------------------------------------
# 3. client 1 (provider / playing client)
# ---------------------------------------------------------------------------
echo "== [$((SECONDS))s] starting client 1 ($PROVIDER) =="
SPRING_ISOLATED= "$CLIENT" --nocolor --config "$WORK/c1.cfg" --write-dir "$CACHE/d1" "$WORK/c1.txt" >"$WORK/client1.log" 2>&1 &
PIDS+=($!)

if ! wait_log "$WORK/server-infolog.txt" "Connection established \(given id 0\)" 120; then
	echo "FAIL: client 1 never connected" >&2
	exit 2
fi
echo "== [$((SECONDS))s] client 1 connected =="

# wait until the client finished loading and the sim started
# ([Game::Load][8] = last load sub-step, right before gameplay begins)
if ! wait_log "$WORK/c1-infolog.txt" "\[Game::Load\]\[8\]" 420; then
	echo "FAIL: client 1 never finished loading" >&2
	tail -n 30 "$WORK/c1-infolog.txt" >&2 2>/dev/null
	exit 2
fi
echo "== [$((SECONDS))s] game started =="

# ---------------------------------------------------------------------------
# 4. wait JOIN_DELAY, then start the joiner
# ---------------------------------------------------------------------------
echo "== waiting ${JOIN_DELAY}s before starting the joiner =="
sleep "$JOIN_DELAY"

echo "== [$((SECONDS))s] starting client 2 ($JOINER) =="
SPRING_ISOLATED= "$CLIENT" --nocolor --config "$WORK/c2.cfg" --write-dir "$CACHE/d2" "$WORK/c2.txt" >"$WORK/client2.log" 2>&1 &
PIDS+=($!)

if ! wait_log "$WORK/server-infolog.txt" "midgame join via snapshot" 60; then
	echo "note: no 'midgame join via snapshot' decision line yet" >&2
fi
if ! wait_log "$WORK/server-infolog.txt" "requesting midgame snapshot" 60; then
	echo "note: server has not requested a snapshot from a provider yet" >&2
fi

# ---------------------------------------------------------------------------
# 5. wait for the transfer result
# ---------------------------------------------------------------------------
echo "== waiting for the snapshot transfer to complete (timeout ${TIMEOUT}s) =="

# success / failure markers (server log + both client infologs).
# The SpringLogPath config points each process at its own file; LogFlushLevel=0
# makes them update in real time so we can react while the transfer runs.
SV_LOG="$WORK/server-infolog.txt"
C1_LOG="$WORK/c1-infolog.txt"
C2_LOG="$WORK/c2-infolog.txt"

t0=$(date +%s)
RESULT="timeout"
while [ $(( $(date +%s) - t0 )) -lt "$TIMEOUT" ]; do
	if grep -qE "applied, flushed" "$SV_LOG" 2>/dev/null; then
		RESULT="pass"; break
	fi
	if grep -qE "applied midgame snapshot" "$C2_LOG" 2>/dev/null; then
		RESULT="pass"; break
	fi
	if grep -qE "falling back to full cache replay" "$SV_LOG" 2>/dev/null; then
		RESULT="aborted"; break
	fi
	if grep -qE "snapshot preparation failed|compression failed|\[SnapshotHttpClient::PostSnapshot\].*(failed|error)|connect to .* failed" "$C1_LOG" 2>/dev/null; then
		RESULT="provider_error"; break
	fi
	if grep -qE "snapshot download failed" "$C2_LOG" 2>/dev/null; then
		RESULT="joiner_error"; break
	fi
	# bail early if the joiner left (server aborts the transfer)
	if grep -qE "Player.*left the game" "$SV_LOG" 2>/dev/null; then
		RESULT="aborted"; break
	fi
	sleep 1
done

elapsed=$(( $(date +%s) - t0 ))

echo
echo "=========================================================================="
echo "RESULT: $RESULT (transfer window: ${elapsed}s)"
echo "=========================================================================="

echo "--- server: join decision / transfer lines ---"
grep -nE "midgame join via|requesting midgame snapshot|snapshot ready|applied, flushed|transfer aborted|game snapshot" "$SV_LOG" 2>/dev/null
echo "--- client 1 (provider): snapshot lines ---"
grep -nE "SnapshotHttp|midgame snapshot|snapshot" "$C1_LOG" 2>/dev/null | grep -vi "ReloadController" | head -40
echo "--- client 2 (joiner): snapshot lines ---"
grep -nE "SnapshotHttp|midgame snapshot|snapshot|Game::Game" "$C2_LOG" 2>/dev/null | head -40

if [ "$RESULT" != "pass" ]; then
	echo "--- raw tail: server ---"
	tail -n 25 "$SV_LOG" 2>/dev/null
	echo "--- raw tail: client 1 ---"
	tail -n 25 "$C1_LOG" 2>/dev/null
	echo "--- raw tail: client 2 ---"
	tail -n 25 "$C2_LOG" 2>/dev/null
fi

[ "$RESULT" = "pass" ] && exit 0
[ "$RESULT" = "aborted" ] || [ "$RESULT" = "provider_error" ] || [ "$RESULT" = "joiner_error" ] && exit 1
exit 2