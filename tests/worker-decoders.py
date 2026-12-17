"""Check the MF worker's output and continuation input sample rates on Windows.

python -B tests/worker-decoders.py irodori-cpu.exe model.gguf decoders.gguf
"""
import base64
import json
import subprocess
import sys


RATES = {"original": 48000, "w768-48k": 48000, "w384-48k": 48000, "w768-24k": 24000, "w384-24k": 24000}
DEFAULT = "w384-24k"
SECONDS = 0.51003  # This gives an odd sample count at 48 kHz and ends partway through a frame.


def speak(key, **options):
    return dict(type="synthesize", id=key, voice="none", text="はい。", seed=3,
                seconds=SECONDS, keep_tail=True, **options)


def run(command, requests, default):
    source = "".join(json.dumps(r) + "\n" for r in requests).encode()
    p = subprocess.run(command, input=source, stdout=subprocess.PIPE, check=True, timeout=180)
    lines = iter(map(json.loads, p.stdout.splitlines()))
    ready = next(lines)
    assert ready["type"] == "ready" and ready["model"]["sample_rate"] == RATES[default]
    choices = next(o["choices"] for o in ready["model"]["options"] if o["name"] == "codec_decoder")
    assert len(choices) == len(RATES) and set(choices) == RATES.keys()
    pending = {r["id"]: r for r in requests if r["type"] == "synthesize"}
    audio, chunks = {}, {}
    for a in lines:
        key = a["id"]
        if a["type"] == "info" or "model" in a:
            assert a["type"] == "end" and a["model"] == ready["model"]
            continue
        req = pending[key]
        if a["type"] == "error":
            assert key == "bad" and a["error"]["code"] == "out_of_range" and a["error"]["option"] == "codec_decoder"
            del pending[key]
            continue
        rate = RATES[req.get("codec_decoder", default)]
        assert a["sample_rate"] == rate
        if a["type"] == "chunk":
            data = base64.b64decode(a["pcm"], validate=True)
            assert 0 < len(data) <= 2 * rate and len(data) % 2 == 0
            parts = chunks.setdefault(key, [])
            assert a["seq"] == len(parts)
            parts.append(a)
            audio[key] = audio.get(key, b"") + data
        else:
            assert a["type"] == "end" and a["samples"] == len(audio[key]) // 2 == int(SECONDS * rate)
            del pending[key]
    assert not pending
    return audio, chunks


def main():
    exe, model, decoders = sys.argv[1:]
    cmd = [exe, "worker", model, "--codec-decoders", decoders, "--threads", "6", "--steps", "1"]
    cases = [speak(name, codec_decoder=name) for name in RATES]
    cases += [speak("bad", codec_decoder="missing"), speak("default"), {"type": "info", "id": "info"}]
    audio, chunks = run(cmd, cases, "original")
    assert audio["default"] == audio["original"] and len(set(audio.values())) == len(RATES)
    for flags in (["--parallel", "2"], ["--low-memory"]):
        result, _ = run(cmd + ["--codec-decoder", DEFAULT] + flags, cases, DEFAULT)
        assert result["default"] == audio[DEFAULT]
        assert all(result[name] == audio[name] for name in RATES)
    # Reuse the 24 kHz output as history and vary only the output rate.
    follow = []
    for name in ("original", DEFAULT):
        follow.extend(dict(c, id=name) for c in chunks[DEFAULT])
        follow.append(speak(name, original_text="はい。", sample_rate=24000, codec_decoder=name))
    continued, _ = run(cmd, follow, "original")
    assert all(data != audio[name] for name, data in continued.items())
    print("Default decoder, per-request rates, fixed duration, parallel, low-memory and continuation checks passed.")


if __name__ == "__main__":
    main()
