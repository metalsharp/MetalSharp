#!/bin/sh
set -eu

backend=$1
home=${METALSHARP_HOME:?METALSHARP_HOME must be set}
sock="$home/run/backend.sock"

"$backend" >/tmp/metalsharp-c-backend.stdout.$$ 2>/tmp/metalsharp-c-backend.stderr.$$ &
pid=$!
cleanup() {
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
    rm -f "/tmp/metalsharp-c-backend.stdout.$$" "/tmp/metalsharp-c-backend.stderr.$$"
    rm -rf "$home"
}
trap cleanup EXIT INT TERM

ready=0
i=0
while [ "$i" -lt 50 ]; do
    if response=$(curl --silent --fail --unix-socket "$sock" "http://localhost/status" 2>/dev/null); then
        ready=1
        break
    fi
    i=$((i + 1))
    sleep 0.1
done
[ "$ready" -eq 1 ]

printf '%s' "$response" | python3 -c '
import json, os, sys
v = json.load(sys.stdin)
assert v["ok"] is True
assert v["version"] == "1.7.0"
assert v["dev_mode"] is False
assert v["metalsharp_home"] == os.environ["METALSHARP_HOME"]
assert isinstance(v["pid"], int) and v["pid"] > 0
'

config=$(curl --silent --fail --unix-socket "$sock" "http://localhost/config")
printf '%s' "$config" | python3 -c '
import json, sys
v = json.load(sys.stdin)
assert v["ok"] is True
assert v["controllerInput"] == "off"
assert v["msync"] is True
assert v["retinaMode"] is False
assert v["windowMode"] == "default"
assert v["gameResolution"] == "default"
'

curl --silent --fail --request POST --header 'Content-Type: application/json' \
    --data '{"graphicsRuntimeLogs":true,"controllerInput":"X","msync":false,"retinaMode":false,"windowMode":"windowed","gameResolution":"1920x1080"}' \
    --unix-socket "$sock" "http://localhost/config" >/dev/null
config_after=$(curl --silent --fail --unix-socket "$sock" "http://localhost/config")
printf '%s' "$config_after" | python3 -c '
import json, sys
v = json.load(sys.stdin)
assert v["graphicsRuntimeLogs"] is True
assert v["graphics_runtime_logs"] is True
assert v["controllerInput"] == "x"
assert v["msync"] is False
assert v["retinaMode"] is False
assert v["windowMode"] == "windowed"
assert v["gameResolution"] == "1920x1080"
'

progress=$(curl --silent --fail --unix-socket "$sock" "http://localhost/update/progress")
printf '%s' "$progress" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["status"] == "idle" and v["percent"] == 0'
migration_check=$(curl --silent --fail --unix-socket "$sock" "http://localhost/update/migrate/check")
printf '%s' "$migration_check" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v == {"ok": True, "needed": False, "reason": "fresh_install"}'
migration_progress=$(curl --silent --fail --unix-socket "$sock" "http://localhost/update/migrate/progress")
printf '%s' "$migration_progress" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["status"] == "idle" and v["total"] == 0'
migration_report=$(curl --silent --fail --unix-socket "$sock" "http://localhost/update/migrate/report")
printf '%s' "$migration_report" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["status"] == "idle" and v["entries"] == []'
dmg=$(curl --silent --fail --unix-socket "$sock" "http://localhost/update/dmg-path")
printf '%s' "$dmg" | python3 -c 'import json, sys; assert json.load(sys.stdin)["ok"] is False'
cleanup_updates=$(curl --silent --fail --request POST --unix-socket "$sock" "http://localhost/update/cleanup")
printf '%s' "$cleanup_updates" | python3 -c 'import json, sys; assert json.load(sys.stdin)["ok"] is True'

setup=$(curl --silent --fail --unix-socket "$sock" "http://localhost/setup/state")
printf '%s' "$setup" | python3 -c '
import json, sys
v = json.load(sys.stdin)
assert v["ok"] is True
assert v["completed"] is False
assert v["savedCompleted"] is False
assert v["step"] == 0
assert v["deviceName"] == ""
assert v["dxmtRuntime"]["current"] is False
'
curl --silent --fail --request POST --header 'Content-Type: application/json' \
    --data '{"step":2,"completed":true,"deviceName":"Test Host","steamApiKeySet":true}' \
    --unix-socket "$sock" "http://localhost/setup/save" >/dev/null
setup_after=$(curl --silent --fail --unix-socket "$sock" "http://localhost/setup/state")
printf '%s' "$setup_after" | python3 -c '
import json, sys
v = json.load(sys.stdin)
assert v["savedCompleted"] is True
assert v["completed"] is False
assert v["step"] == 2
assert v["deviceName"] == "Test Host"
assert v["steamApiKeySet"] is True
assert v["runtimeMigrationRequired"] is True
'
install_progress=$(curl --silent --fail --unix-socket "$sock" "http://localhost/setup/install-progress")
printf '%s' "$install_progress" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["status"] == "idle" and v["step"] == 0 and v["total"] == 0'
installing=$(curl --silent --fail --unix-socket "$sock" "http://localhost/setup/installing")
printf '%s' "$installing" | python3 -c 'import json, sys; assert json.load(sys.stdin) == {"installing": False}'
mtsp=$(curl --silent --request POST --header 'Content-Type: application/json' --data '{"appid":1234,"pipeline":"vkd3d"}' --unix-socket "$sock" "http://localhost/mtsp/prepare")
printf '%s' "$mtsp" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] is False and v["appid"] == 1234'
bottles=$(curl --silent --fail --unix-socket "$sock" "http://localhost/bottles")
printf '%s' "$bottles" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and isinstance(v["bottles"], list)'
mkdir -p "$home/smoke-input"
printf 'smoke' > "$home/smoke-input/Game.exe"
printf 'cover' > "$home/smoke-input/cover.png"
sharp_install=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data "{\"srcPath\":\"$home/smoke-input/Game.exe\",\"name\":\"Smoke Game\"}" --unix-socket "$sock" "http://localhost/sharp-library/install")
printf '%s' "$sharp_install" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["app"]["name"] == "Smoke Game" and v["app"]["install_dir"].endswith("/smoke-input")'
sharp_id=$(printf '%s' "$sharp_install" | python3 -c 'import json, sys; print(json.load(sys.stdin)["app"]["id"])')
mkdir -p "$home/runtime/wine/bin"
printf '#!/bin/sh\nprintf "%%s|%%s|%%s\\n" "$METALSHARP_PIPELINE" "$PWD" "$1" > "$METALSHARP_HOME/sharp-launch-check"\nprintf "%%s|%%s\\n" "${SMOKE_TUNING:-}" "$(ps -o nice= -p $$ | tr -d " ")" > "$METALSHARP_HOME/sharp-tuning-check"\n' > "$home/runtime/wine/bin/metalsharp-wine"
chmod +x "$home/runtime/wine/bin/metalsharp-wine"
# Game Settings > Advanced: the program's variables and priority reach it, and launch.local.env sits beside it.
tuning=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data "{\"provider\":\"windows\",\"id\":\"$sharp_id\",\"env\":\"SMOKE_TUNING=\\\"on air\\\"\",\"lowPriority\":true}" --unix-socket "$sock" "http://localhost/game-tuning")
printf '%s' "$tuning" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["envList"] == ["SMOKE_TUNING=on air"] and v["lowPriority"] is True'
tuning_get=$(curl --silent --fail --unix-socket "$sock" "http://localhost/game-tuning?provider=windows&id=$sharp_id")
printf '%s' "$tuning_get" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["env"] == "SMOKE_TUNING=\"on air\"" and v["cpuCores"] == 0'
tuning_bad=$(curl --silent --request POST --header 'Content-Type: application/json' --data "{\"provider\":\"windows\",\"id\":\"$sharp_id\",\"env\":\"WINEPREFIX=/tmp\"}" --unix-socket "$sock" "http://localhost/game-tuning")
printf '%s' "$tuning_bad" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] is False and "WINEPREFIX" in v["error"]'
sharp_launch=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data "{\"id\":\"$sharp_id\",\"engine\":\"d3dmetal\"}" --unix-socket "$sock" "http://localhost/sharp-library/launch")
printf '%s' "$sharp_launch" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["pipeline"] == "d3dmetal"'
for _ in $(seq 1 50); do test -f "$home/sharp-launch-check" && break; sleep 0.02; done
test -f "$home/sharp-launch-check"
expected_sharp_work_dir=$(cd "$home/smoke-input" && pwd -P)
grep -F "d3dmetal|$expected_sharp_work_dir|explorer" "$home/sharp-launch-check"
for _ in $(seq 1 50); do test -s "$home/sharp-tuning-check" && break; sleep 0.02; done
grep -Fx "on air|10" "$home/sharp-tuning-check"
grep -Fx "SMOKE_TUNING=on air" "$home/smoke-input/.metalsharp/launch.local.env"
cover_set=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data "{\"id\":\"$sharp_id\",\"coverPath\":\"$home/smoke-input/cover.png\"}" --unix-socket "$sock" "http://localhost/sharp-library/set-cover")
printf '%s' "$cover_set" | python3 -c 'import json, sys; assert json.load(sys.stdin)["ok"]'
curl --silent --fail --unix-socket "$sock" "http://localhost/sharp-library/cover?id=$sharp_id" -o "$home/smoke-cover.png"
cmp "$home/smoke-cover.png" "$home/sharp-library/$sharp_id.png"
sharp_library=$(curl --silent --fail --unix-socket "$sock" "http://localhost/sharp-library")
printf '%s' "$sharp_library" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and len(v["apps"]) == 1'
launcher_status_code=$(curl --silent --output /dev/null --write-out '%{http_code}' --unix-socket "$sock" "http://localhost/sharp-library/launchers/status")
test "$launcher_status_code" = "404"
epic_status=$(curl --silent --fail --unix-socket "$sock" "http://localhost/sharp-library/epic/status")
printf '%s' "$epic_status" | python3 -c 'import json, os, sys; v=json.load(sys.stdin); assert v["ok"] and not v["toolAvailable"] and not v["authenticated"] and v["toolVersion"] == "0.21.0" and v["configPath"] == os.environ["METALSHARP_HOME"] + "/epic/legendary"'
thegamesdb_key_status=$(curl --silent --fail --unix-socket "$sock" "http://localhost/sharp-library/epic/thegamesdb-api-key")
printf '%s' "$thegamesdb_key_status" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and not v["configured"]'
thegamesdb_key_save=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"key":"smoke-api-key"}' --unix-socket "$sock" "http://localhost/sharp-library/epic/thegamesdb-api-key")
printf '%s' "$thegamesdb_key_save" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["configured"]'
thegamesdb_key_status=$(curl --silent --fail --unix-socket "$sock" "http://localhost/sharp-library/epic/thegamesdb-api-key")
printf '%s' "$thegamesdb_key_status" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["configured"]'
epic_auth_invalid=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"code":"short"}' --unix-socket "$sock" "http://localhost/sharp-library/epic/auth")
printf '%s' "$epic_auth_invalid" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert not v["ok"] and "authorization code" in v["error"]'
epic_progress_invalid=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"appName":"../../escape"}' --unix-socket "$sock" "http://localhost/sharp-library/epic/progress")
printf '%s' "$epic_progress_invalid" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert not v["ok"] and v["error"] == "invalid Epic app name"'
epic_cancel_idle=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"appName":"SmokeEpic"}' --unix-socket "$sock" "http://localhost/sharp-library/epic/cancel")
printf '%s' "$epic_cancel_idle" | python3 -c 'import json, sys; assert json.load(sys.stdin)["ok"]'
epic_initialize_invalid=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"appName":"SmokeEpic","pipeline":"unknown","mouseMode":"no-recenter"}' --unix-socket "$sock" "http://localhost/sharp-library/epic/initialize")
printf '%s' "$epic_initialize_invalid" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert not v["ok"] and "pipeline" in v["error"]'
epic_stop_all=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{}' --unix-socket "$sock" "http://localhost/sharp-library/epic/stop-all")
printf '%s' "$epic_stop_all" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["stopped"] == 0'
library_locations=$(curl --silent --fail --unix-socket "$sock" "http://localhost/library-locations")
printf '%s' "$library_locations" | python3 -c 'import json, os, sys; v=json.load(sys.stdin); assert v["ok"] and v["volumes"][0]["id"] == "internal" and v["volumes"][0]["root"] == os.environ["HOME"] + "/Games" and all(v["locations"][k] is None for k in ("ubisoft", "battlenet", "rockstar", "gog", "epic"))'
epic_needs_location=$(curl --silent --request POST --header 'Content-Type: application/json' --data '{"appName":"SmokeEpic"}' --write-out '\n%{http_code}' --unix-socket "$sock" "http://localhost/sharp-library/epic/install")
printf '%s' "$epic_needs_location" | python3 -c 'import json, sys; body, code = sys.stdin.read().rsplit("\n", 1); v=json.loads(body); assert code == "409" and not v["ok"] and v["needs_location"] and v["error"] == "Choose where Epic games go first"'
library_bad=$(curl --silent --output /dev/null --write-out '%{http_code}' --request POST --header 'Content-Type: application/json' --data '{"launcher":"gog","volume":"/Volumes/Not Connected"}' --unix-socket "$sock" "http://localhost/library-locations/set")
[ "$library_bad" = "400" ] || { echo "library-locations/set with an unknown drive returned $library_bad"; exit 1; }
library_set=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"launcher":"gog","volume":"internal"}' --unix-socket "$sock" "http://localhost/library-locations/set")
printf '%s' "$library_set" | python3 -c 'import json, os, sys; v=json.load(sys.stdin); assert v["ok"] and v["path"] == os.environ["HOME"] + "/Games/MetalSharp GOG Games" and os.path.isdir(v["path"])'
mkdir -p "$home/GameJolt/Smoke Windows Game/bin" "$home/GameJolt/Smoke Mac.app"
printf 'smoke' > "$home/GameJolt/Smoke Windows Game/bin/game.exe"
printf 'cover' > "$home/GameJolt/Smoke Windows Game/cover.png"
gamejolt=$(curl --silent --fail --unix-socket "$sock" "http://localhost/gamejolt")
printf '%s' "$gamejolt" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and len(v["games"]) == 2 and any(g["native"] for g in v["games"]) and any(g["cover_path"] for g in v["games"])'
gog_import=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"productId":"smoke-gog","title":"Smoke GOG"}' --unix-socket "$sock" "http://localhost/sharp-library/gog/import")
printf '%s' "$gog_import" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["game"]["productId"] == "smoke-gog"'
mkdir -p "$home/tools" "$home/gog-play/Game" "$home/gog"
printf '{}' > "$home/gog-play/Game/goggame-424242.info"
cat > "$home/tools/gogdl" <<'EOF'
#!/bin/sh
printf '%s\n' "$@" > "$METALSHARP_HOME/gog-launch-args"
printf 'pipeline=%s\ndllpath=%s\ndyld=%s\noverrides=%s\nvkicd=%s\nwindow=%s\nresolution=%s\nmsync=%s\n' \
  "$METALSHARP_PIPELINE" "$WINEDLLPATH" "$DYLD_FALLBACK_LIBRARY_PATH" "$WINEDLLOVERRIDES" "$VK_ICD_FILENAMES" \
  "$METALSHARP_GAME_WINDOW_MODE" "$METALSHARP_GAME_RESOLUTION" "$WINEMSYNC" > "$METALSHARP_HOME/gog-launch-env"
EOF
chmod +x "$home/tools/gogdl"
mkdir -p "$home/runtime/wine/bin"
cat > "$home/runtime/wine/bin/metalsharp-wine" <<'EOF'
#!/bin/bash
export WINEDLLPATH="$MS_LIB/wine/x86_64-windows:$MS_LIB/wine/i386-windows"
export DYLD_FALLBACK_LIBRARY_PATH="$MS_LIB:$MS_LIB/wine/x86_64-unix:${DYLD_FALLBACK_LIBRARY_PATH}"
export VK_ICD_FILENAMES="/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json"
printf 'dll=%s\ndyld=%s\nvkicd=%s\ninsert=%s\n' "$WINEDLLPATH" "${DYLD_FALLBACK_LIBRARY_PATH:-}" "${VK_ICD_FILENAMES:-}" "${DYLD_INSERT_LIBRARIES:-}" > "$METALSHARP_HOME/wrapper-env"
EOF
chmod +x "$home/runtime/wine/bin/metalsharp-wine"
mkdir -p "$home/bottles/gog-prefix/prefix"
cat > "$home/runtime/wine/bin/wineserver" <<'EOF'
#!/bin/sh
printf '%s|%s\n' "$1" "$WINEPREFIX" >> "$METALSHARP_HOME/wineserver-stop"
[ "$1" = "-k" ]
EOF
chmod +x "$home/runtime/wine/bin/wineserver"
python3 - <<'PY'
import json
import os
from pathlib import Path

home = Path(os.environ["METALSHARP_HOME"])
game = home / "gog-play" / "Game"
(home / "gog" / "library.json").write_text(json.dumps({
    "games": [{
        "productId": "424242",
        "title": "GOG Launch Regression",
        "platform": "windows",
        "slug": "gog_launch_regression",
        "imageUrl": "https://example.invalid/cover.jpg",
        "iconUrl": None,
        "installRoot": str(home / "gog-play"),
        "gameFolder": str(game),
        "primaryExe": "Game.exe",
        "primaryTaskName": "Play",
        "installed": True,
        "running": False,
        "status": "installed",
        "downloadSizeBytes": 12,
        "diskSizeBytes": 34,
        "lastInstallPid": None,
        "lastLaunchPid": None,
        "lastLogPath": None,
        "lastError": None,
    }],
    "lastSyncAt": 1,
}))
PY
gog_play=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"productId":"424242","engine":"auto"}' --unix-socket "$sock" "http://localhost/sharp-library/gog/play")
printf '%s' "$gog_play" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["game"]["title"] == "GOG Launch Regression" and v["game"]["gameFolder"].endswith("/gog-play/Game")'
i=0
while [ ! -f "$home/gog-launch-args" ] && [ "$i" -lt 50 ]; do
    i=$((i + 1))
    sleep 0.02
done
[ -f "$home/gog-launch-args" ]
python3 - <<'PY'
import json
import os
from pathlib import Path

home = Path(os.environ["METALSHARP_HOME"])
args = (home / "gog-launch-args").read_text().splitlines()
assert args[:3] == ["--auth-config-path", str(home / "gog_store" / "auth.json"), "launch"]
assert args[3:5] == [str(home / "gog-play" / "Game"), "424242"]
assert args[args.index("--wine") + 1] == str(home / "cache" / "metalsharp-wine-game-launcher")
env = dict(line.split("=", 1) for line in (home / "gog-launch-env").read_text().splitlines())
assert env["window"] == "windowed" and env["resolution"] == "1920x1080" and env["msync"] == "0"
assert env["pipeline"] == "dxmt"
assert str(home / "runtime/wine/lib/dxmt/x86_64-windows") in env["dllpath"]
assert "d3d11" in env["overrides"] and "=n,b" in env["overrides"]
wrapper = (home / "runtime/wine/bin/metalsharp-wine").read_text()
assert "METALSHARP_ROUTE_ENV_V1" in wrapper
assert 'if [ -z "${METALSHARP_PIPELINE:-}" ] || [ -z "${WINEDLLPATH:-}" ]; then' in wrapper
assert 'elif [ "$METALSHARP_PIPELINE" != "vkd3d" ]; then' in wrapper
assert wrapper.startswith("#!/bin/bash\n# METALSHARP_DYLD_PASSTHROUGH_V1\n")
stat = (home / "runtime/wine/bin/metalsharp-wine").stat()
(home / "wine-wrapper-inode").write_text(f"{stat.st_dev}:{stat.st_ino}")
game = json.loads((home / "gog" / "library.json").read_text())["games"][0]
assert game["slug"] == "gog_launch_regression"
assert game["primaryExe"] == "Game.exe"
assert game["primaryTaskName"] == "Play"
assert game["downloadSizeBytes"] == 12 and game["diskSizeBytes"] == 34
PY
/bin/bash -c 'MS_LIB="$METALSHARP_HOME/runtime/wine/lib"; METALSHARP_PIPELINE=dxmt; WINEDLLPATH=/route/dxmt; DYLD_FALLBACK_LIBRARY_PATH=/route/dyld; VK_ICD_FILENAMES=/wrong; METALSHARP_DYLD_INSERT_LIBRARIES=/route/shim.dylib; . "$1"' _ "$home/runtime/wine/bin/metalsharp-wine"
cp "$home/wrapper-env" "$home/dxmt-wrapper-env"
/bin/bash -c 'MS_LIB="$METALSHARP_HOME/runtime/wine/lib"; unset METALSHARP_PIPELINE; WINEDLLPATH=/stale; DYLD_FALLBACK_LIBRARY_PATH=/custom; VK_ICD_FILENAMES=/custom; . "$1"' _ "$home/runtime/wine/bin/metalsharp-wine"
cp "$home/wrapper-env" "$home/default-wrapper-env"
/bin/bash -c 'MS_LIB="$METALSHARP_HOME/runtime/wine/lib"; METALSHARP_PIPELINE=vkd3d; WINEDLLPATH=/route/vkd3d; DYLD_FALLBACK_LIBRARY_PATH=/route/vkd3d-dyld; VK_ICD_FILENAMES=/route/vkd3d-icd; . "$1"' _ "$home/runtime/wine/bin/metalsharp-wine"
cp "$home/wrapper-env" "$home/vkd3d-wrapper-env"
python3 - <<'PY'
import os
from pathlib import Path
home = Path(os.environ["METALSHARP_HOME"])
read = lambda name: dict(line.split("=", 1) for line in (home / name).read_text().splitlines())
dxmt = read("dxmt-wrapper-env")
assert dxmt["dll"] == "/route/dxmt" and dxmt["dyld"].startswith("/route/dyld:") and not dxmt["vkicd"]
assert dxmt["insert"] == "/route/shim.dylib"
default = read("default-wrapper-env")
assert default["dll"] == str(home / "runtime/wine/lib/wine/x86_64-windows") + ":" + str(home / "runtime/wine/lib/wine/i386-windows")
assert default["vkicd"] == "/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json"
assert not default["insert"]
vkd3d = read("vkd3d-wrapper-env")
assert vkd3d["dll"] == "/route/vkd3d" and vkd3d["vkicd"] == "/route/vkd3d-icd"
PY
gog_stop=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"productId":"424242"}' --unix-socket "$sock" "http://localhost/sharp-library/gog/stop")
printf '%s' "$gog_stop" | python3 -c 'import json, sys; v=json.load(sys.stdin); g=v["game"]; assert v["ok"] and g["installed"] and not g["running"] and g["status"] == "installed" and g["installRoot"].endswith("/gog-play") and g["gameFolder"].endswith("/gog-play/Game")'
gog_after_stop=$(curl --silent --fail --unix-socket "$sock" "http://localhost/sharp-library/gog/games")
printf '%s' "$gog_after_stop" | python3 -c 'import json, sys; g=json.load(sys.stdin)["games"][0]; assert g["installed"] and not g["running"] and g["status"] == "installed" and g["slug"] == "gog_launch_regression" and g["primaryExe"] == "Game.exe"'
mkdir -p "$home/gog-play/Game/bin/x64"
printf 'Witcher 3 executable fixture' > "$home/gog-play/Game/bin/x64/witcher3.exe"
python3 - <<'PY'
import json
import os
from pathlib import Path
path = Path(os.environ["METALSHARP_HOME"]) / "gog" / "library.json"
library = json.loads(path.read_text())
library["games"][0]["title"] = "The Witcher 3: Wild Hunt"
path.write_text(json.dumps(library))
PY
rm -f "$home/gog-launch-args" "$home/gog-launch-env"
gog_witcher=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"productId":"424242","engine":"auto"}' --unix-socket "$sock" "http://localhost/sharp-library/gog/play")
printf '%s' "$gog_witcher" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["game"]["title"] == "The Witcher 3: Wild Hunt"'
i=0
while [ ! -f "$home/gog-launch-args" ] && [ "$i" -lt 50 ]; do
    i=$((i + 1))
    sleep 0.02
done
python3 - <<'PY'
import os
from pathlib import Path
home = Path(os.environ["METALSHARP_HOME"])
args = (home / "gog-launch-args").read_text().splitlines()
assert args[args.index("--override-exe") + 1] == str(home / "gog-play/Game/bin/x64/witcher3.exe")
PY
gog_witcher_stop=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"productId":"424242"}' --unix-socket "$sock" "http://localhost/sharp-library/gog/stop")
printf '%s' "$gog_witcher_stop" | python3 -c 'import json, sys; assert json.load(sys.stdin)["ok"]'
python3 - <<'PY'
import json
import os
from pathlib import Path
path = Path(os.environ["METALSHARP_HOME"]) / "gog" / "library.json"
library = json.loads(path.read_text())
library["games"][0]["title"] = "GOG Launch Regression"
path.write_text(json.dumps(library))
PY
rm -f "$home/gog-launch-args" "$home/gog-launch-env"
gog_vkd3d=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"productId":"424242","engine":"vkd3d"}' --unix-socket "$sock" "http://localhost/sharp-library/gog/play")
printf '%s' "$gog_vkd3d" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["game"]["title"] == "GOG Launch Regression"'
i=0
while [ ! -f "$home/gog-launch-env" ] && [ "$i" -lt 50 ]; do
    i=$((i + 1))
    sleep 0.02
done
python3 - <<'PY'
import os
from pathlib import Path
home = Path(os.environ["METALSHARP_HOME"])
env = dict(line.split("=", 1) for line in (home / "gog-launch-env").read_text().splitlines())
assert env["pipeline"] == "vkd3d"
assert str(home / "vkd3d/vkd3d-proton/x86_64-windows") in env["dllpath"]
assert env["vkicd"] == str(home / "runtime/wine/lib/moltenvk-vkmt/MoltenVK_icd.json")
wrapper_path = home / "runtime/wine/bin/metalsharp-wine"
assert "METALSHARP_ROUTE_ENV_V1" in wrapper_path.read_text()
stat = wrapper_path.stat()
assert f"{stat.st_dev}:{stat.st_ino}" == (home / "wine-wrapper-inode").read_text()
PY
gog_stop_all=$(curl --silent --fail --request POST --header 'Content-Length: 0' --unix-socket "$sock" "http://localhost/sharp-library/gog/stop-all")
printf '%s' "$gog_stop_all" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["stopped"] == 1'
gog_after_stop_all=$(curl --silent --fail --unix-socket "$sock" "http://localhost/sharp-library/gog/games")
printf '%s' "$gog_after_stop_all" | python3 -c 'import json, sys; g=json.load(sys.stdin)["games"][0]; assert g["installed"] and not g["running"]'
python3 - <<'PY'
import os
from pathlib import Path
home = Path(os.environ["METALSHARP_HOME"])
stops = (home / "wineserver-stop").read_text().splitlines()
assert len(stops) == 3 and all(line == f"-k|{home}/bottles/gog-prefix/prefix" for line in stops)
PY
gog_launch_log=$(printf '%s' "$gog_vkd3d" | python3 -c 'import json, sys; print(json.load(sys.stdin)["logPath"])')
i=0
while ! grep -q 'gogdl exited' "$gog_launch_log" 2>/dev/null && [ "$i" -lt 50 ]; do
    i=$((i + 1))
    sleep 0.02
done
grep -q 'gogdl exited with Some(0)' "$gog_launch_log"
rm -rf "$home/logs/gog" "$home/gog-launch-args"

mkdir -p "$home/d3d-game" "$home/bottles/steam_1234"
printf 'smoke' > "$home/d3d-game/game.exe"
printf '%s' '{"id":"steam_1234","name":"Smoke Game","bottle_type":"steam","steam_app_id":1234,"prefix_path":"'$home'/prefix-steam","arch":"wow64","runtime_profile":"d3dmetal","preferred_pipeline":"d3dmetal","installed_components":[],"health":"new"}' > "$home/bottles/steam_1234/bottle.json"
d3d_save=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data "{\"appid\":1234,\"gameDir\":\"$home/d3d-game\",\"name\":\"Smoke D3DMetal\"}" --unix-socket "$sock" "http://localhost/d3dmetal/bottles/steam_1234/save")
printf '%s' "$d3d_save" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["state"]["name"] == "Smoke D3DMetal"'
d3d_status=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"appid":1234}' --unix-socket "$sock" "http://localhost/d3dmetal/bottles/steam_1234/status")
printf '%s' "$d3d_status" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["state"]["appid"] == 1234'
game_route=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"appid":4321}' --unix-socket "$sock" "http://localhost/game/resolve-routing")
printf '%s' "$game_route" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["pipeline"] == "vkd3d" and v["graphics_backend"] == "vkd3d-proton"'
mkdir -p "$home/games/4321/Smoke.app"
printf 'smoke' > "$home/games/4321/game.exe"
dual_info=$(curl --silent --fail --unix-socket "$sock" "http://localhost/game/dual-info?appid=4321")
printf '%s' "$dual_info" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["has_native_build"] and v["wine_dir"]'
mkdir -p "$home/games/777" "$home/assets/goldberg/x64"
printf 'goldberg-dll' > "$home/assets/goldberg/x64/steam_api64.dll"
goldberg_toggle=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"appid":777}' --unix-socket "$sock" "http://localhost/goldberg/toggle")
printf '%s' "$goldberg_toggle" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["goldberg_active"]'
goldberg_status=$(curl --silent --fail --unix-socket "$sock" "http://localhost/goldberg/status?appid=777")
printf '%s' "$goldberg_status" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["persisted_active"]'
dependency_validation=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"ids":["unknown-smoke-dependency"]}' --unix-socket "$sock" "http://localhost/setup/install-deps")
printf '%s' "$dependency_validation" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert not v["ok"] and v["results"][0]["error"] == "unknown dependency"'
redist_sources=$(curl --silent --fail --unix-socket "$sock" "http://localhost/bottles/redist-sources")
printf '%s' "$redist_sources" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and len(v["sources"]) == 11'
compatibility_matrix=$(curl --silent --fail --unix-socket "$sock" "http://localhost/bottles/compatibility-matrix")
printf '%s' "$compatibility_matrix" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and len(v["cases"]) == 8'
compatibility_record=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"id":"minecraft-installer","installerOpens":"smoke","notes":"smoke evidence"}' --unix-socket "$sock" "http://localhost/bottles/record-compatibility")
printf '%s' "$compatibility_record" | python3 -c 'import json, sys; v=json.load(sys.stdin); c=next(c for c in v["cases"] if c["id"] == "minecraft-installer"); assert v["ok"] and c["installer_opens"] == "smoke"'
bottle_sync=$(curl --silent --fail --request POST --unix-socket "$sock" "http://localhost/bottles/sync-steam")
printf '%s' "$bottle_sync" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["count"] == len(v["bottles"])'
mkdir -p "$home/bottles/doctor" "$home/doctor-prefix" "$home/doctor-game"
printf '{"id":"doctor","name":"Doctor","prefix_path":"%s/doctor-prefix","installed_components":[{"id":"x","state":"installed"}],"installed_app_detections":[{"name":"game"}],"game_install_path":"%s/doctor-game"}' "$home" "$home" > "$home/bottles/doctor/bottle.json"
bottle_doctor=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"id":"doctor"}' --unix-socket "$sock" "http://localhost/bottles/doctor")
printf '%s' "$bottle_doctor" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["report"]["ready"]'
directx_verify=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"id":"doctor"}' --unix-socket "$sock" "http://localhost/bottles/verify-directx")
printf '%s' "$directx_verify" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["missing_count"] > 0 and not v["complete"]'
mkdir -p "$home/runtime/wine/bin"
printf '#!/bin/sh\nexit 0\n' > "$home/runtime/wine/bin/metalsharp-wine"
chmod +x "$home/runtime/wine/bin/metalsharp-wine"
bottle_font=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"id":"doctor"}' --unix-socket "$sock" "http://localhost/bottles/apply-font-subs")
printf '%s' "$bottle_font" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["pid"] > 0'
bottle_prepare=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"id":"doctor"}' --unix-socket "$sock" "http://localhost/bottles/prepare")
printf '%s' "$bottle_prepare" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and "report" in v'
bottle_repair=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"id":"doctor","component":"wine-mono","dryRun":true}' --unix-socket "$sock" "http://localhost/bottles/repair-component")
printf '%s' "$bottle_repair" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["repair"]["status"] == "available"'
agility=$(curl --silent --fail --unix-socket "$sock" "http://localhost/setup/agility-versions")
printf '%s' "$agility" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["default"] == "1.619.3" and len(v["retail"]) == 13 and len(v["preview"]) == 11'
dependencies=$(curl --silent --fail --unix-socket "$sock" "http://localhost/setup/dependencies")
printf '%s' "$dependencies" | python3 -c '
import json, sys
v = json.load(sys.stdin)
assert v["ok"] is True
assert v["platform"] == "macos"
assert len(v["dependencies"]) == 9
assert {d["id"] for d in v["dependencies"]} == {"homebrew", "xcode_cli", "rosetta", "metalsharp_wine", "metalsharp_host_runtime", "dxmt_runtime", "mono", "moltenvk", "steam"}
'
device=$(curl --silent --fail --unix-socket "$sock" "http://localhost/setup/device-name")
printf '%s' "$device" | python3 -c '
import json, re, sys
v = json.load(sys.stdin)
assert v["ok"] is True
assert re.match(r"^[A-Za-z]+-[A-Za-z]+$", v["name"])
'

logs=$(curl --silent --fail --unix-socket "$sock" "http://localhost/logs")
printf '%s' "$logs" | python3 -c '
import json, sys
v = json.load(sys.stdin)
assert v["ok"] is True
# the log of the day, and the launch logs of the Windows programs launched above
assert len([entry for entry in v["logs"] if not entry["name"].startswith("launches/")]) == 1
# the backend start line, then only how the Windows programs launched above ended (their launch logs, issue 834):
# health checks on /status are not logged
lines = v["logs"][0]["lines"]
assert "backend started" in lines[0]
assert all("Launch ended:" in line or "Route changed from" in line for line in lines[1:])
assert not any("Backend status checked" in line for line in v["logs"][0]["lines"])
assert all("name" in entry and isinstance(entry["lines"], list) for entry in v["logs"])
'
stream=$(curl --silent --fail --unix-socket "$sock" "http://localhost/logs/stream?after=0")
printf '%s' "$stream" | python3 -c '
import json, sys
v = json.load(sys.stdin)
# the same lines as the log of the day: the backend start line, then how the programs launched above ended
assert v["ok"] is True and v["total"] == len(v["lines"]) >= 1
assert "backend started" in v["lines"][0]
assert all("Launch ended:" in line or "Route changed from" in line for line in v["lines"][1:])
'
crashes=$(curl --silent --fail --unix-socket "$sock" "http://localhost/logs/crash-reports")
printf '%s' "$crashes" | python3 -c 'import json, sys; assert json.load(sys.stdin) == {"ok": True, "reports": []}'

scan=$(curl --silent --fail --unix-socket "$sock" "http://localhost/scan")
printf '%s' "$scan" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] is True and isinstance(v["data"]["games"], list) and "steam" in v["data"]'
pipelines=$(curl --silent --fail --unix-socket "$sock" "http://localhost/mtsp/pipelines?appid=620")
printf '%s' "$pipelines" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] is True and v["appid"] == 620 and len(v["pipelines"]) == 6 and v["recommended"] == "vkd3d"'
dxmt_pipelines=$(curl --silent --fail --unix-socket "$sock" "http://localhost/mtsp/pipelines?appid=440")
printf '%s' "$dxmt_pipelines" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["recommended"] == "dxmt" and v["recommended_name"] == "DXMT"'
shape=$(curl --silent --fail --unix-socket "$sock" "http://localhost/mtsp/launch-shape?appid=620")
printf '%s' "$shape" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] is True and v["appid"] == 620 and v["pipeline"] == "vkd3d"'
rules=$(curl --silent --fail --unix-socket "$sock" "http://localhost/mtsp/default-rules")
printf '%s' "$rules" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] is True and isinstance(v["rules"], list)'

steam_status=$(curl --silent --fail --unix-socket "$sock" "http://localhost/steam/status")
printf '%s' "$steam_status" | python3 -c '
import json, sys
v = json.load(sys.stdin)
assert "installed" in v and "running" in v and "login_state" in v
'
steam_library=$(curl --silent --fail --unix-socket "$sock" "http://localhost/steam/library")
printf '%s' "$steam_library" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] is True and v["total"] == 0 and v["games"] == []'
steamapps="$home/prefix-steam/drive_c/Program Files (x86)/Steam/steamapps"
mkdir -p "$steamapps/common/Wolfenstein 3D"
cat > "$steamapps/appmanifest_2270.acf" <<'EOF'
"AppState"
{
    "appid"       "2270"
    "name"        "Wolfenstein 3D"
    "installdir"  "Wolfenstein 3D"
}
EOF
printf 'game' > "$steamapps/common/Wolfenstein 3D/WOLF3D.EXE"
mkdir -p "$steamapps/common/Team Fortress 2"
cat > "$steamapps/appmanifest_440.acf" <<'EOF'
"AppState"
{
    "appid"       "440"
    "name"        "Team Fortress 2"
    "installdir"  "Team Fortress 2"
}
EOF
printf 'game' > "$steamapps/common/Team Fortress 2/tf.exe"
steam_library_default=$(curl --silent --fail --unix-socket "$sock" "http://localhost/steam/library")
printf '%s' "$steam_library_default" | python3 -c 'import json, sys; v=json.load(sys.stdin); games={g["appid"]:g for g in v["games"]}; assert games[2270]["preferred_pipeline"] == "d3d9" and games[2270]["launch_method"] == "d3d9" and games[2270]["launch_method_name"] == "D3D9"; assert games[440]["preferred_pipeline"] == "dxmt" and games[440]["launch_method"] == "dxmt" and games[440]["launch_method_name"] == "DXMT"'
python3 -c 'import json, os; p=os.environ["METALSHARP_HOME"] + "/bottles/steam_2270/bottle.json"; v=json.load(open(p)); assert v["preferred_pipeline"] == "d3d9" and v["runtime_profile"] == "d3d9"'
python3 -c 'import json, os; p=os.environ["METALSHARP_HOME"] + "/bottles/steam_440/bottle.json"; v=json.load(open(p)); assert v["preferred_pipeline"] == "dxmt" and v["runtime_profile"] == "dxmt"'
# A game Steam finished downloading (StateFlags 4) after MetalSharp first listed the library gets the time it was first
# seen installed, which puts it first in the library; games still downloading get none. The time is kept across
# scans, and an uninstalled game is forgotten, so installing it again counts as a new download.
mkdir -p "$steamapps/common/Portal"
cat > "$steamapps/appmanifest_400.acf" <<'EOF'
"AppState"
{
    "appid"       "400"
    "name"        "Portal"
    "StateFlags"  "4"
    "installdir"  "Portal"
}
EOF
printf 'game' > "$steamapps/common/Portal/hl2.exe"
steam_library_new=$(curl --silent --fail --unix-socket "$sock" "http://localhost/steam/library")
printf '%s' "$steam_library_new" | python3 -c '
import json, sys, time
v = json.load(sys.stdin)
games = {g["appid"]: g for g in v["games"]}
assert isinstance(games[400]["installed_at"], int) and abs(games[400]["installed_at"] - time.time()) < 600, games[400]
assert games[2270]["installed_at"] is None and games[440]["installed_at"] is None
'
first_seen=$(python3 -c 'import json, os; print(json.load(open(os.environ["METALSHARP_HOME"] + "/config/steam-installed-at.json"))["400"])')
sleep 1
steam_library_again=$(curl --silent --fail --unix-socket "$sock" "http://localhost/steam/library")
printf '%s' "$steam_library_again" | FIRST_SEEN="$first_seen" python3 -c '
import json, os, sys
games = {g["appid"]: g for g in json.load(sys.stdin)["games"]}
assert games[400]["installed_at"] == int(os.environ["FIRST_SEEN"]), games[400]
'
mv "$steamapps/appmanifest_400.acf" "$home/appmanifest_400.acf.away"
curl --silent --fail --unix-socket "$sock" "http://localhost/steam/library" >/dev/null
python3 -c 'import json, os; assert "400" not in json.load(open(os.environ["METALSHARP_HOME"] + "/config/steam-installed-at.json"))'
mv "$home/appmanifest_400.acf.away" "$steamapps/appmanifest_400.acf"
api=$(curl --silent --fail --unix-socket "$sock" "http://localhost/steam/api-key")
printf '%s' "$api" | python3 -c 'import json, sys; assert json.load(sys.stdin)["key"] == ""'
curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"key":"test-key"}' --unix-socket "$sock" "http://localhost/steam/save-api-key" >/dev/null
api_after=$(curl --silent --fail --unix-socket "$sock" "http://localhost/steam/api-key")
printf '%s' "$api_after" | python3 -c 'import json, sys; assert json.load(sys.stdin)["key"] == "test-key"'

cache=$(curl --silent --fail --unix-socket "$sock" "http://localhost/cache/size")
printf '%s' "$cache" | python3 -c '
import json, sys
v = json.load(sys.stdin)
assert v["ok"] is True
assert v["shader_cache"]["status"] == "empty"
assert v["pipeline_cache"]["status"] == "empty"
'
fx=$(curl --silent --fail --unix-socket "$sock" "http://localhost/metalfx/state")
printf '%s' "$fx" | python3 -c '
import json, sys
v = json.load(sys.stdin)
assert v["ok"] is True
assert v["enabled"] is False
assert v["factor"] == 2.0
'
curl --silent --fail --request POST --header 'Content-Type: application/json' \
    --data '{"enabled":true,"factor":1.75}' \
    --unix-socket "$sock" "http://localhost/metalfx/toggle" >/dev/null
curl --silent --fail --request POST --header 'Content-Type: application/json' \
    --data '{"enabled":false,"factor":1.75}' \
    --unix-socket "$sock" "http://localhost/metalfx/toggle" >/dev/null
fx_after=$(curl --silent --fail --unix-socket "$sock" "http://localhost/metalfx/state")
printf '%s' "$fx_after" | python3 -c '
import json, sys
v = json.load(sys.stdin)
assert v["enabled"] is False
assert v["factor"] == 1.75
assert v["conf_factor"] == 1.0
'
curl --silent --fail --request POST --header 'Content-Type: application/json' \
    --data '{"enabled":true,"factor":1.5}' \
    --unix-socket "$sock" "http://localhost/metalfx/toggle" >/dev/null
fx_15=$(curl --silent --fail --unix-socket "$sock" "http://localhost/metalfx/state")
printf '%s' "$fx_15" | python3 -c '
import json, sys
v = json.load(sys.stdin)
assert v["enabled"] is True
assert v["factor"] == 1.5
assert v["conf_factor"] == 1.5
'
curl --silent --fail --request POST --header 'Content-Type: application/json' \
    --data '{"enabled":false}' \
    --unix-socket "$sock" "http://localhost/metalfx/toggle" >/dev/null

handle_created=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"pid":4242,"object_type":"File","name":"\\\\Device\\\\test"}' --unix-socket "$sock" "http://localhost/kernel-translation/handle/create")
handle_raw=$(printf '%s' "$handle_created" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["entry"]["object_type"] == "File"; print(v["handle_raw"])')
handle_query=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data "{\"pid\":4242,\"handle\":$handle_raw}" --unix-socket "$sock" "http://localhost/kernel-translation/handle/query")
printf '%s' "$handle_query" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["TypeName"] == "File"'
handle_dup=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data "{\"pid\":4242,\"source_handle\":$handle_raw,\"access_mask\":2}" --unix-socket "$sock" "http://localhost/kernel-translation/handle/duplicate")
printf '%s' "$handle_dup" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["entry"]["access_mask"] == 2'
handle_seed=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"pid":99,"count":2}' --unix-socket "$sock" "http://localhost/kernel-translation/handle/seed-demo")
printf '%s' "$handle_seed" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["created"] == 2 and v["totalHandles"] == 2'
apc=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"thread_handle":256,"target_thread_id":300,"apc_routine":"0xDEAD"}' --unix-socket "$sock" "http://localhost/kernel-translation/apc/queue")
printf '%s' "$apc" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["entry"]["status"] == "Pending"'
apc_alert=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"thread_id":300}' --unix-socket "$sock" "http://localhost/kernel-translation/apc/test-alert")
printf '%s' "$apc_alert" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["pendingCount"] == 1 and v["remainingInQueue"] == 0'
apc_wait=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"thread_id":301}' --unix-socket "$sock" "http://localhost/kernel-translation/apc/wait-alertable")
printf '%s' "$apc_wait" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["status"] == "STATUS_WAIT_0"'
apc_context=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"thread_id":302,"pc":"0xDEADBEEF","sp":"0x12340000","x0":"0xAAAAAAAA","x1":"0xBBBBBBBB"}' --unix-socket "$sock" "http://localhost/kernel-translation/apc/set-thread-context")
printf '%s' "$apc_context" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["newContext"]["pc"] == "0xDEADBEEF"'
integrity=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"pid":123,"count":2}' --unix-socket "$sock" "http://localhost/kernel-translation/integrity/seed-demo")
printf '%s' "$integrity" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["created"] == 16'
drivers=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"name":"SmokeDriver"}' --unix-socket "$sock" "http://localhost/kernel-translation/driver/load")
printf '%s' "$drivers" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["driver"]["status"] == "Loaded"; print(v["driver_id"])' >/tmp/metalsharp-smoke-driver-id.$$
driver_id=$(cat /tmp/metalsharp-smoke-driver-id.$$); rm -f /tmp/metalsharp-smoke-driver-id.$$
device=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data "{\"driver_id\":$driver_id,\"device_name\":\"SmokeDevice\"}" --unix-socket "$sock" "http://localhost/kernel-translation/driver/create-device")
printf '%s' "$device" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["device"]["device_type"] == 34'
ob_registration=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"operation":"open_process"}' --unix-socket "$sock" "http://localhost/kernel-translation/ob/register-callback")
printf '%s' "$ob_registration" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["registration"]["active"] is True'
ob_protected=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"pid":9001,"name":"SmokeGame"}' --unix-socket "$sock" "http://localhost/kernel-translation/ob/protect-process")
printf '%s' "$ob_protected" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["protected"]["pid"] == 9001'
ob_operation=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"source_pid":1,"target_pid":9001,"operation":"open_process"}' --unix-socket "$sock" "http://localhost/kernel-translation/ob/simulate-operation")
printf '%s' "$ob_operation" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["operation_id"] > 0'
es_registration=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"callback_type":"process_notify"}' --unix-socket "$sock" "http://localhost/kernel-translation/es/register-callback")
printf '%s' "$es_registration" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["registration"]["active"] is True'
es_event=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"parent_pid":1,"child_pid":2,"action":"created","image_name":"smoke.exe"}' --unix-socket "$sock" "http://localhost/kernel-translation/es/fire-process-event")
printf '%s' "$es_event" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["event_id"] > 0'
es_ipc=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"direction":"outbound","message_type":"process"}' --unix-socket "$sock" "http://localhost/kernel-translation/es/create-ipc-channel")
printf '%s' "$es_ipc" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["channel"]["direction"] == "outbound"'
es_channels=$(curl --silent --fail --request POST --unix-socket "$sock" "http://localhost/kernel-translation/es/ipc-channels")
printf '%s' "$es_channels" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["count"] == 1'
thread_snapshot=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"pid":123}' --unix-socket "$sock" "http://localhost/kernel-translation/thread/snapshot")
printf '%s' "$thread_snapshot" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["thread_count"] == 1'
thread_watcher=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"pid":123}' --unix-socket "$sock" "http://localhost/kernel-translation/thread/create-watcher")
printf '%s' "$thread_watcher" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["watcher"]["active"] is True'
integration_install=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{}' --unix-socket "$sock" "http://localhost/kernel-translation/integration/extension-install")
printf '%s' "$integration_install" | python3 -c 'import json, sys; assert json.load(sys.stdin)["ok"] is True'
integration_log=$(curl --silent --fail --request POST --header 'Content-Type: application/json' --data '{"pid":123,"nt_syscall":"NtOpenProcess"}' --unix-socket "$sock" "http://localhost/kernel-translation/integration/log-translation")
printf '%s' "$integration_log" | python3 -c 'import json, sys; v=json.load(sys.stdin); assert v["ok"] and v["log"]["pid"] == 123'
abi=$(curl --silent --fail --unix-socket "$sock" "http://localhost/runtime/host-abi")
printf '%s' "$abi" | python3 -c '
import json, os, sys
v = json.load(sys.stdin)
assert v["ok"] is True
assert v["magic"] == "MSAB"
assert v["version"] == {"major": 2, "minor": 0}
assert v["steam_bridge"] == {"socket": os.environ["METALSHARP_HOME"] + "/run/steam-bridge.sock"}
'
bridge_status=$(curl --silent --fail --unix-socket "$sock" "http://localhost/steam/bridge-status")
printf '%s' "$bridge_status" | python3 -c '
import json, os, sys
v = json.load(sys.stdin)
assert v == {"ok": True, "running": False, "socket": os.environ["METALSHARP_HOME"] + "/run/steam-bridge.sock"}, v
'

status=$(curl --silent --output /dev/null --write-out '%{http_code}' --unix-socket "$sock" "http://localhost/not-a-route")
[ "$status" = 404 ]
method_status=$(curl --silent --request PUT --output /dev/null --write-out '%{http_code}' --unix-socket "$sock" "http://localhost/status")
[ "$method_status" = 405 ]
