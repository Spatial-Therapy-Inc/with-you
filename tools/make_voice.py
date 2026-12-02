#!/usr/bin/env python3
"""The default guiding lines of 此刻 (assets/voice/script.json), spoken by Alibaba Cloud's Qwen TTS, made into Opus
clips built into the firmware: main/voice_clips.c. Played when TA has not recorded that line.

    DASHSCOPE_API_KEY=… python3 tools/make_voice.py          # all of them (the WAVs are kept in build/voice/)
    python3 tools/make_voice.py --stub                        # no lines (main/voice_clips.c that plays nothing)

The key is read from the environment only: never printed, never written anywhere. The WAVs come back 24 kHz; ffmpeg
(with libopus) makes them mono 16 kHz Opus at 12 kbit/s, and the Ogg pages are taken apart into yaykit_speak's clip
format (YK_CLIP_OPUS: each packet after its 2-byte little-endian length).
"""
import hashlib
import json
import re
import wave
import os
import struct
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPT = os.path.join(ROOT, "assets", "voice", "script.json")
WORK = os.path.join(ROOT, "build", "voice")
OUT = os.path.join(ROOT, "main", "voice_clips.c")
SCENES = ["mask", "foot", "tea", "nap"]
MOMENTS = ["start", "middle", "last", "end"]
LANGS = ["zh", "en"]
API = "https://dashscope.aliyuncs.com/api/v1/services/aigc/multimodal-generation/generation"
MODEL = "qwen3-tts-flash"


def curl(args, data=None):
    """HTTPS through curl: python.org's Python on this Mac times out in the TLS handshake (curl does not)."""
    r = subprocess.run(["curl", "-sS", "--fail-with-body", "--max-time", "90"] + args, input=data, capture_output=True)
    if r.returncode != 0:
        sys.exit(f"curl: {r.stderr.decode(errors='replace')[:200]} {r.stdout.decode(errors='replace')[:300]}")
    return r.stdout


def speak(text, voice, lang, key):
    body = json.dumps({"model": MODEL, "input": {"text": text, "voice": voice,
                                                 "language_type": "Chinese" if lang == "zh" else "English"}}).encode()
    # The key goes to curl on its standard input (a header file), never on the command line.
    head = f"Authorization: Bearer {key}\nContent-Type: application/json\n".encode()
    r = subprocess.run(["curl", "-sS", "--fail-with-body", "--max-time", "90", "-X", "POST", API, "-H", "@-",
                        "--data-binary", body.decode()], input=head, capture_output=True)
    if r.returncode != 0:
        sys.exit(f"Qwen TTS: {r.stdout.decode(errors='replace')[:300]}")
    got = json.loads(r.stdout)
    url = ((got.get("output") or {}).get("audio") or {}).get("url")
    if not url:
        sys.exit(f"Qwen TTS: no audio in the answer: {json.dumps(got, ensure_ascii=False)[:300]}")
    for _ in range(4):  # the file can be empty for a moment after the answer: wait and fetch again
        wav = curl([url])
        if wav[:4] == b"RIFF":
            return wav
        time.sleep(2)
    return None


def speak_retry(text, voice, lang, key):
    for _ in range(3):
        wav = speak(text, voice, lang, key)
        if wav:
            return wav
    sys.exit(f"Qwen TTS: no WAV for {text[:20]}")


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


# A guide's pace (2026-12-01: the first voice was too quick; a tenth slower then was a touch too slow): each phrase
# spoken on its own, its silence trimmed, a twentieth slower, then a pause after it by its punctuation.
TEMPO = {"zh": 0.95, "en": 1.05}  # English is longer already, and the voice pauses a lot in it: a little faster
# English only: the voice leaves long gaps between its words; any longer than 0.3 s is cut to 0.2 s.
SQUEEZE = {"zh": "", "en": "silenceremove=stop_periods=-1:stop_duration=0.3:stop_threshold=-42dB:stop_silence=0.2,"}
PAUSE_SCALE = {"zh": 1.0, "en": 0.8}
PAUSE = {"，": .45, ",": .45, "；": .6, ";": .6, "。": .8, ".": .8, "！": .8, "!": .8, "？": .8, "?": .8,
         "……": 1.0, "...": 1.0}
SPLIT = re.compile(r"(……|\.\.\.|[，。；！？,.;!?])")


def phrases(text):
    """[(phrase with its punctuation, pause after it in seconds)]."""
    parts, out = SPLIT.split(text), []
    for i in range(0, len(parts), 2):
        words = parts[i].strip()
        mark = parts[i + 1] if i + 1 < len(parts) else ""
        if words:
            out.append((words + mark, PAUSE.get(mark, .45)))
        elif out and mark:
            out[-1] = (out[-1][0] + mark, max(out[-1][1], PAUSE.get(mark, .45)))
    return out


def pcm_of(wav_path, lang):
    """The phrase as 16 kHz mono PCM, its silences trimmed, a little slower (TEMPO)."""
    trim = "silenceremove=start_periods=1:start_threshold=-45dB:start_silence=0.04"
    return subprocess.run(["ffmpeg", "-loglevel", "error", "-i", wav_path, "-af",
                           f"{trim},areverse,{trim},areverse,{SQUEEZE[lang]}atempo={TEMPO[lang]}", "-ac", "1", "-ar", "16000",
                           "-f", "s16le", "-"], check=True, capture_output=True).stdout


def line_wav(name, lang, text, voice, key):
    """The whole line, phrase by phrase with its pauses, as a WAV in build/voice/."""
    pcm = b"\0\0" * int(.25 * 16000)
    parts = phrases(text)
    for i, (phrase, pause) in enumerate(parts):
        tag = hashlib.sha1(phrase.encode()).hexdigest()[:8]  # a phrase changed is spoken again
        wav = os.path.join(WORK, f"{name}-{lang}-{voice}-{i}-{tag}.wav")
        legacy = os.path.join(WORK, f"{name}-{lang}-{voice}-{i}.wav")
        if lang == "zh" and os.path.exists(legacy):  # the Chinese takes already heard and kept (their text unchanged)
            wav = legacy
        if not os.path.exists(wav) or open(wav, "rb").read(4) != b"RIFF":
            open(wav, "wb").write(speak_retry(phrase, voice, lang, key))
        pcm += pcm_of(wav, lang)
        if i + 1 < len(parts):
            pcm += b"\0\0" * int(pause * PAUSE_SCALE[lang] * 16000)
    pcm += b"\0\0" * int(.3 * 16000)
    out = os.path.join(WORK, f"{name}-{lang}.wav")
    with wave.open(out, "wb") as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(16000), w.writeframes(pcm)
    return out


def clip_of(wav_path):
    opus_path = wav_path[:-4] + ".opus"
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", wav_path, "-af",
                    "afade=t=in:d=0.02,areverse,afade=t=in:d=0.05,areverse", "-ac", "1", "-ar", "16000",
                    "-c:a", "libopus", "-b:a", "12k", "-application", "voip", "-frame_duration", "60", opus_path],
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
            wav = line_wav(name, lang, texts[lang], script["voice"], key)
            data = clip_of(wav)
            clips[(scene, moment, lang)] = data
            total += len(data)
            print(f"{name:12} {lang}  {len(data):6} bytes")
    write_c(clips)
    print(f"main/voice_clips.c: {len(clips)} lines, {total} bytes")


if __name__ == "__main__":
    main()
