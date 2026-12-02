#!/usr/bin/env bash
# Run the actual candidate in a disposable minimal desktop. No rebuilt app or
# Qt test fixture participates. This gate is deliberately not a USB/audio/GPU
# certification. File/folder/save choices must use the real desktop portal.
set -euo pipefail
umask 077

# Frame coordinates belong to the X11 client drawable, not the WM's frame.
# Kept as functions so software fixtures exercise the actual readiness policy.
onboarding_probe_filter() {
    printf 'crop=96:24:iw/2+144:ih-64,signalstats,metadata=mode=print:file=%s' "$1"
}
onboarding_is_painted() {
    awk -F= '/lavfi.signalstats.YMIN=/{lo=$2; haveLo=1}
             /lavfi.signalstats.YMAX=/{hi=$2; haveHi=1}
             END{exit !(haveLo && haveHi && lo < 64 && hi - lo > 20)}' "$1"
}
playlist_import_probe_filter() {
    printf 'crop=120:28:460:ih-112,signalstats,metadata=mode=print:file=%s' "$1"
}
playlist_import_is_painted() {
    awk -F= '/lavfi.signalstats.YMIN=/{lo=$2; haveLo=1}
             /lavfi.signalstats.YMAX=/{hi=$2; haveHi=1}
             END{exit !(haveLo && haveHi && lo < 64 && hi > 130 && hi - lo > 100)}' "$1"
}
# The update card's pink "check for updates" button (client coordinates, fixed
# 1400x920 window): Cr averages 183 with the card up and 128 without it.
update_card_probe_filter() {
    printf 'crop=120:20:1196:805,signalstats,metadata=mode=print:file=%s' "$1"
}
update_card_is_painted() {
    awk -F= '/lavfi.signalstats.VAVG=/{v=$2; have=1} END{exit !(have && v > 160)}' "$1"
}
photo_stage_probe_filter() {
    local region
    case $1 in
        albums) region=100:30:455:82 ;;
        draft) region=150:22:80:98 ;;
        saved-parent) region=155:26:320:328 ;;
        parent-open) region=140:24:450:136 ;;
        *) return 2 ;;
    esac
    printf 'crop=%s,signalstats,metadata=mode=print:file=%s' "$region" "$2"
}
photo_stage_is_painted() {
    local minimum
    case $1 in
        albums|parent-open) minimum=80 ;;
        draft) minimum=120 ;;
        saved-parent) minimum=150 ;;
        *) return 2 ;;
    esac
    awk -F= -v minimum="$minimum" '/lavfi.signalstats.YMIN=/{lo=$2; haveLo=1}
             /lavfi.signalstats.YMAX=/{hi=$2; haveHi=1}
             END{exit !(haveLo && haveHi && lo < 64 && hi > minimum && hi - lo > 40)}' "$2"
}
# Compare user-owned customization fields semantically, allowing only the
# automatic discovery cache to change. Evidence contains counts, never names,
# paths, JSON payloads or a copied profile. Both databases remain read-only.
check_collection_preservation() {
    local previous=$1 current=$2 report=$3 previous_sql columns summary db
    previous_sql=${previous//\'/\'\'}
    for db in "$previous" "$current"; do
        columns=$(sqlite3 -readonly "$db" "SELECT group_concat(name, ',') FROM pragma_table_info('collection_customizations');") || return 1
        if [[ $columns != kind,item_key,identity_json,art_path ]]; then
            printf 'FAIL: unexpected customization schema; comparison requires review.\n' > "$report"
            return 1
        fi
        if [[ $(sqlite3 -readonly "$db" "SELECT count(*) FROM collection_customizations WHERE NOT json_valid(identity_json);") != 0 ]]; then
            printf 'FAIL: invalid customization JSON.\n' > "$report"
            return 1
        fi
        if [[ $(sqlite3 -readonly "$db" "SELECT count(*) FROM collection_customizations WHERE json_type(identity_json) IS NOT 'object';") != 0 ]]; then
            printf 'FAIL: customization identity is not an object.\n' > "$report"
            return 1
        fi
    done
    summary=$(sqlite3 -readonly "$current" <<SQL
ATTACH '$previous_sql' AS previous;
PRAGMA query_only=ON;
WITH
lost AS (SELECT p.kind,p.item_key FROM previous.collection_customizations p
 WHERE NOT EXISTS (SELECT 1 FROM main.collection_customizations n WHERE n.kind=p.kind AND n.item_key=p.item_key)),
changed AS (SELECT p.kind,p.item_key FROM previous.collection_customizations p
 JOIN main.collection_customizations n USING(kind,item_key)
 WHERE p.rowid IS NOT n.rowid OR p.art_path IS NOT n.art_path OR EXISTS (
 SELECT fullkey,type,atom FROM json_tree(json_remove(p.identity_json,'\$._artworkDiscovery'))
 EXCEPT SELECT fullkey,type,atom FROM json_tree(json_remove(n.identity_json,'\$._artworkDiscovery')))
 OR EXISTS (
 SELECT fullkey,type,atom FROM json_tree(json_remove(n.identity_json,'\$._artworkDiscovery'))
 EXCEPT SELECT fullkey,type,atom FROM json_tree(json_remove(p.identity_json,'\$._artworkDiscovery')))),
added AS (SELECT n.* FROM main.collection_customizations n
 WHERE NOT EXISTS (SELECT 1 FROM previous.collection_customizations p WHERE p.kind=n.kind AND p.item_key=n.item_key)),
unsafe_added AS (SELECT * FROM added WHERE kind NOT IN ('artist','album') OR art_path IS NOT ''
 OR json_type(identity_json,'\$._artworkDiscovery') IS NOT 'object'
 OR EXISTS (SELECT 1 FROM json_each(identity_json) WHERE key != '_artworkDiscovery'))
SELECT 'missing_original_rows='||(SELECT count(*) FROM lost)
 UNION ALL SELECT 'changed_manual_rows='||(SELECT count(*) FROM changed)
 UNION ALL SELECT 'unsafe_added_rows='||(SELECT count(*) FROM unsafe_added)
 UNION ALL SELECT 'added_discovery_rows='||((SELECT count(*) FROM added)-(SELECT count(*) FROM unsafe_added))
 UNION ALL SELECT 'updated_discovery_rows='||(SELECT count(*) FROM previous.collection_customizations p
 JOIN main.collection_customizations n USING(kind,item_key)
 WHERE json_extract(p.identity_json,'\$._artworkDiscovery') IS NOT json_extract(n.identity_json,'\$._artworkDiscovery'));
SQL
    ) || { printf 'FAIL: customization comparison query failed.\n' > "$report"; return 1; }
    printf '%s\n' "$summary" > "$report"
    if grep -Eq '^(missing_original_rows|changed_manual_rows|unsafe_added_rows)=[1-9]' "$report"; then
        printf 'FAIL: user customization preservation.\n' >> "$report"
        return 1
    fi
    printf 'PASS: original customization keys, manual identity and art preserved; only discovery cache changes allowed.\n' >> "$report"
}
# Two one-time scanner passes (docs/VIDEO_TITLES.md), each only for an input
# without its sync_state marker. video_names_v2 re-reads stored video names:
# a renumbered row loses its episode details and is requeued. Then
# video_episode_lookup_v1 requeues every matched episode (tmdb_cached 1 to 0,
# its details kept until a lookup replaces them). A user-edited row never
# changes, and sync_state gains only those markers. The gate has no network,
# so no lookup can refill or replace details. Counts only in the evidence,
# never names or paths. Both databases stay read-only.
check_video_reread() {
    local previous=$1 current=$2 report=$3 previous_sql summary
    previous_sql=${previous//\'/\'\'}
    summary=$(sqlite3 -readonly "$current" <<SQL
ATTACH '$previous_sql' AS previous;
PRAGMA query_only=ON;
WITH
names_before AS (SELECT count(*) AS n FROM previous.sync_state WHERE key='video_names_v2'),
lookup_before AS (SELECT count(*) AS n FROM previous.sync_state WHERE key='video_episode_lookup_v1'),
video_roots AS (SELECT count(*) AS n FROM previous.watch_folders WHERE type IN ('movies','tv','anime','all')),
pairs AS (SELECT p.id, p.user_edited AS edited,
 (p.series IS NOT n.series OR p.season IS NOT n.season OR p.episode IS NOT n.episode) AS renumbered,
 (p.category IS NOT n.category) AS recategorized,
 (p.episode_title IS NOT n.episode_title OR p.description IS NOT n.description
  OR p.episode_tmdb_id IS NOT n.episode_tmdb_id OR p.episode_still IS NOT n.episode_still
  OR p.episode_air_date IS NOT n.episode_air_date OR p.episode_rating IS NOT n.episode_rating
  OR p.episode_runtime IS NOT n.episode_runtime) AS details_changed,
 (p.tmdb_cached IS NOT n.tmdb_cached) AS cached_changed,
 (p.tmdb_cached=1 AND n.tmdb_cached=0 AND COALESCE(p.user_edited,0)=0 AND p.tmdb_id>0
  AND p.season>0 AND p.episode>0) AS requeued,
 (n.episode_title='' AND n.description='' AND n.episode_tmdb_id=0 AND n.episode_still=''
  AND n.episode_air_date='' AND n.episode_rating=0 AND n.episode_runtime=0 AND n.tmdb_cached=0) AS details_cleared
 FROM previous.videos p JOIN main.videos n USING(id))
SELECT 'renumbered_rows='||(SELECT count(*) FROM pairs WHERE renumbered)
 UNION ALL SELECT 'recategorized_rows='||(SELECT count(*) FROM pairs WHERE recategorized)
 UNION ALL SELECT 'requeued_rows='||(SELECT count(*) FROM pairs WHERE NOT renumbered AND requeued)
 UNION ALL SELECT 'renumbered_rows_with_old_details='||(SELECT count(*) FROM pairs WHERE renumbered AND NOT details_cleared)
 UNION ALL SELECT 'kept_rows_with_changed_details='||(SELECT count(*) FROM pairs WHERE NOT renumbered
  AND (details_changed OR (cached_changed AND NOT (requeued AND (SELECT n FROM lookup_before)=0))))
 UNION ALL SELECT 'changed_user_edited_rows='||(SELECT count(*) FROM pairs WHERE COALESCE(edited,0)<>0 AND (renumbered OR recategorized OR details_changed OR cached_changed))
 UNION ALL SELECT 'changes_without_reread='||(SELECT CASE WHEN (SELECT n FROM names_before)=0 THEN 0 ELSE (SELECT count(*) FROM pairs WHERE renumbered OR recategorized) END)
 UNION ALL SELECT 'missing_sync_state_rows='||(SELECT count(*) FROM (SELECT key,value FROM previous.sync_state EXCEPT SELECT key,value FROM main.sync_state))
 UNION ALL SELECT 'unexpected_sync_state_rows='||(SELECT count(*) FROM (SELECT key,value FROM main.sync_state EXCEPT SELECT key,value FROM previous.sync_state)
  WHERE NOT (key='video_names_v2' AND value='1' AND (SELECT n FROM names_before)=0)
  AND NOT (key='video_episode_lookup_v1' AND value='1' AND (SELECT n FROM lookup_before)=0))
 UNION ALL SELECT 'missing_marker='||(SELECT CASE WHEN (SELECT n FROM video_roots)>0
  AND NOT (EXISTS (SELECT 1 FROM main.sync_state WHERE key='video_names_v2' AND value='1')
       AND EXISTS (SELECT 1 FROM main.sync_state WHERE key='video_episode_lookup_v1' AND value='1')) THEN 1 ELSE 0 END);
SQL
    ) || { printf 'FAIL: video re-read comparison query failed.\n' > "$report"; return 1; }
    printf '%s\n' "$summary" > "$report"
    if grep -Eq '^(renumbered_rows_with_old_details|kept_rows_with_changed_details|changed_user_edited_rows|changes_without_reread|missing_sync_state_rows|unexpected_sync_state_rows|missing_marker)=[1-9]' "$report"; then
        printf 'FAIL: video re-read changed more than the documented rows.\n' >> "$report"
        return 1
    fi
    printf 'PASS: one-time video passes; renumbered rows cleared, matched episodes requeued with their details, user edits and every other column preserved.\n' >> "$report"
}
# Cached audio-copy evidence must be invalidated when its source no longer
# matches the indexed stat fingerprint. Never permit a new/replaced audio hash.
check_track_fingerprint_preservation() {
    local previous=$1 current=$2 report=$3 previous_sql unsafe pathhex oldsize oldmtime oldctime source_path
    local stat_fields size modified created currentmtime currentctime rows missing=0 changed=0 rejected=0
    previous_sql=${previous//\'/\'\'}
    unsafe=$(sqlite3 -readonly "$current" "ATTACH '$previous_sql' AS previous; SELECT count(*) FROM previous.tracks p JOIN main.tracks n USING(id) WHERE p.audio_fingerprint IS NOT n.audio_fingerprint AND (p.audio_fingerprint='' OR n.audio_fingerprint IS NOT '' OR instr(p.filepath,char(0))>0);") || return 1
    if [[ $unsafe != 0 ]]; then
        printf 'FAIL: unexpected audio fingerprint changes=%s\n' "$unsafe" > "$report"
        return 1
    fi
    rows=$(sqlite3 -readonly "$current" "ATTACH '$previous_sql' AS previous; SELECT hex(p.filepath),p.filesize,p.probe_mtime_ns,p.probe_ctime_ns FROM previous.tracks p JOIN main.tracks n USING(id) WHERE p.audio_fingerprint<>'' AND n.audio_fingerprint='';") || return 1
    while IFS='|' read -r pathhex oldsize oldmtime oldctime; do
        [[ -n $pathhex ]] || continue
        printf -v source_path '%b' "$(sed 's/../\\x&/g' <<< "$pathhex")"
        # Match scanner stat(): follow symlinks, require a regular file and
        # compare size plus nanosecond mtime/ctime. Never log source paths.
        if [[ ! -f $source_path ]] || ! stat_fields=$(stat -L -c '%s|%y|%z' -- "$source_path" 2>/dev/null); then
            missing=$((missing+1))
            continue
        fi
        IFS='|' read -r size modified created <<< "$stat_fields"
        currentmtime=$(date -d "$modified" +%s%N) || return 1
        currentctime=$(date -d "$created" +%s%N) || return 1
        if [[ $size != "$oldsize" || $currentmtime != "$oldmtime" || $currentctime != "$oldctime" ]]; then
            changed=$((changed+1))
        else
            rejected=$((rejected+1))
        fi
    done <<< "$rows"
    printf 'missing_or_nonregular_source_invalidations=%s\nchanged_stat_invalidations=%s\nunchanged_source_invalidations=%s\n' "$missing" "$changed" "$rejected" > "$report"
    if [[ $rejected != 0 ]]; then
        printf 'FAIL: audio fingerprint cleared despite unchanged source.\n' >> "$report"
        return 1
    fi
    printf 'PASS: only missing or stat-changed source fingerprints were invalidated.\n' >> "$report"
}
# Sourcing exposes only these pure helpers to the software fixture. Executing
# the harness always follows the isolation checks and complete runtime gate.
if [[ ${BASH_SOURCE[0]} != "$0" ]]; then return 0; fi

fail() { printf 'FAIL: %s\n' "$*" >&2; exit 1; }
assert_isolated() {
    [[ ! -e /dev/bus/usb ]] || fail 'Refusing a runtime test with USB exposed.'
    local interface
    for interface in /sys/class/net/*; do
        [[ ${interface##*/} == lo ]] || fail 'Run this container with --network none.'
    done
    # libudev can see host hardware through read-only sysfs even without USB
    # device nodes. Keep host hotplug from changing the fixture's panel layout.
    local usb_device vendor product
    for usb_device in /sys/bus/usb/devices/*; do
        [[ -f $usb_device/idVendor && -f $usb_device/idProduct ]] || continue
        read -r vendor < "$usb_device/idVendor"
        read -r product < "$usb_device/idProduct"
        if [[ $vendor == 045e && ( $product == 0710 || $product == 063e ) ]]; then
            fail 'Mask USB enumeration with --mount type=tmpfs,dst=/sys/bus/usb/devices; host hotplug must not affect this desktop fixture.'
        fi
    done
}
assert_isolated

if [[ ${1:-} != --desktop ]]; then
    [[ $# == 2 ]] || fail 'usage: zuuned-runtime-smoke candidate.AppImage output-directory'
    candidate=$(realpath -e -- "$1")
    [[ -f $candidate && -x $candidate ]] || fail 'Candidate must be an executable AppImage.'
    mkdir -p -- "$2"
    output=$(realpath -e -- "$2")
    # Keep evidence from prior runs intact, including failed ones.
    evidence=$(mktemp -d "$output/runtime-XXXXXXXX")
    printf '%s\n' "$evidence" > "$output/latest-runtime.txt"
    {
        date -u +%Y-%m-%dT%H:%M:%SZ
        sha256sum -- "$candidate"
        sha256sum -- "$(realpath -e -- "$0")"
        cat /etc/os-release
        getconf GNU_LIBC_VERSION
        printf '\nInstalled packages (no system Qt/mpv/FFmpeg permitted):\n'
        dpkg-query -W -f='${binary:Package}\t${Version}\n'
    } > "$evidence/environment.txt"
    if dpkg-query -W -f='${binary:Package}\n' | grep -Eq '^(ffmpeg|mpv|libmpv|libavcodec|libavformat|libqt[56]|qml[56]-)'; then
        fail 'System Qt/mpv/FFmpeg packages would mask missing candidate dependencies.'
    fi
    printf 'Candidate evidence: %s\n' "$evidence"
    set +e
    xvfb-run -a -s '-screen 0 1440x1000x24 +extension GLX -nolisten tcp' \
        dbus-run-session -- bash "$(realpath -e -- "$0")" --desktop "$candidate" "$evidence" \
        > "$evidence/runner.log" 2>&1
    result=$?
    set -e
    cat "$evidence/runner.log"
    [[ $result == 0 ]] || fail "Runtime gate exited $result; retained evidence: $evidence"
    exit 0
fi

[[ $# == 3 ]] || fail 'Internal desktop invocation is incomplete.'
candidate=$2
evidence=$3
work=$(mktemp -d /tmp/zuuned-runtime-XXXXXXXX)
app_pid=
wm_pid=
portal_pid=
gtk_portal_pid=
portal_monitor_pid=
app_log=
window_id=
launch_name=
native_before=
native_log_files() {
    [[ -d $1 ]] || return 0
    find "$1" -type f -name 'zuuned-*.log' -print | LC_ALL=C sort
}
preserve_native_logs() {
    local state_root=$1 label=$2 source destination
    destination="$evidence/local-logs/$label"
    mkdir -p "$destination"
    : > "$destination/inventory.txt"
    while IFS= read -r source; do
        # The filename includes its session/PID/random identity. Copy only the
        # native logger's files, never the rest of a supplied user's profile.
        cp -p -- "$source" "$destination/"
        # Hash the retained snapshot, not a source still receiving new lines.
        stat -c '%a %s %n' -- "$destination/${source##*/}" >> "$destination/inventory.txt"
        sha256sum -- "$destination/${source##*/}" >> "$destination/inventory.txt"
    done < <(native_log_files "$state_root")
}
cleanup() {
    local result=$?
    trap - EXIT
    # These PIDs belong exclusively to this invocation. No app on the host is
    # visible to the container, and USB absence is checked before every launch.
    if [[ -n $app_pid ]] && kill -0 "$app_pid" 2>/dev/null; then
        tail -n 40 "$app_log" > "$evidence/last-app-lines.txt" 2>/dev/null || true
        kill -TERM "$app_pid" 2>/dev/null || true
        for ((i=0; i<30; i++)); do
            kill -0 "$app_pid" 2>/dev/null || break
            sleep 0.1
        done
        kill -KILL "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
    fi
    for owned_pid in "$portal_pid" "$gtk_portal_pid" "$portal_monitor_pid"; do
        if [[ -n $owned_pid ]]; then kill -TERM "$owned_pid" 2>/dev/null || true; wait "$owned_pid" 2>/dev/null || true; fi
    done
    if [[ -n $wm_pid ]]; then kill -TERM "$wm_pid" 2>/dev/null || true; wait "$wm_pid" 2>/dev/null || true; fi
    # Retain the app's own diagnostics even when startup or a later gate fails.
    # This runs after its process exits so the capture worker has drained.
    preserve_native_logs "$work/state" final-fixture || true
    preserve_native_logs "$work/upgrade-state" final-upgrade || true
    rm -rf -- "$work" # Only this invocation's mktemp tree.
    exit "$result"
}
trap cleanup EXIT

export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data"
export XDG_CACHE_HOME="$work/cache" XDG_STATE_HOME="$work/state" XDG_RUNTIME_DIR="$work/runtime"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$XDG_STATE_HOME" "$XDG_RUNTIME_DIR"
export QT_QPA_PLATFORM=xcb QSG_RHI_BACKEND=opengl
export XDG_CURRENT_DESKTOP=ZUUNED-Smoke XDG_SESSION_TYPE=x11 GDK_BACKEND=x11
export LIBGL_ALWAYS_SOFTWARE=1 ZUUNED_MPV_AO=null
unset QT_QPA_PLATFORMTHEME GTK_THEME GTK_USE_PORTAL
unset QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH QML_IMPORT_PATH QML2_IMPORT_PATH LD_LIBRARY_PATH
openbox > "$evidence/window-manager.log" 2>&1 &
wm_pid=$!
glxinfo -B > "$evidence/software-opengl.txt" 2>&1

# Extract before starting the candidate so a loader failure still leaves a
# complete dependency report. Extraction uses the shipped AppImage runtime.
mkdir "$work/extract"
(cd "$work/extract" && "$candidate" --appimage-extract) > "$evidence/extraction.log" 2>&1
appdir="$work/extract/squashfs-root"
[[ -x $appdir/AppRun && -x $appdir/usr/bin/ffmpeg && -x $appdir/usr/bin/ffprobe ]] || fail 'Extracted candidate is incomplete.'
cp "$appdir/usr/share/zuuned/zuuned-build.json" "$evidence/zuuned-build.json"

# The candidate's tools run against the candidate's libraries. Keep these paths
# out of the desktop's environment so host tools cannot accidentally use them.
bundled_ffmpeg() { env LD_LIBRARY_PATH="$appdir/usr/lib" "$appdir/usr/bin/ffmpeg" -hide_banner -nostdin -y "$@"; }
bundled_ffprobe() { env LD_LIBRARY_PATH="$appdir/usr/lib" "$appdir/usr/bin/ffprobe" -hide_banner "$@"; }
missing_library=0
for executable in zuuned ffmpeg ffprobe; do
    if ! env LD_LIBRARY_PATH="$appdir/usr/lib" ldd "$appdir/usr/bin/$executable" > "$evidence/ldd-$executable.txt" 2>&1 \
        || grep -q 'not found' "$evidence/ldd-$executable.txt"; then missing_library=1; fi
done
[[ $missing_library == 0 ]] || fail 'Missing runtime libraries; see all three ldd reports.'
# Give identification its own completely empty profile. Checking both entry
# points separately prevents one side's profile writes from masking the other.
version_profile="$work/version-profile"
mkdir -p "$version_profile"/{home,config,data,cache,state,runtime}
version_env=(HOME="$version_profile/home" XDG_CONFIG_HOME="$version_profile/config"
    XDG_DATA_HOME="$version_profile/data" XDG_CACHE_HOME="$version_profile/cache"
    XDG_STATE_HOME="$version_profile/state" XDG_RUNTIME_DIR="$version_profile/runtime")
check_version_profile() {
    find "$version_profile" -mindepth 2 -printf '%P\n' | LC_ALL=C sort > "$evidence/$1-profile-writes.txt"
    [[ ! -s $evidence/$1-profile-writes.txt ]] || fail "$1 --version wrote profile/log files."
}
timeout 45 env "${version_env[@]}" APPIMAGE_EXTRACT_AND_RUN=1 "$candidate" --version > "$evidence/appimage-version.txt" 2>&1
grep -q '^Zuuned ' "$evidence/appimage-version.txt" || fail 'AppImage version check returned no build identity.'
check_version_profile appimage-version
timeout 45 env "${version_env[@]}" "$appdir/AppRun" --version > "$evidence/extracted-version.txt" 2>&1
check_version_profile extracted-version
cmp "$evidence/appimage-version.txt" "$evidence/extracted-version.txt" || fail 'AppImage and extracted build identity differ.'

media="$work/media"
mkdir "$media"
{
    bundled_ffmpeg -v error -f lavfi -i 'sine=frequency=440:duration=2' -c:a flac \
        -metadata title='Runtime proof' -metadata artist='Zuuned Fixture' \
        -metadata album_artist='Zuuned Fixture' -metadata album='Print proof' \
        -metadata track=1 -metadata disc=2 "$media/fixture.flac"
    bundled_ffmpeg -v error -f lavfi -i 'testsrc2=size=400x400:rate=1' \
        -frames:v 1 -threads 1 "$media/cover.jpg"
    bundled_ffmpeg -v error -f lavfi -i 'testsrc2=size=160x120:rate=12:duration=1' \
        -c:v wmv2 "$work/fixture.wmv"
    bundled_ffmpeg -v error -i "$media/fixture.flac" -f null -
    bundled_ffmpeg -v error -i "$work/fixture.wmv" -f null -
    bundled_ffprobe -v error -show_format -show_streams "$media/fixture.flac"
    bundled_ffprobe -v error -show_format -show_streams "$work/fixture.wmv"
} > "$evidence/bundled-media-tools.log" 2>&1
cp "$media/cover.jpg" "$evidence/generated-cover.jpg"
playlist="$work/portal-playlist.m3u"
printf '#EXTM3U\n#EXTINF:2,Zuuned Fixture - Runtime proof\n%s\n' "$media/fixture.flac" > "$playlist"

dbus_pid() {
    timeout 5 gdbus call --session --dest org.freedesktop.DBus \
        --object-path /org/freedesktop/DBus --method org.freedesktop.DBus.GetConnectionUnixProcessID "$1" \
        | sed -n 's/^(uint32 \([0-9][0-9]*\),)$/\1/p'
}
portal_executable() {
    local path
    while IFS= read -r path; do
        if [[ ${path##*/} == "$1" && -f $path && -x $path ]]; then printf '%s\n' "$path"; return; fi
    done < <(dpkg-query -L "$1")
    fail "Missing desktop portal executable: $1"
}
start_portals() {
    # This is this disposable desktop's backend preference, never an app theme
    # override or a modification to the user's desktop configuration.
    local desktop="$work/portal-desktop"
    mkdir -p "$desktop/config/xdg-desktop-portal" "$desktop/data" "$desktop/cache" "$desktop/state"
    cat > "$desktop/config/xdg-desktop-portal/portals.conf" <<'PORTALS'
[preferred]
default=gtk
org.freedesktop.impl.portal.FileChooser=gtk
PORTALS
    cp "$desktop/config/xdg-desktop-portal/portals.conf" "$evidence/desktop-portals.conf"
    local portal_env=(XDG_CONFIG_HOME="$desktop/config" XDG_DATA_HOME="$desktop/data"
        XDG_CACHE_HOME="$desktop/cache" XDG_STATE_HOME="$desktop/state" GTK_USE_PORTAL=0)
    env "${portal_env[@]}" dbus-update-activation-environment DISPLAY XAUTHORITY XDG_CURRENT_DESKTOP \
        XDG_SESSION_TYPE XDG_RUNTIME_DIR XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_STATE_HOME GDK_BACKEND GTK_USE_PORTAL
    stdbuf -oL -eL dbus-monitor --session \
        "interface='org.freedesktop.portal.FileChooser'" \
        "interface='org.freedesktop.impl.portal.FileChooser'" \
        "interface='org.freedesktop.portal.Request',member='Response'" \
        > "$evidence/portal-bus.log" 2> "$evidence/portal-monitor.log" &
    portal_monitor_pid=$!
    env "${portal_env[@]}" "$(portal_executable xdg-desktop-portal-gtk)" --verbose \
        > "$evidence/portal-gtk.log" 2>&1 &
    gtk_portal_pid=$!
    for ((attempt=0; attempt<100; attempt++)); do
        kill -0 "$gtk_portal_pid" 2>/dev/null || fail 'GTK desktop portal exited at startup.'
        [[ $(dbus_pid org.freedesktop.impl.portal.desktop.gtk 2>/dev/null || true) == "$gtk_portal_pid" ]] && break
        sleep 0.2
    done
    [[ $(dbus_pid org.freedesktop.impl.portal.desktop.gtk) == "$gtk_portal_pid" ]] || fail 'GTK desktop portal did not own its D-Bus name.'
    env "${portal_env[@]}" "$(portal_executable xdg-desktop-portal)" --verbose \
        > "$evidence/portal-desktop.log" 2>&1 &
    portal_pid=$!
    for ((attempt=0; attempt<100; attempt++)); do
        kill -0 "$portal_pid" 2>/dev/null || fail 'Desktop portal exited at startup.'
        [[ $(dbus_pid org.freedesktop.portal.Desktop 2>/dev/null || true) == "$portal_pid" ]] && break
        sleep 0.2
    done
    [[ $(dbus_pid org.freedesktop.portal.Desktop) == "$portal_pid" ]] || fail 'Desktop portal did not own its D-Bus name.'
    timeout 10 gdbus call --session --dest org.freedesktop.portal.Desktop \
        --object-path /org/freedesktop/portal/desktop --method org.freedesktop.DBus.Properties.Get \
        org.freedesktop.portal.FileChooser version > "$evidence/portal-filechooser-version.txt"
    kill -0 "$portal_monitor_pid" || fail 'D-Bus evidence monitor is not running.'
}
portal_mark() {
    portal_tag=$1 portal_method=$2 portal_title=$3 portal_directory=${4:-false}
    portal_window= portal_handle=
    portal_offset=$(wc -l < "$evidence/portal-bus.log")
}
await_playlist_import_button() {
    # A fixed wheel count can stop partway through the Settings Flickable on
    # emulated ARM. Do not click an empty location and blame the portal. Keep
    # scrolling normally until the actual bottom import label has painted.
    # This readiness check never substitutes for the correlated portal proof.
    local deadline=$((SECONDS + 120)) probe=0 probe_file ready=0
    mkdir -p "$evidence/playlist-readiness"
    xdotool getwindowgeometry --shell "$window_id" > "$evidence/playlist-window-geometry.txt"
    while ((SECONDS < deadline)); do
        still_running
        xdotool mousemove --window "$window_id" 950 750 click --repeat 24 --delay 30 5
        sleep 1
        probe_file="$evidence/playlist-readiness/$probe"
        bundled_ffmpeg -v error -f x11grab -window_id "$window_id" -draw_mouse 0 \
            -i "$DISPLAY" -vf "$(playlist_import_probe_filter "$probe_file.txt")" \
            -frames:v 1 -threads 1 "$probe_file.png" >> "$evidence/captures.log" 2>&1 \
            || fail 'Could not capture playlist import readiness evidence.'
        if playlist_import_is_painted "$probe_file.txt"; then ready=1; break; fi
        ((probe+=1))
    done
    capture portal-playlist-settings
    [[ $ready == 1 ]] || fail 'Playlist import button did not paint after scrolling within 120 seconds; inspect playlist-readiness.'
}
portal_records() {
    tail -n "+$((portal_offset + 1))" "$evidence/portal-bus.log" > "$evidence/portal-$portal_tag-bus.log"
    awk -v interface="$1" -v member="$portal_method" '
        function emit() {
            if (record ~ /^method call / && index(record, "interface=" interface "; member=" member "\n")) print record "\n"
        }
        /^(signal|method call|method return|error) / { emit(); record=$0; next }
        { record=record "\n" $0 }
        END { emit() }' \
        "$evidence/portal-$portal_tag-bus.log"
}
find_portal_window() {
    local id
    while IFS= read -r id; do
        if [[ $(xdotool getwindowname "$id" 2>/dev/null) == "$portal_title" ]]; then printf '%s\n' "$id"; return; fi
    done < <(xdotool search --onlyvisible --pid "$gtk_portal_pid" 2>/dev/null || true)
}
await_portal_chooser() {
    local request="$evidence/portal-$portal_tag-request.txt"
    local backend="$evidence/portal-$portal_tag-backend.txt" sender directory
    for ((attempt=0; attempt<100; attempt++)); do
        still_running
        kill -0 "$portal_pid" && kill -0 "$gtk_portal_pid" && kill -0 "$portal_monitor_pid" || fail 'Desktop portal or monitor exited.'
        portal_records org.freedesktop.portal.FileChooser > "$request"
        portal_records org.freedesktop.impl.portal.FileChooser > "$backend"
        portal_window=$(find_portal_window)
        [[ -s $request && -s $backend && -n $portal_window ]] && break
        sleep 0.2
    done
    capture "portal-$portal_tag-chooser"
    [[ -s $request && -s $backend && -n $portal_window ]] || fail "$portal_tag did not open a real GTK desktop portal chooser."
    [[ $(grep -c '^method call ' "$request") == 1 && $(grep -c '^method call ' "$backend") == 1 ]] || fail 'Expected exactly one correlated portal request.'
    sender=$(sed -n '1s/.* sender=\([^ ]*\) .*/\1/p' "$request")
    [[ $(dbus_pid "$sender") == "$app_pid" ]] || fail 'FileChooser request did not come from the candidate process.'
    sender=$(sed -n '1s/.* sender=\([^ ]*\) .*/\1/p' "$backend")
    [[ $(dbus_pid "$sender") == "$portal_pid" ]] || fail 'Backend request did not come from the real desktop portal.'
    [[ $(xdotool getwindowpid "$portal_window") == "$gtk_portal_pid" ]] || fail 'Chooser window is not owned by the GTK desktop backend.'
    portal_handle=$(sed -n 's/^[[:space:]]*object path "\([^"]*\)"/\1/p' "$backend" | head -n 1)
    [[ $portal_handle =~ ^/org/freedesktop/portal/desktop/request/[a-zA-Z0-9_]+/[a-zA-Z0-9_]+$ ]] || fail 'No correlated portal request handle.'
    if [[ $portal_method == OpenFile ]]; then
        directory=$(awk '/string "directory"/ { found=1; next } found && /variant.*boolean/ { print $NF; exit }' "$request")
        if [[ $portal_directory == true ]]; then
            [[ $directory == true ]] || fail 'Folder chooser omitted the portal directory=true option.'
        else
            [[ -z $directory || $directory == false ]] || fail 'File chooser unexpectedly requested a directory.'
        fi
    fi
    printf '%s: app PID=%s; portal PID=%s; GTK window PID=%s; %s; handle=%s\n' \
        "$portal_tag" "$app_pid" "$portal_pid" "$gtk_portal_pid" "$portal_method" "$portal_handle" >> "$evidence/portal-picker-checks.txt"
}
portal_response() {
    tail -n "+$((portal_offset + 1))" "$evidence/portal-bus.log" > "$evidence/portal-$portal_tag-bus.log"
    awk -v handle="$portal_handle" '
        function emit() {
            if (record ~ /^signal / && index(record, "path=" handle ";") && index(record, "interface=org.freedesktop.portal.Request; member=Response\n")) print record "\n"
        }
        /^(signal|method call|method return|error) / { emit(); record=$0; next }
        { record=record "\n" $0 }
        END { emit() }' \
        "$evidence/portal-$portal_tag-bus.log" > "$evidence/portal-$portal_tag-response.txt"
    [[ -s $evidence/portal-$portal_tag-response.txt ]]
}
select_portal_path() {
    local selected=$1 status
    xdotool windowactivate --sync "$portal_window"
    xdotool key --clearmodifiers ctrl+l ctrl+a
    xdotool type --clearmodifiers --delay 1 -- "$selected"
    xdotool key --clearmodifiers Return
    sleep 1
    # GTK may first navigate to a typed folder. A second normal acceptance is
    # sent only while this same backend-owned chooser remains visible.
    if ! portal_response && [[ -n $(find_portal_window) ]]; then xdotool key --clearmodifiers Return; fi
    for ((attempt=0; attempt<100; attempt++)); do
        still_running
        portal_response && break
        sleep 0.2
    done
    capture "portal-$portal_tag-result"
    portal_response || fail "$portal_tag has no correlated desktop portal response."
    status=$(sed -n '2s/^[[:space:]]*uint32 \([0-9][0-9]*\)[[:space:]]*$/\1/p' "$evidence/portal-$portal_tag-response.txt")
    [[ $status == 0 ]] || fail "$portal_tag portal response did not report success."
    grep -Fq "string \"file://$selected\"" "$evidence/portal-$portal_tag-response.txt" || fail 'Portal response did not return the exact selected fixture URI.'
    printf '%s: PASS; successful response selected file://%s\n' "$portal_tag" "$selected" >> "$evidence/portal-picker-checks.txt"
}

check_log() {
    local inspected_log="$app_log"
    if [[ $app_log == "$evidence/upgraded-profile.log" ]]; then
        # The copied DB deliberately retains original media/cache paths while
        # those files are absent from the container. Keep their image warnings
        # as evidence; they do not diagnose a migration or bundled-QML failure.
        inspected_log="$evidence/upgraded-profile-without-absent-images.log"
        # Home redaction turns file:///home/user/... into file://~/.... Both
        # spellings still refer to intentionally unmounted local artwork.
        sed -E '/\[qml-warn\].*QML QQuickImage: Cannot open: file:\/\/(\/|~\/)/d' "$app_log" > "$inspected_log"
    fi
    if grep -Ein '\[qml-warn\]|QQmlApplicationEngine failed|ReferenceError:|TypeError:|module .* is not installed|error while loading shared libraries|Could not load the Qt platform plugin|Failed to create.*(context|RHI)|QML.*(Error|unavailable)' "$inspected_log"; then
        fail "QML/runtime error in $app_log"
    fi
}
still_running() { kill -0 "$app_pid" 2>/dev/null || { cat "$app_log"; fail 'Candidate exited before the runtime check finished.'; }; }
check_native_logs() {
    local phase=$1 file count=0
    local inventory="$evidence/$launch_name-native-$phase.txt"
    native_log_files "$XDG_STATE_HOME" > "$inventory"
    [[ -s $inventory ]] || fail 'Candidate did not create an automatic local session log.'
    while IFS= read -r file; do
        ((count+=1))
        [[ $(stat -c '%a' -- "$file") == 600 ]] || fail "Session log permissions are not 0600: $file"
        [[ $(stat -c '%a' -- "${file%/*}") == 700 ]] || fail "Session log directory permissions are not 0700: $file"
        [[ $(stat -c '%s' -- "$file") -le 2097152 ]] || fail 'A native log exceeds the 2 MiB rotation limit.'
    done < "$inventory"
    [[ $count -le 8 ]] || fail 'Native log retention exceeds eight files.'
    local new_session="$evidence/$launch_name-native-new-session-$phase.txt"
    LC_ALL=C comm -13 "$native_before" "$inventory" > "$new_session"
    [[ -s $new_session ]] || fail 'Relaunch reused old logs without creating a new session file.'
    local has_header=0 has_native_startup=0 has_shutdown=0
    while IFS= read -r file; do
        [[ -s $file ]] || fail 'Native session log is empty.'
        if grep -Fq '[diagnostics] session started' "$file"; then has_header=1; fi
        # This existing startup line is emitted with fprintf(stderr), proving
        # the native capture path rather than only a Qt message handler.
        if grep -Eq '\[zuuned\].*Qt runtime ' "$file"; then has_native_startup=1; fi
        if grep -Fq '[diagnostics] session ended' "$file"; then has_shutdown=1; fi
    done < "$new_session"
    [[ $has_header == 1 && $has_native_startup == 1 ]] || fail 'Local log lacks its session header or native startup/build line.'
    if [[ $phase == stopped ]]; then
        [[ $has_shutdown == 1 ]] || fail 'Normal shutdown did not drain and close the native session log.'
    fi
    preserve_native_logs "$XDG_STATE_HOME" "$launch_name-$phase"
}
start_app() {
    assert_isolated
    launch_name=$1
    app_log="$evidence/$1.log"
    native_before="$evidence/$1-native-before.txt"
    native_log_files "$XDG_STATE_HOME" > "$native_before"
    shift
    "$appdir/AppRun" "$@" > "$app_log" 2>&1 &
    app_pid=$!
    window_id=
    for ((attempt=0; attempt<150; attempt++)); do
        still_running
        window_id=$(xdotool search --onlyvisible --pid "$app_pid" --name '^Zuuned$' 2>/dev/null | head -n 1 || true)
        [[ -n $window_id ]] && break
        sleep 0.2
    done
    [[ -n $window_id ]] || fail 'No visible candidate window within 30 seconds.'
    xdotool windowsize --sync "$window_id" 1400 920
    xdotool windowmove --sync "$window_id" 10 25
    xdotool windowactivate --sync "$window_id"
    sleep 6 # Includes the production splash and its fade.
    still_running
    check_log
    check_native_logs running
}
capture() {
    still_running
    bundled_ffmpeg -v error -f x11grab -video_size 1440x1000 -i "$DISPLAY" \
        -frames:v 1 -threads 1 "$evidence/$1.png" >> "$evidence/captures.log" 2>&1
    [[ -s $evidence/$1.png ]] || fail "Empty capture: $1"
    bundled_ffprobe -v error -select_streams v:0 -show_entries stream=width,height \
        -of csv=p=0 "$evidence/$1.png" | grep -qx '1440,1000' || fail 'Capture dimensions are wrong.'
    check_log
}
stop_app() {
    assert_isolated
    check_log
    [[ ! -s $XDG_DATA_HOME/Zuuned/Zuuned/inflight-send ]] || fail 'Unexpected transfer marker in no-USB fixture.'
    # The temporary WM sends WM_DELETE_WINDOW; this is a normal application
    # close, giving QSettings/SQLite their regular shutdown path.
    xdotool windowactivate --sync "$window_id" key --clearmodifiers alt+F4
    for ((attempt=0; attempt<100; attempt++)); do
        kill -0 "$app_pid" 2>/dev/null || break
        sleep 0.1
    done
    if kill -0 "$app_pid" 2>/dev/null; then fail 'Candidate did not close normally within 10 seconds.'; fi
    local status=0
    wait "$app_pid" || status=$?
    app_pid=
    [[ $status == 0 ]] || fail "Candidate exited with status $status."
    check_log
    check_native_logs stopped
}

start_portals
start_app fresh-onboarding --page settings --settings-tab Appearance
# Onboarding's 600px centered column places Skip 60px from its right edge,
# centered 52px above the bottom. Use the actual native window geometry.
geometry=$(xdotool getwindowgeometry --shell "$window_id")
width=$(sed -n 's/^WIDTH=//p' <<< "$geometry")
height=$(sed -n 's/^HEIGHT=//p' <<< "$geometry")
[[ $width =~ ^[0-9]+$ && $height =~ ^[0-9]+$ ]] || fail 'No native window geometry.'
printf '%s\n' "$geometry" > "$evidence/onboarding-window-geometry.txt"
# A visible X11 window does not prove Qt has painted it. The October 12 ARM
# emulation capture was still a black 1280x800 surface with white resize strips
# when the fixed six-second wait expired. Do not click the unpainted strip.
# Wait for contrast against the dark background in Skip's actual text region.
# The October 13 x86/ARM screenshots were fully painted, but translating the
# WM's position into root-screen offsets sampled blank background. Capture the
# client drawable directly and crop within that image. Disable the mouse so a
# pointer cannot masquerade as painted text. This remains only paint readiness:
# the real click and persisted completion below are authoritative. Keep probes.
mkdir -p "$evidence/onboarding-readiness"
ready=0
deadline=$((SECONDS + 120))
for ((probe=0; SECONDS<deadline; probe++)); do
    still_running
    probe_file="$evidence/onboarding-readiness/$probe"
    timeout 15s env LD_LIBRARY_PATH="$appdir/usr/lib" "$appdir/usr/bin/ffmpeg" \
        -hide_banner -nostdin -y -v error -f x11grab -window_id "$window_id" -draw_mouse 0 \
        -i "$DISPLAY" -vf "$(onboarding_probe_filter "$probe_file.txt")" \
        -frames:v 1 -threads 1 "$probe_file.png" >> "$evidence/captures.log" 2>&1 \
        || fail 'Could not capture onboarding paint-readiness evidence.'
    if onboarding_is_painted "$probe_file.txt"; then
        ready=1
        break
    fi
    sleep 1
done
capture 01-fresh-onboarding
[[ $ready == 1 ]] || fail 'Onboarding controls did not paint within 120 seconds; inspect onboarding-readiness and 01-fresh-onboarding.png.'
xdotool mousemove --window "$window_id" "$((width / 2 + 220))" "$((height - 52))" click 1
settings="$XDG_CONFIG_HOME/Zuuned/Zuuned.conf"
for ((attempt=0; attempt<60; attempt++)); do
    grep -q '^onboardingComplete=true$' "$settings" 2>/dev/null && break
    still_running
    sleep 0.2
done
grep -q '^onboardingComplete=true$' "$settings" || fail 'The actual onboarding Skip action did not complete.'
sleep 2
capture 02-empty-appearance

# Builds with an update feed (official releases) ask once, four seconds after
# onboarding, whether to check for updates. The card sits over the Library
# watch-folder controls clicked below, and asks again at every start until it
# is answered: answer it here with its actual "not now" button, then require
# the persisted answer. December 1: the first feed build failed the photos
# chooser because the card was over it. Builds without a feed never ask.
if [[ ${ZUUNED_UPDATE_GATE:-0} == 1 ]]; then
    mkdir -p "$evidence/update-readiness"
    ready=0
    for ((probe=0; probe<120; probe++)); do
        still_running
        probe_file="$evidence/update-readiness/$probe"
        bundled_ffmpeg -v error -f x11grab -window_id "$window_id" -draw_mouse 0 \
            -i "$DISPLAY" -vf "$(update_card_probe_filter "$probe_file.txt")" \
            -frames:v 1 -threads 1 "$probe_file.png" >> "$evidence/captures.log" 2>&1 \
            || fail 'Could not capture update-card readiness evidence.'
        if update_card_is_painted "$probe_file.txt"; then ready=1; break; fi
        sleep 1
    done
    capture 02-update-consent
    [[ $ready == 1 ]] || fail 'The update consent card did not appear within 120 seconds of onboarding; inspect update-readiness and 02-update-consent.png.'
    grep -q '^consent=' "$settings" && fail 'The fresh profile already has an update answer.'
    xdotool mousemove --sync --window "$window_id" 1137 815
    sleep 0.3
    xdotool click 1
    for ((attempt=0; attempt<100; attempt++)); do
        awk '/^\[/{section=$0} section=="[updates]" && $0=="consent=off"{found=1} END{exit !found}' "$settings" && break
        still_running
        sleep 0.2
    done
    awk '/^\[/{section=$0} section=="[updates]" && $0=="consent=off"{found=1} END{exit !found}' "$settings" \
        || fail 'The update card'"'"'s "not now" did not save consent=off.'
    sleep 1
    probe_file="$evidence/update-readiness/answered"
    bundled_ffmpeg -v error -f x11grab -window_id "$window_id" -draw_mouse 0 \
        -i "$DISPLAY" -vf "$(update_card_probe_filter "$probe_file.txt")" \
        -frames:v 1 -threads 1 "$probe_file.png" >> "$evidence/captures.log" 2>&1 \
        || fail 'Could not capture the answered update card.'
    update_card_is_painted "$probe_file.txt" && fail 'The update card stayed up after its answer.'
    capture 02-update-consent-answered
    printf 'PASS: the update consent card appeared after onboarding; its actual "not now" saved [updates] consent=off and closed it.\n' > "$evidence/update-consent.txt"
fi

db="$XDG_DATA_HOME/Zuuned/Zuuned/library.db"
[[ -s $db ]] || fail 'Fresh candidate did not create its library.'
[[ $(sqlite3 "$db" 'SELECT count(*) FROM tracks;') == 0 ]] || fail 'Fresh profile was not empty.'
# Add the generated music through the production Library browse control and
# the desktop's actual directory chooser. No watch-folder database seeding.
[[ $(sqlite3 "$db" 'SELECT count(*) FROM watch_folders;') == 0 ]] || fail 'Fresh profile has unexpected watch folders.'
# An empty library shows onboarding on every launch. Stay in the session where
# Skip was actually clicked and use the visible Library tab before adding media.
xdotool mousemove --window "$window_id" 450 90 click 1
sleep 1
capture portal-folder-library
portal_mark folder OpenFile 'Choose a music folder' true
# Library now starts with spoken-media preferences. The October 11 candidate
# capture places the empty-watch-list browse button at client y=704.
xdotool mousemove --window "$window_id" 1260 704 click 1
await_portal_chooser
select_portal_path "$media"
for ((attempt=0; attempt<100; attempt++)); do
    [[ $(sqlite3 "$db" 'SELECT count(*) FROM tracks;') == 1 ]] && break
    still_running
    sleep 0.2
done
[[ $(sqlite3 "$db" "SELECT count(*) FROM watch_folders WHERE path='$media' AND type='music';") == 1 ]] || fail 'Desktop folder selection did not add the actual music watch folder.'
sqlite3 -header -csv "$db" 'SELECT title,artist,albumartist,album,tracknumber,discnumber FROM tracks;' > "$evidence/imported-fixture.csv"
[[ $(sqlite3 "$db" "SELECT count(*) FROM tracks WHERE title='Runtime proof' AND artist='Zuuned Fixture' AND album='Print proof' AND tracknumber=1 AND discnumber=2;") == 1 ]] \
    || fail 'The bundled app did not import the real-media fixture metadata after desktop folder selection.'
stop_app
start_app original-appearance --page settings --settings-tab Appearance
sleep 3
capture 03-original-appearance
stop_app

# Set the production QSettings key while stopped. This tests persisted
# preference loading and actual treated rendering, not the control's click.
sed -i '/^artworkStyle=/d; /^\[General\]/a artworkStyle=halftone' "$settings"
grep -q '^artworkStyle=halftone$' "$settings" || fail 'Fixture could not seed the production artwork setting.'
start_app halftone-appearance --page settings --settings-tab Appearance
print_cache="$XDG_CACHE_HOME/Zuuned/Zuuned/printed-art"
for ((attempt=0; attempt<100; attempt++)); do
    if [[ -d $print_cache ]] && find "$print_cache" -name 'print-*.png' -type f | grep -q .; then break; fi
    still_running
    sleep 0.2
done
[[ -d $print_cache ]] || fail 'Halftone did not create its actual native print cache.'
find "$print_cache" -name 'print-*.png' -type f -exec sha256sum {} + > "$evidence/printed-art.sha256"
[[ -s $evidence/printed-art.sha256 ]] || fail 'Halftone produced no cached artwork.'
capture 04-halftone-appearance
stop_app
grep -q '^artworkStyle=halftone$' "$settings" || fail 'Persisted halftone setting was lost on shutdown.'

# OpenFile with directory=false is a separate production path: a local .m3u
# picker followed by the native playlist importer, without any Zune connection.
start_app playlist-file-picker --page settings --settings-tab Mixtapes
await_playlist_import_button
portal_mark playlist OpenFile 'Import a playlist (.m3u)'
xdotool mousemove --window "$window_id" 515 824 click 1
await_portal_chooser
select_portal_path "$playlist"
for ((attempt=0; attempt<100; attempt++)); do
    [[ $(sqlite3 "$db" "SELECT count(*) FROM playlists WHERE name='portal-playlist';") == 1 ]] && break
    still_running
    sleep 0.2
done
[[ $(sqlite3 "$db" "SELECT count(*) FROM playlists p JOIN playlist_tracks pt ON pt.playlist_id=p.id JOIN tracks t ON t.id=pt.track_id WHERE p.name='portal-playlist' AND t.filepath='$media/fixture.flac';") == 1 ]] \
    || fail 'Desktop file selection did not import the fixture playlist and its track.'
stop_app

# Exercise the production Health button and actual SaveFile dialog. This uses
# the same fixed window geometry as the onboarding gate, not a QML test API.
start_app diagnostics-health --page settings --settings-tab Health
capture 05-diagnostics-health
report="$evidence/zuuned-debug-report.txt"
[[ ! -e $report ]] || fail 'The report fixture destination unexpectedly exists.'
# DiagnosticsSettings is the first Health section; at 1400x920 its primary
# button is inside this rectangle. Keep the capture when Qt layout changes.
portal_mark report SaveFile 'Save a ZUUNED debug report'
xdotool mousemove --window "$window_id" 405 252 click 1
await_portal_chooser
select_portal_path "$report"
for ((attempt=0; attempt<100; attempt++)); do
    [[ -s $report ]] && break
    still_running
    sleep 0.2
done
capture 07-debug-report-saved
[[ -s $report ]] || fail 'The actual Health export/SaveFile action did not create its report.'
[[ $(stat -c '%a' -- "$report") == 600 ]] || fail 'Exported report permissions are not 0600.'
[[ $(stat -c '%s' -- "$report") -le 6291456 ]] || fail 'Exported report exceeds the 6 MiB smoke bound.'
for heading in 'ZUUNED DEBUG REPORT' 'SYSTEM AND APPLICATION' 'RECENT SESSION LOGS'; do
    grep -Fxq "$heading" "$report" || fail "Export lacks $heading."
done
grep -Fq '[diagnostics] session started' "$report" || fail 'Export has no captured native session.'
grep -Eq '\[zuuned\].*Qt runtime ' "$report" || fail 'Export has no native startup/build line.'
grep -Eq '"logging_available"[[:space:]]*:[[:space:]]*true' "$report" || fail 'Export does not report available local logging.'
for field in application libzune; do
    revision=$(sed -n "s/^[[:space:]]*\"$field\":[[:space:]]*\"\([a-f0-9]\{40\}\)\".*/\1/p" "$evidence/zuuned-build.json")
    [[ $revision =~ ^[a-f0-9]{40}$ ]] || fail "Candidate metadata has no full $field revision."
    grep -Fq "$revision" "$report" || fail "Export does not identify the candidate's $field revision."
done
sha256sum -- "$report" > "$evidence/zuuned-debug-report.sha256"
stop_app
printf 'PASS: actual Health export button and desktop portal SaveFile dialog wrote a private bounded report with candidate revisions and native session logs.\n' > "$evidence/diagnostics-export.txt"

# Optional packaged photo-organizer rehearsal. All mutations below come from
# actual UI input; SQL only observes the disposable application's database.
if [[ ${ZUUNED_PHOTO_GATE:-0} == 1 ]]; then
    photo_click() {
        # Leave the emulated event loop time to receive hover/press/release.
        xdotool mousemove --sync --window "$window_id" "$1" "$2"
        sleep 0.3
        xdotool mousedown 1
        sleep 0.3
        xdotool mouseup 1
    }
    photo_wait_stage() {
        local tag=$1 stage=$2 deadline=$((SECONDS + 120)) probe=0 probe_file
        mkdir -p "$evidence/photo-readiness/$tag"
        while ((SECONDS < deadline)); do
            still_running
            probe_file="$evidence/photo-readiness/$tag/$probe"
            bundled_ffmpeg -v error -f x11grab -window_id "$window_id" -draw_mouse 0 \
                -i "$DISPLAY" -vf "$(photo_stage_probe_filter "$stage" "$probe_file.txt")" \
                -frames:v 1 -threads 1 "$probe_file.png" >> "$evidence/captures.log" 2>&1 \
                || fail "Could not capture photo stage $tag."
            if photo_stage_is_painted "$stage" "$probe_file.txt"; then return; fi
            ((probe+=1))
            sleep 1
        done
        capture "$tag-timeout"
        fail "Photo stage $tag did not paint within 120 seconds; no dependent action was sent."
    }
    photo_wait_record() {
        local query=$1 message=$2 deadline=$((SECONDS + 120))
        while ((SECONDS < deadline)); do
            still_running
            [[ $(sqlite3 -readonly "$db" "$query") == 1 ]] && return
            sleep 0.2
        done
        capture photo-save-timeout
        fail "$message"
    }
    photo_media="$work/photo-media"
    mkdir "$photo_media"
    cp "$media/cover.jpg" "$photo_media/runtime-photo.jpg"
    start_app photo-folder-settings --page settings --settings-tab Library
    capture photo-01-library-before-import
    # This restarted Library page has one watch row and starts at the top.
    # Its final type segment selects Photos. October 11 photo-01 capture
    # places this row at client y=754 below the spoken preferences and watch row.
    xdotool mousemove --window "$window_id" 1175 754 click 1
    portal_mark photos-folder OpenFile 'Choose a photos folder' true
    xdotool mousemove --window "$window_id" 1260 754 click 1
    await_portal_chooser
    select_portal_path "$photo_media"
    for ((attempt=0; attempt<100; attempt++)); do
        [[ $(sqlite3 "$db" "SELECT count(*) FROM photos WHERE filepath='$photo_media/runtime-photo.jpg';") == 1 ]] && break
        still_running
        sleep 0.2
    done
    [[ $(sqlite3 "$db" "SELECT count(*) FROM watch_folders WHERE path='$photo_media' AND type='photos';") == 1 ]] || fail 'Photos chooser did not add the production photo watch folder.'
    [[ $(sqlite3 "$db" "SELECT count(*) FROM photos WHERE filepath='$photo_media/runtime-photo.jpg';") == 1 ]] || fail 'Production scanner did not index the generated photo.'
    stop_app
    start_app photo-album-builder --page photos
    capture photo-02-folders
    photo_click 410 90
    photo_wait_stage albums albums
    capture photo-03-albums
    photo_click 505 90
    photo_wait_stage parent-draft draft
    capture photo-04-parent-draft
    photo_click 180 147
    xdotool key --clearmodifiers ctrl+a
    xdotool type --clearmodifiers --delay 100 'Runtime parent'
    sleep 1
    [[ $(sqlite3 "$db" "SELECT count(*) FROM photo_albums WHERE name='Runtime parent';") == 0 ]] || fail 'Unsaved parent draft unexpectedly persisted.'
    photo_click 258 850
    photo_wait_record "SELECT count(*) FROM photo_albums WHERE name='Runtime parent' AND parent_id IS NULL;" 'Photo builder did not save the parent album.'
    photo_wait_stage parent-saved saved-parent
    capture photo-05-parent-saved
    [[ $(sqlite3 "$db" "SELECT count(*) FROM photo_albums WHERE name='Runtime parent' AND parent_id IS NULL;") == 1 ]] || fail 'Photo builder did not save the parent album.'
    photo_click 420 215
    photo_wait_stage parent-open parent-open
    capture photo-06-parent-open
    photo_click 510 90
    photo_wait_stage child-draft draft
    capture photo-07-child-draft
    photo_click 180 147
    xdotool key --clearmodifiers ctrl+a
    xdotool type --clearmodifiers --delay 100 'Runtime child'
    sleep 1
    [[ $(sqlite3 "$db" "SELECT count(*) FROM photo_albums WHERE name='Runtime child';") == 0 ]] || fail 'Unsaved child draft unexpectedly persisted.'
    photo_click 258 850
    photo_wait_record "SELECT count(*) FROM photo_albums child JOIN photo_albums parent ON child.parent_id=parent.id WHERE child.name='Runtime child' AND parent.name='Runtime parent';" 'Photo builder did not save the nested album under its parent.'
    capture photo-08-child-saved
    [[ $(sqlite3 "$db" "SELECT count(*) FROM photo_albums child JOIN photo_albums parent ON child.parent_id=parent.id WHERE child.name='Runtime child' AND parent.name='Runtime parent';") == 1 ]] || fail 'Photo builder did not save the nested album under its parent.'
    stop_app
    start_app photo-albums-reopened --page photos
    photo_click 410 90
    photo_wait_stage reopened-albums saved-parent
    photo_click 420 215
    photo_wait_stage reopened-parent parent-open
    capture photo-09-reopened-parent
    [[ $(sqlite3 "$db" "SELECT count(*) FROM photo_albums child JOIN photo_albums parent ON child.parent_id=parent.id WHERE child.name='Runtime child' AND parent.name='Runtime parent';") == 1 ]] || fail 'Nested photo albums did not persist across restart.'
    sqlite3 -header -csv "$db" 'SELECT id,name,parent_id FROM photo_albums ORDER BY id;' > "$evidence/photo-albums.csv"
    stop_app
    printf 'PASS: packaged app imported a generated photo through its desktop chooser; actual builder UI staged and saved an empty parent and nested child; records survived restart. Screenshots retain reopened UI. Album membership, bulk selection/dragging and USB transfers are separate gates.\n' > "$evidence/photo-builder-PASS.txt"
fi

cp "$settings" "$evidence/fixture-settings.conf"
sqlite3 "$db" 'PRAGMA integrity_check;' > "$evidence/library-integrity.txt"
grep -qx ok "$evidence/library-integrity.txt" || fail 'Disposable library integrity check failed.'
sha256sum "$evidence"/*.png > "$evidence/captures.sha256"

# Optional copied real profile. Mount only a SQLite-consistent backup and its
# settings read-only; never mount the user's live profile or watched media.
if [[ -n ${ZUUNED_UPGRADE_INPUT:-} ]]; then
    upgrade_input=$(realpath -e -- "$ZUUNED_UPGRADE_INPUT")
    [[ -s $upgrade_input/library.db && -f $upgrade_input/Zuuned.conf ]] || fail 'Upgrade input requires library.db and Zuuned.conf.'
    upgrade_from=$(sqlite3 -readonly "$upgrade_input/library.db" 'PRAGMA user_version;')
    [[ $upgrade_from == 5 || $upgrade_from == 9 ]] || fail 'This upgrade rehearsal expects a v5 or v9 library.'
    [[ $(sqlite3 -readonly "$upgrade_input/library.db" 'PRAGMA integrity_check;') == ok ]] || fail 'Copied input library integrity check failed.'
    sha256sum "$upgrade_input/library.db" "$upgrade_input/Zuuned.conf" > "$evidence/upgrade-input.sha256"
    export XDG_CONFIG_HOME="$work/upgrade-config" XDG_DATA_HOME="$work/upgrade-data" XDG_CACHE_HOME="$work/upgrade-cache" XDG_STATE_HOME="$work/upgrade-state"
    mkdir -p "$XDG_CONFIG_HOME/Zuuned" "$XDG_DATA_HOME/Zuuned/Zuuned" "$XDG_CACHE_HOME" "$XDG_STATE_HOME"
    sqlite3 -readonly "$upgrade_input/library.db" ".backup '$XDG_DATA_HOME/Zuuned/Zuuned/library.db'"
    cp "$upgrade_input/Zuuned.conf" "$XDG_CONFIG_HOME/Zuuned/Zuuned.conf"
    upgrade_spoken=
    if [[ -e $upgrade_input/spoken.db ]]; then
        [[ -s $upgrade_input/spoken.db ]] || fail 'Supplied spoken.db is empty.'
        # SpokenStore accepts existing schema 1 without migration. Version 0
        # means uninitialized, not an existing spoken-media profile to certify.
        [[ $(sqlite3 -readonly "$upgrade_input/spoken.db" 'PRAGMA user_version;') == 1 ]] || fail 'Copied spoken input requires schema 1.'
        [[ $(sqlite3 -readonly "$upgrade_input/spoken.db" 'PRAGMA integrity_check;') == ok ]] || fail 'Copied spoken input integrity check failed.'
        spoken_input_count=$(sqlite3 -readonly "$upgrade_input/spoken.db" 'SELECT count(*) FROM items;')
        upgrade_spoken="$XDG_DATA_HOME/Zuuned/Zuuned/spoken/spoken.db"
        mkdir -p "${upgrade_spoken%/*}"
        sqlite3 -readonly "$upgrade_input/spoken.db" ".backup '$upgrade_spoken'"
        sha256sum "$upgrade_input/spoken.db" >> "$evidence/upgrade-input.sha256"
    fi
    start_app upgraded-profile --page settings --settings-tab Health
    sleep 4
    capture 08-upgraded-profile
    stop_app
    upgrade_db="$XDG_DATA_HOME/Zuuned/Zuuned/library.db"
    [[ $(sqlite3 "$upgrade_db" 'PRAGMA user_version;') == 9 ]] || fail 'Copied profile did not finish at library schema v9.'
    [[ $(sqlite3 "$upgrade_db" 'PRAGMA integrity_check;') == ok ]] || fail 'Upgraded library integrity check failed.'
    if [[ $upgrade_from == 5 ]]; then
        [[ -s $upgrade_db.v5-backup ]] || fail 'Actual upgrade did not create its v5 rollback backup.'
        cmp <(sqlite3 -readonly "$upgrade_input/library.db" .dump) <(sqlite3 -readonly "$upgrade_db.v5-backup" .dump) \
            || fail 'Rollback backup does not preserve the full copied input database.'
    fi
    upgrade_input_sql=${upgrade_input//\'/\'\'}
    while IFS= read -r table; do
        [[ $table =~ ^[a-z_]+$ ]] || fail 'Unexpected profile table name.'
        if [[ $table == collection_customizations ]]; then
            check_collection_preservation "$upgrade_input/library.db" "$upgrade_db" "$evidence/upgrade-customizations.txt" \
                || fail 'Copied profile changed user customization data; see upgrade-customizations.txt.'
            cat "$evidence/upgrade-customizations.txt" >> "$evidence/upgrade-preservation.txt"
            continue
        fi
        if [[ $table == sync_state ]]; then
            check_video_reread "$upgrade_input/library.db" "$upgrade_db" "$evidence/upgrade-video-reread.txt" \
                || fail 'Copied profile changed videos or sync state beyond the one-time name re-read; see upgrade-video-reread.txt.'
            cat "$evidence/upgrade-video-reread.txt" >> "$evidence/upgrade-preservation.txt"
            continue
        fi
        # Offline provider retries may change bookkeeping. Compare every old
        # column containing identity, art, order, playback or library content.
        # The video name re-read columns are checked by check_video_reread.
        columns=$(sqlite3 -readonly "$upgrade_input/library.db" "SELECT group_concat('\"'||name||'\"',',') FROM pragma_table_info('$table') WHERE NOT ('$table'='artists' AND name IN ('fetch_attempts','last_fetch_at')) AND NOT ('$table'='videos' AND name IN ('lookup_attempts','last_lookup_at','series','season','episode','category','episode_title','description','episode_tmdb_id','episode_still','episode_air_date','episode_rating','episode_runtime','tmdb_cached')) AND NOT ('$table'='tracks' AND name='audio_fingerprint');")
        changes=$(sqlite3 "$upgrade_db" "ATTACH '$upgrade_input_sql/library.db' AS previous; SELECT (SELECT count(*) FROM (SELECT $columns FROM main.\"$table\" EXCEPT SELECT $columns FROM previous.\"$table\")) + (SELECT count(*) FROM (SELECT $columns FROM previous.\"$table\" EXCEPT SELECT $columns FROM main.\"$table\"));")
        if [[ $changes != 0 ]]; then
            # Counts only: retain enough evidence to diagnose transient scanner
            # state without copying rows, paths, metadata or a private profile.
            {
                printf 'table=%s\nchanged_row_projections=%s\n' "$table" "$changes"
                while IFS= read -r column; do
                    [[ $column =~ ^[a-z_]+$ ]] || fail 'Unexpected profile column name.'
                    column_changes=$(sqlite3 -readonly "$upgrade_db" "ATTACH '$upgrade_input_sql/library.db' AS previous; SELECT (SELECT count(*) FROM (SELECT rowid,\"$column\" FROM main.\"$table\" EXCEPT SELECT rowid,\"$column\" FROM previous.\"$table\")) + (SELECT count(*) FROM (SELECT rowid,\"$column\" FROM previous.\"$table\" EXCEPT SELECT rowid,\"$column\" FROM main.\"$table\"));")
                    printf '%s_changed_projections=%s\n' "$column" "$column_changes"
                done < <(sqlite3 -readonly "$upgrade_input/library.db" "SELECT name FROM pragma_table_info('$table');")
                if [[ $table == tracks && $(sqlite3 -readonly "$upgrade_input/library.db" "SELECT count(*) FROM pragma_table_info('tracks') WHERE name='audio_fingerprint';") != 0 ]]; then
                    sqlite3 -readonly "$upgrade_db" "ATTACH '$upgrade_input_sql/library.db' AS previous; SELECT 'cleared_audio_fingerprints='||count(*) FROM previous.tracks p JOIN main.tracks n USING(id) WHERE p.audio_fingerprint<>'' AND n.audio_fingerprint='';"
                fi
            } > "$evidence/upgrade-$table-differences.txt"
            fail "Copied profile changed preserved data in $table; see upgrade-$table-differences.txt."
        fi
        [[ $(sqlite3 "$upgrade_db" "SELECT count(*) FROM \"$table\";") == $(sqlite3 -readonly "$upgrade_input/library.db" "SELECT count(*) FROM \"$table\";") ]] || fail "Copied profile changed the row count in $table."
        if [[ $table == tracks ]]; then
            if [[ $(sqlite3 -readonly "$upgrade_input/library.db" "SELECT count(*) FROM pragma_table_info('tracks') WHERE name='audio_fingerprint';") == 0 ]]; then
                printf 'No prior audio fingerprint evidence: input schema predates the cache column; all original track columns and row counts preserved.\n' > "$evidence/upgrade-track-fingerprints.txt"
            else
                check_track_fingerprint_preservation "$upgrade_input/library.db" "$upgrade_db" "$evidence/upgrade-track-fingerprints.txt" \
                    || fail 'Copied profile changed audio fingerprints unexpectedly; see upgrade-track-fingerprints.txt.'
            fi
            cat "$evidence/upgrade-track-fingerprints.txt" >> "$evidence/upgrade-preservation.txt"
        fi
        printf '%s: %s rows preserved\n' "$table" "$(sqlite3 "$upgrade_db" "SELECT count(*) FROM \"$table\";")" >> "$evidence/upgrade-preservation.txt"
    done < <(sqlite3 -readonly "$upgrade_input/library.db" "SELECT name FROM sqlite_schema WHERE type='table' AND name NOT LIKE 'sqlite_%' ORDER BY name;")
    [[ -s $evidence/upgrade-video-reread.txt ]] || fail 'The video re-read columns were not compared.'
    settings_entries() {
        awk '/^\[/ { section=$0; next } /^[[:space:]]*[#;]/ { next } /^[^=]+=/ { print section "\t" $0 }' "$1"
    }
    settings_entries "$XDG_CONFIG_HOME/Zuuned/Zuuned.conf" > "$work/upgraded-settings-entries"
    while IFS= read -r setting; do
        grep -Fxq -- "$setting" "$work/upgraded-settings-entries" || fail 'An existing copied setting changed value or group during upgrade.'
    done < <(settings_entries "$upgrade_input/Zuuned.conf")
    if [[ -n $upgrade_spoken ]]; then
        [[ $(sqlite3 "$upgrade_spoken" 'PRAGMA user_version;') == 1 ]] || fail 'Copied spoken profile changed schema unexpectedly.'
        [[ $(sqlite3 "$upgrade_spoken" 'PRAGMA integrity_check;') == ok ]] || fail 'Copied spoken profile integrity check failed.'
        cmp <(sqlite3 -readonly "$upgrade_input/spoken.db" .dump) <(sqlite3 -readonly "$upgrade_spoken" .dump) \
            || fail 'Copied spoken profile changed schema, content or order.'
        printf 'PASS: copied spoken schema 1 preserved its full SQL dump (%s items) and integrity.\n' "$spoken_input_count" >> "$evidence/upgrade-preservation.txt"
    else
        printf 'Not tested: no existing spoken.db supplied.\n' >> "$evidence/upgrade-preservation.txt"
    fi
    sha256sum --check "$evidence/upgrade-input.sha256" > "$evidence/upgrade-input-unchanged.txt" || fail 'Copied-profile input files changed.'
    if [[ $upgrade_from == 5 ]]; then
        printf 'PASS: copied v5 profile migrated to v9; full rollback backup, old library data and settings preserved.\n' >> "$evidence/upgrade-preservation.txt"
    else
        printf 'PASS: copied v9 profile reopened at v9; existing library data and settings preserved. No v5 migration/rollback claim.\n' >> "$evidence/upgrade-preservation.txt"
    fi
    sha256sum "$evidence"/*.png > "$evidence/captures.sha256"
fi
[[ $(grep -Ec '^(folder|playlist|report): PASS; successful response' "$evidence/portal-picker-checks.txt") == 3 ]] || fail 'Not all three desktop picker paths passed.'
printf 'PASS: real desktop portal directory OpenFile, ordinary OpenFile and SaveFile, with app/backend PIDs and exact selected URIs verified.\n' >> "$evidence/portal-picker-checks.txt"
cat > "$evidence/PASS.txt" <<'RESULT'
PASS: actual AppImage identification and extraction; no system Qt/mpv/FFmpeg;
both --version entry points leave their empty HOME/XDG profile untouched;
bundled media-tool encode/decode; actual fresh onboarding and Skip; empty and
fixture-backed Appearance; desktop folder chooser and native FLAC import with disc metadata; persisted
halftone launch and native print-cache output; normal shutdown; SQLite integrity.
Every GUI launch creates a private native session log with its startup/build
line, retained after shutdown; observed files respect the size/count bounds.
Real desktop portal folder/open/save requests and GTK-owned chooser windows;
playlist file selection/import; actual Health export and desktop SaveFile produce a private bounded
debug report containing the candidate revisions and captured native startup.
All candidate launches used software OpenGL on Xvfb, null audio, isolated XDG
profiles and no USB/network. Screenshots are retained for visual review.
Not certified here: physical audio/GPU, host desktop integration, USB/hotplug,
device transfers, live providers or other desktops' portal backends. A copied-profile
upgrade is certified only when upgrade-preservation.txt also reports PASS.
RESULT
cat "$evidence/PASS.txt"
