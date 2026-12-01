#!/usr/bin/env python3
"""The default guiding lines of 此刻 (assets/voice/script.json), spoken by Alibaba Cloud's Qwen TTS, made into Opus
clips built into the firmware: main/voice_clips.c. Played when TA has not recorded that line.

    DASHSCOPE_API_KEY=… python3 tools/make_voice.py          # all of them (the WAVs are kept in build/voice/)
    python3 tools/make_voice.py --stub                        # no lines (main/voice_clips.c that plays nothing)

The key is read from the environment only: never printed, never written anywhere. The WAVs come back 24 kHz; ffmpeg
(with libopus) makes them mono 16 kHz Opus at 16 kbit/s, and the Ogg pages are taken apart into yaykit_speak's clip
format (YK_CLIP_OPUS: each packet after its 2-byte little-endian length).
"""
import json
import os
import struct
import subprocess
import sys
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPT = os.path.join(ROOT, "assets", "voice", "script.json")
WORK = os.path.join(ROOT, "build", "voice")
OUT = os.path.join(ROOT, "main", "voice_clips.c")
SCENES = ["mask", "foot", "tea", "nap"]
MOMENTS = ["start", "middle", "last", "end"]
LANGS = ["zh", "en"]
API = "https://dashscope.aliyuncs.com/api/v1/services/aigc/multimodal-generation/generation"
MODEL = "qwen3-tts-flash"


def speak(text, voice, lang, key):
    body = json.dumps({"model": MODEL, "input": {"text": text, "voice": voice,
                                                 "language_type": "Chinese" if lang == "zh" else "English"}}).encode()
    req = urllib.request.Request(API, body, {"Authorization": "Bearer " + key, "Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(req, timeout=60) as r:
            got = json.load(r)
    except urllib.error.HTTPError as e:
        sys.exit(f"Qwen TTS: HTTP {e.code}: {e.read().decode(errors='replace')[:300]}")
    url = ((got.get("output") or {}).get("audio") or {}).get("url")
    if not url:
        sys.exit(f"Qwen TTS: no audio in the answer: {json.dumps(got, ensure_ascii=False)[:300]}")
    with urllib.request.urlopen(url, timeout=60) as r:
        return r.read()


def ogg_packets(data):
    """The audio packets of an Ogg Opus file (OpusHead and OpusTags left out)."""
    pos, packets, cur = 0, [], b""
    while pos + 27 <= len(data):
        assert data[pos:pos + 4] == b"OggS", "not Ogg"
        n = data[pos + 26]
        lacing = data[pos + 27:pos + 27 + n]
        body = pos + 27 + n
        for l in lacing:
            cur += data[body:body + l]
            body += l
            if l < 255:
                packets.append(cur)
                cur = b""
        pos = body
    assert packets[0][:8] == b"OpusHead" and packets[1][:8] == b"OpusTags"
    return packets[2:]


def clip_of(wav_path):
    opus_path = wav_path[:-4] + ".opus"
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", wav_path, "-af",
                    "afade=t=in:d=0.03,areverse,afade=t=in:d=0.08,areverse", "-ac", "1", "-ar", "16000",
                    "-c:a", "libopus", "-b:a", "16k", "-application", "voip", "-frame_duration", "60", opus_path],
                   check=True)
    out = b""
    for p in ogg_packets(open(opus_path, "rb").read()):
        out += struct.pack("<H", len(p)) + p
    return out


def write_c(clips):
    lines = ["// The default guiding lines (tools/make_voice.py from assets/voice/script.json; Qwen TTS): played when TA",
             "// has not recorded that line. Generated: do not edit.",
             '#include "voice.h"', ""]
    names = {}
    for (scene, moment, lang), data in sorted(clips.items()):
        name = f"v_{scene}_{moment}_{lang}"
        names[(scene, moment, lang)] = name
        lines.append(f"static const uint8_t {name}_data[] = {{")
        for i in range(0, len(data), 24):
            lines.append("    " + ", ".join(f"0x{b:02x}" for b in data[i:i + 24]) + ",")
        lines.append("};")
        lines.append(f"static const yk_clip_t {name} = {{.format = YK_CLIP_OPUS, .data = {name}_data, "
                     f".bytes = sizeof({name}_data), .samples = 0}};")
        lines.append("")
    lines.append("static const yk_clip_t *const CLIPS[VOICE_SCENES][VOICE_MOMENTS][2] = {")
    for scene in SCENES:
        row = []
        for moment in MOMENTS:
            pair = [("&" + names[(scene, moment, lang)]) if (scene, moment, lang) in names else "NULL" for lang in LANGS]
            row.append("{" + ", ".join(pair) + "}")
        lines.append("    {" + ", ".join(row) + "},")
    lines.append("};")
    lines += ["", "const yk_clip_t *voice_clip(int scene, int moment, bool english) {",
              "    if (scene < 0 || scene >= VOICE_SCENES || moment < 0 || moment >= VOICE_MOMENTS) return NULL;",
              "    return CLIPS[scene][moment][english ? 1 : 0];", "}", ""]
    open(OUT, "w").write("\n".join(lines))


def main():
    if "--stub" in sys.argv:
        write_c({})
        print("main/voice_clips.c: no lines")
        return
    key = os.environ.get("DASHSCOPE_API_KEY")
    if not key:
        sys.exit("DASHSCOPE_API_KEY is not set")
    script = json.load(open(SCRIPT, encoding="utf-8"))
    os.makedirs(WORK, exist_ok=True)
    clips, total = {}, 0
    for name, texts in script["lines"].items():
        scene, moment = name.split("-")
        for lang in LANGS:
            wav = os.path.join(WORK, f"{name}-{lang}.wav")
            if not os.path.exists(wav):
                open(wav, "wb").write(speak(texts[lang], script["voice"], lang, key))
            data = clip_of(wav)
            clips[(scene, moment, lang)] = data
            total += len(data)
            print(f"{name:12} {lang}  {len(data):6} bytes")
    write_c(clips)
    print(f"main/voice_clips.c: {len(clips)} lines, {total} bytes")


if __name__ == "__main__":
    main()
