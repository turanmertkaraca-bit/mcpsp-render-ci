#!/usr/bin/env python3
"""
Fetch official Minecraft Java 1.7.10 audio assets from Mojang and pack them
into MCPSP PSP binary sound/cave/music banks:
  - sounds.bin     (22050 Hz s8 mono PCM, PACK_MAGIC 0x4753434D)
  - sounds_lo.bin  (11025 Hz s8 mono PCM, PACK_MAGIC 0x4753434D)
  - caves.bin      (22050 Hz s8 mono PCM, PACK_MAGIC 0x4753434D)
  - music.bin      (44100 Hz 128k CBR stereo MP3, MUSIC_MAGIC 0x34554D4D)
"""
import concurrent.futures
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import urllib.request

PACK_MAGIC = 0x4753434D
MUSIC_MAGIC = 0x34554D4D
NAME_LEN = 24
MANIFEST_URL = "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"
RES_BASE = "https://resources.download.minecraft.net"

# Map MCPSP sound names (<=23 chars) -> Mojang 1.7.10 asset keys (without "minecraft/sounds/")
SFX_MAP = {
    "damage.fallbig":   ["damage/fallbig.ogg"],
    "damage.fallsmall": ["damage/fallsmall.ogg"],
    "fire.fire":        ["fire/fire.ogg"],
    "fire.ignite":      ["fire/ignite.ogg"],
    "liquid.water":     ["liquid/water.ogg"],
    "liquid.lava":      ["liquid/lava.ogg"],

    "step.cloth":       ["step/cloth1.ogg", "step/cloth2.ogg", "step/cloth3.ogg", "step/cloth4.ogg"],
    "step.grass":       ["step/grass1.ogg", "step/grass2.ogg", "step/grass3.ogg", "step/grass4.ogg", "step/grass5.ogg", "step/grass6.ogg"],
    "step.gravel":      ["step/gravel1.ogg", "step/gravel2.ogg", "step/gravel3.ogg", "step/gravel4.ogg"],
    "step.sand":        ["step/sand1.ogg", "step/sand2.ogg", "step/sand3.ogg", "step/sand4.ogg", "step/sand5.ogg"],
    "step.stone":       ["step/stone1.ogg", "step/stone2.ogg", "step/stone3.ogg", "step/stone4.ogg", "step/stone5.ogg", "step/stone6.ogg"],
    "step.wood":        ["step/wood1.ogg", "step/wood2.ogg", "step/wood3.ogg", "step/wood4.ogg", "step/wood5.ogg", "step/wood6.ogg"],

    "random.bow":         ["random/bow.ogg"],
    "random.bowhit":      ["random/bowhit1.ogg", "random/bowhit2.ogg", "random/bowhit3.ogg", "random/bowhit4.ogg"],
    "random.break":       ["random/break.ogg"],
    "random.burp":        ["random/burp.ogg"],
    "random.chestclosed": ["random/chestclosed.ogg"],
    "random.chestopen":   ["random/chestopen.ogg"],
    "random.click":       ["random/click.ogg"],
    "random.door_close":  ["random/door_close.ogg"],
    "random.door_open":   ["random/door_open.ogg"],
    "random.drink":       ["random/drink.ogg"],
    "random.eat":         ["random/eat1.ogg", "random/eat2.ogg", "random/eat3.ogg"],
    "random.explode":     ["random/explode1.ogg", "random/explode2.ogg", "random/explode3.ogg", "random/explode4.ogg"],
    "random.fizz":        ["random/fizz.ogg"],
    "random.fuse":        ["random/fuse.ogg"],
    "random.glass":       ["random/glass1.ogg", "random/glass2.ogg", "random/glass3.ogg"],
    "random.hurt":        ["damage/hit1.ogg", "damage/hit2.ogg", "damage/hit3.ogg"],
    "random.pop":         ["random/pop.ogg"],
    "random.pop2":        ["random/pop.ogg"],
    "random.splash":      ["random/splash.ogg", "liquid/splash.ogg"],

    "mob.chicken":        ["mob/chicken/say1.ogg", "mob/chicken/say2.ogg", "mob/chicken/say3.ogg"],
    "mob.chickenhurt":    ["mob/chicken/hurt1.ogg", "mob/chicken/hurt2.ogg"],
    "mob.cow":            ["mob/cow/say1.ogg", "mob/cow/say2.ogg", "mob/cow/say3.ogg", "mob/cow/say4.ogg"],
    "mob.cowhurt":        ["mob/cow/hurt1.ogg", "mob/cow/hurt2.ogg", "mob/cow/hurt3.ogg"],
    "mob.creeper":        ["mob/creeper/say1.ogg", "mob/creeper/say2.ogg", "mob/creeper/say3.ogg", "mob/creeper/say4.ogg"],
    "mob.creeperdeath":   ["mob/creeper/death.ogg"],
    "mob.pig":            ["mob/pig/say1.ogg", "mob/pig/say2.ogg", "mob/pig/say3.ogg"],
    "mob.pigdeath":       ["mob/pig/death.ogg"],
    "mob.sheep":          ["mob/sheep/say1.ogg", "mob/sheep/say2.ogg", "mob/sheep/say3.ogg"],
    "mob.skeleton":       ["mob/skeleton/say1.ogg", "mob/skeleton/say2.ogg", "mob/skeleton/say3.ogg"],
    "mob.skeletonhurt":   ["mob/skeleton/hurt1.ogg", "mob/skeleton/hurt2.ogg", "mob/skeleton/hurt3.ogg", "mob/skeleton/hurt4.ogg"],
    "mob.spider":         ["mob/spider/say1.ogg", "mob/spider/say2.ogg", "mob/spider/say3.ogg", "mob/spider/say4.ogg"],
    "mob.spiderdeath":    ["mob/spider/death.ogg"],
    "mob.villager.idle":  ["mob/villager/idle1.ogg", "mob/villager/idle2.ogg", "mob/villager/idle3.ogg"],
    "mob.villager.hit":   ["mob/villager/hit1.ogg", "mob/villager/hit2.ogg", "mob/villager/hit3.ogg"],
    "mob.villager.death": ["mob/villager/death.ogg"],
    "mob.zombie":         ["mob/zombie/say1.ogg", "mob/zombie/say2.ogg", "mob/zombie/say3.ogg"],
    "mob.zombiehurt":     ["mob/zombie/hurt1.ogg", "mob/zombie/hurt2.ogg"],
    "mob.zombiedeath":    ["mob/zombie/death.ogg"],
    "mob.zombie.wood":      ["mob/zombie/wood1.ogg", "mob/zombie/wood2.ogg", "mob/zombie/wood3.ogg", "mob/zombie/wood4.ogg"],
    "mob.zombie.woodbreak": ["mob/zombie/woodbreak.ogg"],
    "mob.zombiepig.zpig":      ["mob/zombiepig/zpig1.ogg", "mob/zombiepig/zpig2.ogg", "mob/zombiepig/zpig3.ogg", "mob/zombiepig/zpig4.ogg"],
    "mob.zombiepig.zpigangry": ["mob/zombiepig/zpigangry1.ogg", "mob/zombiepig/zpigangry2.ogg", "mob/zombiepig/zpigangry3.ogg", "mob/zombiepig/zpigangry4.ogg"],
    "mob.zombiepig.zpighurt":  ["mob/zombiepig/zpighurt1.ogg", "mob/zombiepig/zpighurt2.ogg"],
    "mob.zombiepig.zpigdeath": ["mob/zombiepig/zpigdeath.ogg"],
}

CAVE_SOUNDS = [f"ambient/cave/cave{i}.ogg" for i in range(1, 14)]

MUSIC_TRACKS = [
    ("calm1",   "music/game/calm1.ogg"),
    ("calm2",   "music/game/calm2.ogg"),
    ("calm3",   "music/game/calm3.ogg"),
    ("hal1",    "music/game/hal1.ogg"),
    ("hal2",    "music/game/hal2.ogg"),
    ("hal3",    "music/game/hal3.ogg"),
    ("hal4",    "music/game/hal4.ogg"),
    ("nuance1", "music/game/nuance1.ogg"),
    ("nuance2", "music/game/nuance2.ogg"),
    ("piano1",  "music/game/piano1.ogg"),
    ("piano2",  "music/game/piano2.ogg"),
    ("piano3",  "music/game/piano3.ogg"),
]


def fetch_json(url):
    req = urllib.request.Request(url, headers={"User-Agent": "MCPSP-AssetBuilder/1.0"})
    with urllib.request.urlopen(req, timeout=20) as r:
        return json.loads(r.read().decode("utf-8"))


def download_asset(args):
    rel_key, file_hash, dst_path = args
    if os.path.exists(dst_path) and os.path.getsize(dst_path) > 0:
        return True
    os.makedirs(os.path.dirname(dst_path), exist_ok=True)
    url = f"{RES_BASE}/{file_hash[:2]}/{file_hash}"
    for attempt in range(3):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "MCPSP-AssetBuilder/1.0"})
            with urllib.request.urlopen(req, timeout=30) as r:
                data = r.read()
            if data:
                with open(dst_path, "wb") as f:
                    f.write(data)
                return True
        except Exception as e:
            if attempt == 2:
                print(f"WARN: failed {rel_key}: {e}", file=sys.stderr)
    return False


def encode_s8_pcm(ogg_path, rate):
    cmd = [
        "ffmpeg", "-v", "error", "-y", "-i", ogg_path,
        "-ac", "1", "-ar", str(rate), "-f", "s8", "pipe:1"
    ]
    res = subprocess.run(cmd, stdout=subprocess.PIPE, check=True)
    return res.stdout


def encode_mp3_cbr128(ogg_path):
    cmd = [
        "ffmpeg", "-v", "error", "-y", "-i", ogg_path,
        "-vn", "-ac", "2", "-ar", "44100", "-b:a", "128k",
        "-write_xing", "0", "-id3v2_version", "0", "-f", "mp3", "pipe:1"
    ]
    res = subprocess.run(cmd, stdout=subprocess.PIPE, check=True)
    return res.stdout


def write_bank(out_path, magic, rate, items):
    # items: list of (name_str, payload_bytes)
    # Sort strictly by ASCII name so C bsearch (strcmp) finds every entry.
    items_sorted = sorted(items, key=lambda it: it[0].encode("ascii"))
    offset = 0
    index_blob = bytearray()
    payload = bytearray()
    for name, data in items_sorted:
        raw_name = name.encode("ascii")[:NAME_LEN - 1]
        index_blob += struct.pack("<24sII", raw_name.ljust(NAME_LEN, b"\x00"), offset, len(data))
        payload += data
        offset += len(data)
    header = struct.pack("<4I", magic, len(items_sorted), len(payload), rate)
    with open(out_path, "wb") as f:
        f.write(header)
        f.write(index_blob)
        f.write(payload)
    print(f"Wrote {out_path}: {len(items_sorted)} entries, {len(payload) / 1024:.1f} KB payload @ {rate} Hz")


def main():
    if len(sys.argv) < 2:
        print("Usage: build_1710_sounds.py <out_sound_dir>")
        sys.exit(1)
    if not shutil.which("ffmpeg"):
        print("ERROR: ffmpeg not found on PATH", file=sys.stderr)
        sys.exit(1)

    out_dir = sys.argv[1]
    os.makedirs(out_dir, exist_ok=True)

    manifest = fetch_json(MANIFEST_URL)
    v1710 = next(v for v in manifest["versions"] if v["id"] == "1.7.10")
    vjson = fetch_json(v1710["url"])
    objects = fetch_json(vjson["assetIndex"]["url"])["objects"]

    wanted_keys = set()
    for keys in SFX_MAP.values():
        wanted_keys.update(keys)
    wanted_keys.update(CAVE_SOUNDS)
    for _, key in MUSIC_TRACKS:
        wanted_keys.add(key)

    with tempfile.TemporaryDirectory() as tmp:
        jobs = []
        ogg_paths = {}
        for k in sorted(wanted_keys):
            obj = objects.get(f"minecraft/sounds/{k}")
            if not obj:
                continue
            dst = os.path.join(tmp, k)
            ogg_paths[k] = dst
            jobs.append((k, obj["hash"], dst))

        print(f"Downloading {len(jobs)} official 1.7.10 sound assets...")
        with concurrent.futures.ThreadPoolExecutor(max_workers=12) as pool:
            list(pool.map(download_asset, jobs))

        # 1. sounds.bin (22050 Hz) & sounds_lo.bin (11025 Hz)
        # Cache PCM per ogg key so duplicate mappings (random.pop / random.pop2) share decoding
        for filename, rate in [("sounds.bin", 22050), ("sounds_lo.bin", 11025)]:
            pcm_cache = {}
            entries = []
            for ev_name, keys in SFX_MAP.items():
                for k in keys:
                    p = ogg_paths.get(k)
                    if not p or not os.path.exists(p):
                        continue
                    if k not in pcm_cache:
                        pcm_cache[k] = encode_s8_pcm(p, rate)
                    entries.append((ev_name, pcm_cache[k]))
            if entries:
                write_bank(os.path.join(out_dir, filename), PACK_MAGIC, rate, entries)

        # 2. caves.bin (22050 Hz)
        cave_entries = []
        for k in CAVE_SOUNDS:
            p = ogg_paths.get(k)
            if p and os.path.exists(p):
                cave_entries.append(("ambient.cave", encode_s8_pcm(p, 22050)))
        if cave_entries:
            write_bank(os.path.join(out_dir, "caves.bin"), PACK_MAGIC, 22050, cave_entries)

        # 3. music.bin (44100 Hz 128kbps CBR MP3)
        music_entries = []
        for tr_name, k in MUSIC_TRACKS:
            p = ogg_paths.get(k)
            if p and os.path.exists(p):
                music_entries.append((tr_name, encode_mp3_cbr128(p)))
        if music_entries:
            write_bank(os.path.join(out_dir, "music.bin"), MUSIC_MAGIC, 44100, music_entries)


    # Also apply deterministic pixel-art asset updates (Emerald icon & Villager texture)
    data_dir = os.path.dirname(os.path.abspath(out_dir))
    assets_script = os.path.join(os.path.dirname(os.path.abspath(__file__)), "build_1710_assets.py")
    if os.path.exists(assets_script):
        subprocess.run([sys.executable, assets_script, data_dir], check=True)

if __name__ == "__main__":
    main()
