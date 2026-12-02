#!/usr/bin/env python3
"""Synthetic media libraries for the library-scale test (README.md).

    python3 -I tests/library-scale/make-library.py <out-dir> <small|medium|large>

Writes <out-dir>/<tier>/{music,movies,tv,anime,photos}. Every song is a real
MP3 with ID3 tags and its own encoded audio: frames from 16 short tones,
the song's number written in base 16 across the first five frames, so the
duplicate-copy check sees distinct songs (except the deliberate copies).
Same seed, same library. Videos are a tiny valid clip padded to a
realistic size with a sparse hole; photos are tiny JPEGs. Needs ffmpeg with libmp3lame.
"""
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile
import time

TIERS = {
    #          songs      movies  tv shows  eps/show  anime shows  photos
    "small":  (10_000,     1_000,      20,      100,        10,      5_000),
    "medium": (100_000,   10_000,     200,      100,       100,     50_000),
    "large":  (1_000_000, 30_000,   2_400,      100,       300,    200_000),
}
SEED = 20261115
FORBIDDEN = '\\/:*?"<>|'  # NTFS and FAT; also keeps folders portable

# ---------------------------------------------------------------- names
SYL = ["ka", "ro", "mi", "ten", "sha", "vel", "or", "lu", "dra", "zen", "pa", "qui", "bel", "nor",
       "ish", "tor", "ae", "fen", "gal", "hy", "jo", "kre", "lam", "mor", "nyx", "op", "ras", "sil",
       "tu", "ul", "vor", "wex", "yl", "zo", "bri", "cal", "dun", "eth", "fae", "gor"]
WORDS = ["Night", "Fire", "Echo", "Glass", "River", "Ghost", "Static", "Neon", "Summer", "Iron",
         "Velvet", "Thunder", "Paper", "Silver", "Wild", "Broken", "Golden", "Hollow", "Electric",
         "Midnight", "Ocean", "Signal", "Shadow", "Crystal", "Burning", "Distant", "Northern",
         "Lonely", "Digital", "Black", "Blue", "Red", "Heart", "Machine", "Dream", "Storm", "Road",
         "Light", "Stone", "City", "Garden", "Mirror", "Satellite", "Winter", "Wolves", "Kings"]
UNICODE = ["Café", "Über", "Straße", "Señor", "Mötley", "Björk", "Ñandú", "東京", "夜明け", "Сон",
           "Ελπίδα", "Łódź", "Zürich", "Æther", "Øresund", "naïve", "façade", "Sigur", "Rós", "Ðoan"]
GENRES = ["Rock", "Pop", "Hip-Hop", "Electronic", "Jazz", "Classical", "Metal", "Country", "R&B",
          "Folk", "Indie", "Punk", "Soul", "Blues", "Reggae", "Ambient", "Soundtrack", "Latin",
          "K-Pop", "J-Pop", "Alternative", "House", "Techno", "Drum & Bass", "Gospel", "Funk",
          "Disco", "Grunge", "Emo", "Ska", "Trance", "Dubstep", "Lo-Fi", "Synthwave", "World",
          "Spoken Word", "Children's Music", "Comedy", "Opera", "Bluegrass"]


def word(r):
    return "".join(r.choice(SYL) for _ in range(r.randint(2, 3))).capitalize()


def phrase(r, lo=1, hi=4):
    parts = []
    for _ in range(r.randint(lo, hi)):
        x = r.random()
        parts.append(r.choice(UNICODE) if x < 0.04 else r.choice(WORDS) if x < 0.6 else word(r))
    s = " ".join(parts)
    x = r.random()
    if x < 0.01:  # a long title, as some classical and live releases have
        s = " ".join([s] + [r.choice(WORDS) for _ in range(28)])
    elif x < 0.03:
        s += r.choice([" (Live)", " (Remastered 2011)", " [Demo]", " - Radio Edit", " feat. " + word(r),
                       ": Part II", "?", " / " + word(r), ' "' + word(r) + '"'])
    return s


def safe(name, limit=120):
    out = "".join("_" if c in FORBIDDEN or ord(c) < 32 else c for c in name).strip(" .")
    return (out[:limit].rstrip(" .") or "_")


# ---------------------------------------------------------------- MP3
def tone_frames(work):
    """16 self-contained 72-byte MPEG-2.5 layer III frames (8 kHz, 8 kbps)."""
    frames = []
    for k in range(16):
        path = os.path.join(work, f"tone{k}.mp3")
        subprocess.run(["ffmpeg", "-y", "-hide_banner", "-loglevel", "error", "-f", "lavfi",
                        "-i", f"sine=frequency={220 + 55 * k}:sample_rate=8000", "-t", "1", "-ac", "1",
                        "-c:a", "libmp3lame", "-b:a", "8k", "-reservoir", "0", "-write_xing", "0",
                        "-id3v2_version", "0", "-f", "mp3", path], check=True)
        data = open(path, "rb").read()
        frame = data[72 * 6:72 * 7]  # past the encoder's start-up frames
        assert len(frame) == 72 and frame[0] == 0xFF and (frame[1] & 0xE0) == 0xE0
        assert frame[4 + (0 if frame[1] & 1 else 2)] == 0, "main_data_begin must be 0"
        frames.append(frame)
    assert len(set(frames)) == 16
    return frames


def audio(frames, n, length):
    digits = [(n >> (4 * i)) & 15 for i in range(5)]
    body = [frames[d] for d in digits] + [frames[(n * 7 + i) % 16] for i in range(length - 5)]
    return b"".join(body)


def id3(tags):
    def text(fid, value):
        data = b"\x01" + value.encode("utf-16")  # UTF-16 with BOM
        return fid.encode() + len(data).to_bytes(4, "big") + b"\0\0" + data
    body = b"".join(text(k, v) for k, v in tags if v)
    size = len(body)
    syncsafe = bytes([(size >> 21) & 127, (size >> 14) & 127, (size >> 7) & 127, size & 127])
    return b"ID3\x03\x00\x00" + syncsafe + body


# ---------------------------------------------------------------- music
def make_music(root, songs, frames, r):
    """Artist/Album (Year)/NN Title.mp3, with compilations, multi-disc albums,
    missing tags and about 2% byte-identical copies under _copies/."""
    os.makedirs(root, exist_ok=True)
    stats = {"songs": 0, "copies": 0, "albums": 0, "artists": set(), "compilations": 0}
    n = 0
    copies = []
    while n < songs:
        compilation = r.random() < 0.05
        artist = "Various Artists" if compilation else phrase(r, 1, 3)
        # Albums per artist: mostly 1-3, a long tail of prolific artists.
        albums = 1 if compilation else min(int(r.paretovariate(1.3)), 400)
        stats["artists"].add(artist)
        for _ in range(albums):
            if n >= songs:
                break
            album = phrase(r, 1, 4)
            year = r.randint(1955, 2026)
            genre = r.choice(GENRES[:12] if r.random() < 0.8 else GENRES)
            discs = 2 if r.random() < 0.03 else 1
            per_disc = max(1, min(int(r.gauss(11, 5)), 40))
            folder = os.path.join(root, safe(artist), safe(f"{album} ({year})"))
            while os.path.exists(folder):  # same name and year by chance
                folder += "_"
            os.makedirs(folder)
            stats["albums"] += 1
            stats["compilations"] += compilation
            missing_album = r.random() < 0.01
            for disc in range(1, discs + 1):
                for track in range(1, per_disc + 1):
                    if n >= songs:
                        break
                    title = phrase(r, 1, 5)
                    track_artist = phrase(r, 1, 3) if compilation else artist
                    tags = [("TIT2", "" if r.random() < 0.005 else title),
                            ("TPE1", "" if r.random() < 0.01 else track_artist),
                            ("TPE2", "Various Artists" if compilation else ""),
                            ("TALB", "" if missing_album else album),
                            ("TCON", genre), ("TRCK", f"{track}/{per_disc}"),
                            ("TPOS", f"{disc}/{discs}" if discs > 1 else ""), ("TYER", str(year))]
                    name = (f"{disc}-" if discs > 1 else "") + f"{track:02d} {safe(title, 80)}.mp3"
                    path = os.path.join(folder, name)
                    data = id3(tags) + audio(frames, n, 28 + (n % 29))
                    with open(path, "wb") as f:
                        f.write(data)
                    n += 1
                    stats["songs"] += 1
                    if r.random() < 0.02:
                        copies.append((path, data))
    for i, (path, data) in enumerate(copies):
        rel = os.path.relpath(path, root)
        dest = os.path.join(root, "_copies", f"{i % 50:02d}", rel)
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        with open(dest, "wb") as f:
            f.write(data)
        stats["copies"] += 1
    stats["artists"] = len(stats["artists"])
    return stats


# ---------------------------------------------------------------- video, photos
def tiny_video(work):
    path = os.path.join(work, "tiny.mkv")
    subprocess.run(["ffmpeg", "-y", "-hide_banner", "-loglevel", "error", "-f", "lavfi",
                    "-i", "testsrc2=size=64x36:rate=5", "-f", "lavfi", "-i", "sine=frequency=330:sample_rate=8000",
                    "-t", "2", "-c:v", "mpeg4", "-q:v", "20", "-c:a", "libmp3lame", "-b:a", "8k",
                    "-ac", "1", path], check=True)
    return open(path, "rb").read()


def tiny_jpeg(work):
    path = os.path.join(work, "tiny.jpg")
    subprocess.run(["ffmpeg", "-y", "-hide_banner", "-loglevel", "error", "-f", "lavfi",
                    "-i", "testsrc2=size=96x64", "-frames:v", "1", "-q:v", "8", path], check=True)
    return open(path, "rb").read()


def write(path, data, size=0):
    """size > len(data) pads the file with a sparse hole: the scanner's size
    floor for videos (50 MB movies, 5 MB episodes) and the sizes shown see a
    real-looking file that takes a few KB on disk."""
    with open(path, "wb") as f:
        f.write(data)
        if size > len(data):
            f.truncate(size)


def make_videos(base, movies, shows, eps, anime_shows, clip, r):
    stats = {"movies": 0, "episodes": 0, "anime": 0}
    for i in range(movies):
        title = phrase(r, 1, 4)
        year = r.randint(1930, 2026)
        name = safe(f"{title} ({year})")
        folder = os.path.join(base, "movies", f"{name[:1].upper() or '_'}", name)
        os.makedirs(folder, exist_ok=True)
        write(os.path.join(folder, name + ".mkv"), clip, r.randint(700, 4000) << 20)
        stats["movies"] += 1
    for kind, count in (("tv", shows), ("anime", anime_shows)):
        for _ in range(count):
            show = phrase(r, 1, 3)
            seasons = max(1, eps // 20)
            for season in range(1, seasons + 1):
                folder = os.path.join(base, kind, safe(show), f"Season {season:02d}")
                os.makedirs(folder, exist_ok=True)
                for e in range(1, 21):
                    if kind == "anime":
                        number = (season - 1) * 20 + e
                        name = f"{safe(show)} - {number:03d}.mkv"
                    else:
                        name = f"{safe(show)} - S{season:02d}E{e:02d} - {safe(phrase(r, 1, 4), 60)}.mkv"
                    write(os.path.join(folder, name), clip, r.randint(150, 700) << 20)
                    stats["episodes" if kind == "tv" else "anime"] += 1
    return stats


def make_photos(base, photos, jpeg, r):
    n = 0
    while n < photos:
        year = r.randint(2004, 2026)
        folder = os.path.join(base, "photos", str(year), safe(f"{year}-{r.randint(1, 12):02d} {phrase(r, 1, 3)}"))
        os.makedirs(folder, exist_ok=True)
        for _ in range(min(photos - n, max(1, int(r.expovariate(1 / 60))))):
            write(os.path.join(folder, f"IMG_{n:07d}.jpg"), jpeg)
            n += 1
    return {"photos": n}


def main():
    if len(sys.argv) != 3 or sys.argv[2] not in TIERS:
        sys.exit(__doc__)
    out = os.path.join(os.path.abspath(sys.argv[1]), sys.argv[2])
    if os.path.exists(out):
        sys.exit(f"{out} exists; remove it first")
    songs, movies, shows, eps, anime_shows, photos = TIERS[sys.argv[2]]
    r = random.Random(SEED)
    started = time.time()
    with tempfile.TemporaryDirectory() as work:
        frames = tone_frames(work)
        clip = tiny_video(work)
        jpeg = tiny_jpeg(work)
        stats = {"tier": sys.argv[2], "seed": SEED}
        stats.update(make_music(os.path.join(out, "music"), songs, frames, r))
        print(f"music: {stats['songs']} songs, {stats['copies']} copies, {time.time() - started:.0f}s", flush=True)
        stats.update(make_videos(out, movies, shows, eps, anime_shows, clip, r))
        print(f"videos: {stats['movies']} movies, {stats['episodes']} episodes, {stats['anime']} anime, "
              f"{time.time() - started:.0f}s", flush=True)
        stats.update(make_photos(out, photos, jpeg, r))
    stats["seconds"] = round(time.time() - started)
    with open(os.path.join(out, "library.json"), "w") as f:
        json.dump(stats, f, indent=1)
    print(json.dumps(stats))


if __name__ == "__main__":
    main()
