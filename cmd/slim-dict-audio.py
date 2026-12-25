# Slim SumatraDictAudio.dat:
# - keep recorded clips only for common single words
# - recompress those clips to 24 kbps mono MP3
# - drop duplicate clips and ID3 tags
#
# Words without a kept clip fall back to the current Read Aloud voice.
#
# Requires:
#   python -m pip install wordfreq
#   ffmpeg on PATH
#
# Usage:
#   python cmd/slim-dict-audio.py --dict out/dbg64/dict
#   python cmd/slim-dict-audio.py --dict out/dbg64/dict --dry-run

from __future__ import annotations

import argparse
import hashlib
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

from wordfreq import zipf_frequency

DEFAULT_MIN_ZIPF = 3.5
DEFAULT_BITRATE = "24k"
DEFAULT_SAMPLE_RATE = "22050"
WORD_RE = re.compile(r"^[a-z]+(?:'[a-z]+)?$")


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Keep common-word dictionary audio and recompress it.")
    p.add_argument("--dict", required=True, help="Directory containing SumatraDict.idx/dat and SumatraDictAudio.dat")
    p.add_argument("--min-zipf", type=float, default=DEFAULT_MIN_ZIPF)
    p.add_argument("--bitrate", default=DEFAULT_BITRATE)
    p.add_argument("--sample-rate", default=DEFAULT_SAMPLE_RATE)
    p.add_argument("--workers", type=int, default=8)
    p.add_argument("--dry-run", action="store_true")
    return p.parse_args()


def headword_from_payload(dat: bytes, offset: int, size: int) -> str:
    chunk = dat[offset : offset + size].decode("utf-8", "replace")
    lines = chunk.split("\n")
    if len(lines) < 2:
        return ""
    hw = lines[1].strip()
    hw = re.sub(r"\s+\d+$", "", hw)
    return hw


def is_common_single_word(headword: str, min_zipf: float) -> bool:
    word = headword.strip().lower()
    if not WORD_RE.fullmatch(word):
        return False
    return zipf_frequency(word, "en") >= min_zipf


def load_idx(path: Path) -> list[list[str]]:
    rows: list[list[str]] = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        cols = line.split("\t")
        if len(cols) < 5:
            raise SystemExit(f"bad index line: {line}")
        if len(cols) == 5:
            cols.append("")
        rows.append(cols)
    return rows


def recompress_mp3(blob: bytes, bitrate: str, sample_rate: str) -> bytes:
    proc = subprocess.run(
        [
            "ffmpeg",
            "-hide_banner",
            "-loglevel",
            "error",
            "-i",
            "pipe:0",
            "-codec:a",
            "libmp3lame",
            "-b:a",
            bitrate,
            "-ac",
            "1",
            "-ar",
            sample_rate,
            "-map_metadata",
            "-1",
            "-id3v2_version",
            "0",
            "-f",
            "mp3",
            "pipe:1",
        ],
        input=blob,
        capture_output=True,
        check=False,
    )
    if proc.returncode != 0 or not proc.stdout:
        err = proc.stderr.decode("utf-8", "replace").strip()
        raise RuntimeError(err or f"ffmpeg failed with code {proc.returncode}")
    return proc.stdout


def main() -> int:
    args = parse_args()
    dict_dir = Path(args.dict)
    idx_path = dict_dir / "SumatraDict.idx"
    dat_path = dict_dir / "SumatraDict.dat"
    audio_path = dict_dir / "SumatraDictAudio.dat"
    for path in (idx_path, dat_path, audio_path):
        if not path.exists():
            raise SystemExit(f"missing {path}")

    rows = load_idx(idx_path)
    dat = dat_path.read_bytes()
    audio = audio_path.read_bytes()

    data_sizes: dict[int, int] = {}
    clips: dict[tuple[int, int], int] = {}
    for cols in rows:
        data_off = int(cols[1])
        data_sizes.setdefault(data_off, int(cols[2]))
        size = int(cols[4])
        if size <= 0:
            continue
        key = (int(cols[3]), size)
        clips.setdefault(key, data_off)

    keep_keys: list[tuple[int, int]] = []
    drop_bytes = 0
    keep_src_bytes = 0
    for key, data_off in clips.items():
        data_size = data_sizes.get(data_off, 0)
        hw = headword_from_payload(dat, data_off, data_size) if data_size else ""
        if is_common_single_word(hw, args.min_zipf):
            keep_keys.append(key)
            keep_src_bytes += key[1]
        else:
            drop_bytes += key[1]

    print(
        f"clips={len(clips)} keep={len(keep_keys)} drop={len(clips) - len(keep_keys)} "
        f"keep_src_bytes={keep_src_bytes} drop_bytes={drop_bytes} min_zipf={args.min_zipf}"
    )
    if args.dry_run:
        return 0

    # A second pass would recompress already slimmed 24 kbps clips.
    if audio_path.stat().st_size < 50 * 1024 * 1024 and len(keep_keys) == len(clips):
        print(f"{audio_path} already looks slimmed; skip")
        return 0

    backup_dir = dict_dir.parent / "dict-audio-full-backup"
    if not backup_dir.exists():
        backup_dir.mkdir(parents=True)
        shutil.copy2(idx_path, backup_dir / "SumatraDict.idx")
        shutil.copy2(audio_path, backup_dir / "SumatraDictAudio.dat")
        print(f"backed up original audio index to {backup_dir}")

    encoded: dict[tuple[int, int], bytes] = {}

    def encode_one(key: tuple[int, int]) -> tuple[tuple[int, int], bytes]:
        off, size = key
        blob = audio[off : off + size]
        if len(blob) != size:
            raise RuntimeError(f"short audio slice at {off}+{size}")
        return key, recompress_mp3(blob, args.bitrate, args.sample_rate)

    done = 0
    with ThreadPoolExecutor(max_workers=max(1, args.workers)) as pool:
        futures = [pool.submit(encode_one, key) for key in keep_keys]
        for fut in as_completed(futures):
            key, blob = fut.result()
            encoded[key] = blob
            done += 1
            if done % 500 == 0 or done == len(keep_keys):
                print(f"recompressed {done}/{len(keep_keys)}", file=sys.stderr)

    new_audio = bytearray()
    hash_to_loc: dict[str, tuple[int, int]] = {}
    key_to_loc: dict[tuple[int, int], tuple[int, int]] = {}
    for key in keep_keys:
        blob = encoded[key]
        digest = hashlib.sha1(blob).hexdigest()
        if digest in hash_to_loc:
            key_to_loc[key] = hash_to_loc[digest]
            continue
        loc = (len(new_audio), len(blob))
        new_audio.extend(blob)
        hash_to_loc[digest] = loc
        key_to_loc[key] = loc

    out_lines = ["# SumatraDict idx v1"]
    kept_rows = 0
    for cols in rows:
        size = int(cols[4])
        if size > 0:
            key = (int(cols[3]), size)
            loc = key_to_loc.get(key)
            if loc:
                cols[3] = str(loc[0])
                cols[4] = str(loc[1])
                cols[5] = "mp3"
                kept_rows += 1
            else:
                cols[3] = "0"
                cols[4] = "0"
                cols[5] = ""
        out_lines.append("\t".join(cols[:6]))

    tmp_audio = audio_path.with_suffix(".dat.tmp")
    tmp_idx = idx_path.with_suffix(".idx.tmp")
    tmp_audio.write_bytes(new_audio)
    tmp_idx.write_text("\n".join(out_lines) + "\n", encoding="utf-8")
    tmp_audio.replace(audio_path)
    tmp_idx.replace(idx_path)

    print(
        f"wrote {audio_path} bytes={len(new_audio)} unique_clips={len(hash_to_loc)} "
        f"index_rows_with_audio={kept_rows} bitrate={args.bitrate}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
