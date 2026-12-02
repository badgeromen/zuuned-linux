#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
source "$root/packaging/containers/smoke-runtime.sh"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
# Row 1 was read as season 1 and carries that episode's details; row 2 is a
# matched episode the names pass leaves alone; row 3 is a user edit.
sqlite3 "$work/old.db" <<'SQL'
CREATE TABLE watch_folders(id INTEGER PRIMARY KEY,path TEXT,type TEXT);
INSERT INTO watch_folders VALUES(1,'/private/anime','anime');
CREATE TABLE sync_state(key TEXT PRIMARY KEY,value TEXT);
INSERT INTO sync_state VALUES('playlist_pending_slots_v1','1');
CREATE TABLE videos(id INTEGER PRIMARY KEY,filepath TEXT,series TEXT,season INTEGER,episode INTEGER,category TEXT,
 episode_title TEXT,description TEXT,episode_tmdb_id INTEGER,episode_still TEXT,episode_air_date TEXT,
 episode_rating REAL,episode_runtime INTEGER,tmdb_cached INTEGER,tmdb_id INTEGER,watched INTEGER,
 user_edited INTEGER,lookup_attempts INTEGER,last_lookup_at INTEGER);
INSERT INTO videos VALUES(1,'/private/anime/Show/S02 E11.mp4','Show',1,11,'anime','private-old-title','private-old-text',7,'s.jpg','2000-01-01',7.5,24,1,902,1,0,0,0);
INSERT INTO videos VALUES(2,'/private/anime/Show/S01E05.mp4','Show',1,5,'anime','private-kept-title','text',8,'t.jpg','2000-01-02',7,24,1,902,0,0,0,0);
INSERT INTO videos VALUES(3,'/private/anime/Show/S02 E12.mp4','Mine',1,12,'anime','private-own-title','mine',0,'','',0,0,1,902,0,1,0,0);
SQL
clear1="UPDATE videos SET season=2,episode_title='',description='',episode_tmdb_id=0,episode_still='',episode_air_date='',episode_rating=0,episode_runtime=0,tmdb_cached=0 WHERE id=1;"
names="$clear1 INSERT INTO sync_state VALUES('video_names_v2','1');"
lookup="UPDATE videos SET tmdb_cached=0 WHERE id=2; INSERT INTO sync_state VALUES('video_episode_lookup_v1','1');"
both="$names $lookup"
marked="INSERT INTO sync_state VALUES('video_names_v2','1'); INSERT INTO sync_state VALUES('video_episode_lookup_v1','1');"
count=0
check() {
    local expected=$1 label=$2 before=$3 after=$4 result=pass hashes
    cp "$work/old.db" "$work/previous.db"
    sqlite3 "$work/previous.db" "$before" >/dev/null
    cp "$work/previous.db" "$work/current.db"
    sqlite3 "$work/current.db" "$after" >/dev/null
    hashes=$(sha256sum "$work/previous.db" "$work/current.db")
    check_video_reread "$work/previous.db" "$work/current.db" "$work/report" || result=fail
    [[ $result == "$expected" ]] || { cat "$work/report"; echo "FAIL: $label"; exit 1; }
    [[ $hashes == "$(sha256sum "$work/previous.db" "$work/current.db")" ]]
    ! grep -q 'private' "$work/report"
    ((++count)); echo "PASS: $label"
}
check fail 'video folders without the markers after launch' 'SELECT 1;' 'SELECT 1;'
check pass 'no video folders, nothing to do' 'DELETE FROM watch_folders;' 'SELECT 1;'
check pass 'both passes already done, nothing changed' "$marked" 'SELECT 1;'
check pass 'markers only, nothing to change' 'SELECT 1;' "$marked"
check fail 'the names pass without the lookup pass' 'SELECT 1;' "$names"
check pass 'renumbered row cleared, matched episode requeued' 'SELECT 1;' "$both"
check pass 'only the lookup pass is new' "INSERT INTO sync_state VALUES('video_names_v2','1');" "$lookup"
check pass 'new show name for a renumbered row' 'SELECT 1;' "$both UPDATE videos SET series='Other' WHERE id=1;"
check fail 'renumbered row keeps the old title' 'SELECT 1;' "$both UPDATE videos SET episode_title='private-old-title' WHERE id=1;"
check fail 'renumbered row keeps the episode match' 'SELECT 1;' "$both UPDATE videos SET episode_tmdb_id=7 WHERE id=1;"
check fail 'renumbered row still cached' 'SELECT 1;' "$both UPDATE videos SET tmdb_cached=1 WHERE id=1;"
check fail 'requeued row loses its details' 'SELECT 1;' "$both UPDATE videos SET episode_title='' WHERE id=2;"
check fail 'requeued row gets other details offline' 'SELECT 1;' "$both UPDATE videos SET episode_tmdb_id=9 WHERE id=2;"
check fail 'a row matched to no show requeued' 'UPDATE videos SET tmdb_id=0 WHERE id=2;' "$both"
check fail 'a queued row settled offline' 'UPDATE videos SET tmdb_cached=0 WHERE id=2;' "$names $lookup UPDATE videos SET tmdb_cached=1 WHERE id=2;"
check fail 'user edit renumbered' 'SELECT 1;' "$both UPDATE videos SET season=2 WHERE id=3;"
check fail 'user edit details cleared' 'SELECT 1;' "$both UPDATE videos SET episode_title='' WHERE id=3;"
check fail 'user edit requeued' 'SELECT 1;' "$both UPDATE videos SET tmdb_cached=0 WHERE id=3;"
check fail 'already marked input re-read again' "$marked" "$clear1"
check fail 'already marked input requeued again' "$marked" 'UPDATE videos SET tmdb_cached=0 WHERE id=2;'
check fail 'other sync state added' 'SELECT 1;' "$both INSERT INTO sync_state VALUES('other','1');"
check fail 'names marker with another value' 'SELECT 1;' "$clear1 $lookup INSERT INTO sync_state VALUES('video_names_v2','2');"
check fail 'lookup marker with another value' 'SELECT 1;' "$names UPDATE videos SET tmdb_cached=0 WHERE id=2; INSERT INTO sync_state VALUES('video_episode_lookup_v1','2');"
check fail 'existing sync state lost' 'SELECT 1;' "$both DELETE FROM sync_state WHERE key='playlist_pending_slots_v1';"
printf '%s video re-read checks passed; input hashes and private-free reports checked.\n' "$count"
# The actual upgrade-table loop: the re-read columns are left to the check
# above, every other video column and the row count stay strict.
block=$(sed -n '/^    while IFS= read -r table; do$/,/^    done < <(sqlite3 -readonly .*sqlite_schema/p' "$root/packaging/containers/smoke-runtime.sh")
[[ -n $block ]]
mkdir "$work/input"
run_block() {
    cp "$work/old.db" "$work/input/library.db"
    cp "$work/old.db" "$work/current.db"
    sqlite3 "$work/current.db" "$1"
    (
        fail() { exit 17; }
        upgrade_input="$work/input"
        upgrade_input_sql="$upgrade_input"
        upgrade_db="$work/current.db"
        evidence="$work"
        eval "$block"
    )
}
run_block "$both UPDATE videos SET lookup_attempts=1,last_lookup_at=5 WHERE id IN (1,2);" \
    || { echo 'FAIL: actual upgrade block rejected the documented passes'; exit 1; }
grep -q '^PASS: one-time video passes' "$work/upgrade-video-reread.txt"
echo 'PASS: actual upgrade block accepts the documented passes'
for mutation in "$both UPDATE videos SET tmdb_id=0 WHERE id=1;" "$both UPDATE videos SET watched=0 WHERE id=1;" \
        "$both UPDATE videos SET filepath='changed' WHERE id=1;" "$both DELETE FROM videos WHERE id=2;" \
        "$both UPDATE videos SET episode_title='' WHERE id=2;" "$both UPDATE videos SET tmdb_id=5 WHERE id=2;"; do
    if run_block "$mutation"; then
        echo 'FAIL: actual upgrade block accepted a change beyond the passes'; exit 1
    fi
    echo 'PASS: actual upgrade block rejected a change beyond the passes'
done
