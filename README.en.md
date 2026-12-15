<!-- Modified in 2026 by willailora: added the section about the Windows fork. -->
<p align="center"><img src="docs/images/banner.png" alt="irodori-cpu" width="768"></p>

<p align="center">
  A fast runtime for Irodori-TTS that runs on the CPU alone. It works on Muse too
</p>

<p align="center">
  <a href="#install">Install</a> ·
  <a href="#quick-start">Quick start</a> ·
  <a href="#on-muse">On Muse</a> ·
  <a href="#models">Models</a> ·
  <a href="#commands">Commands</a> ·
  <a href="#accuracy-and-speed">Accuracy and speed</a> ·
  <a href="#documentation">Documentation</a>
</p>

<p align="center">
  <a href="README.md">日本語</a> · English
</p>

## About this fork (Windows)

This is a fork of [nyosegawa/irodori-cpu](https://github.com/nyosegawa/irodori-cpu) that runs on Windows. It is not official and not affiliated with the original repository. Please send questions about the Windows build to this repository, not to the original one.

- **Runs natively on Windows (MSVC).** No WSL needed.
- **Uses AVX2, FMA and F16C on CPUs without AVX-512.** The Windows build uses AVX-VNNI for `int8` when available. Otherwise it uses AVX2 integer instructions.
- **Includes the 0.1.7 changes to the DiT and codec.** Linear layers share their input conversion. The last decoder blocks run in chunks. The new `int8` scale applies to a whole row, so the same seed may give a different take than earlier Windows builds.
- **Handles windowless processes.** Windows 11 efficiency mode (EcoQoS) can slow these processes down. `worker`, `say` and `voice` opt out of it.
- **Tested on a single machine: an i9-14900K on Windows 11.** Other AVX2 CPUs should work but have not been tested. This fork has not tested the Linux build or CPUs with AVX-512 either.

### Usage

Unzip `irodori-cpu-windows-x64-*.zip` from [Releases](https://github.com/willailora/irodori-cpu/releases) and run `irodori-cpu.exe`. The Visual C++ Redistributable is not needed. Use it as in [Quick start](#quick-start) below (`update` is not available on Windows). Models are fetched into `%LOCALAPPDATA%\speech.cpp\models` with the curl that ships with Windows 10 and later.

To build it yourself, run these two lines with the Visual Studio 2022 C++ build tools and CMake:

```powershell
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build-win --config Release
```

### Speed on an i9-14900K

We compared the previous release `v0.1.1-win.1` (d1805b9) with `v0.1.7-win.1`, which merges upstream 0.1.7, on a Core i9-14900K with v5-Small-MF Q8_0, a voice file, seed 1 and 32 threads on 2026-12-15. Each worker read the short and long texts twice. We timed the second reading of each text and alternated the two builds for three rounds. Times are medians and exclude loading the model and saving the WAV.

| Text | Steps | Precision | 0.1.1-win.1 | 0.1.7-win.1 | Speed-up | RTFx in 0.1.7-win.1 |
|---|---:|---|---:|---:|---:|---:|
| Long (20.68 s) | 8 | `int8` | 5.045 s | 2.755 s | 1.83x | 7.505 |
| Short (3.84 s) | 8 | `int8` | 1.464 s | 0.768 s | 1.91x | 4.999 |
| Long (20.68 s) | 8 | `f32` | 6.667 s | 5.403 s | 1.23x | 3.828 |
| Short (3.84 s) | 8 | `f32` | 1.926 s | 1.282 s | 1.50x | 2.996 |
| Long (20.68 s) | 4 | `int8` | 3.317 s | 1.938 s | 1.71x | 10.672 |
| Short (3.84 s) | 4 | `int8` | 0.975 s | 0.514 s | 1.90x | 7.468 |

The peak working set for the long text at 8 steps fell from 2.67 to 1.42 GiB at `int8` and from 3.08 to 1.95 GiB at `f32`. RTFx is seconds of speech per second of processing. [AGENTS.md](AGENTS.md) records the builds and measurements.

For longer texts we recommend `--steps 8`. In an earlier listening test, noise appeared in the second half of a 20-second utterance at 4 steps.

#### Windows changes over time

The before and after measurements are from 2026-12-12. The last column uses the 2026-12-15 measurements above. Use the table above for a comparison under identical conditions.

| Test | Before the change | After the change (0.1.1-win.1) | 0.1.7-win.1 |
|---|---|---|---|
| 4.52 s of audio, 4 steps, `f32`, 8 threads | 143 s (plain) | 3.6 s (AVX2) | Not measured |
| Long text, 8 steps, `f32` | 11.8 s | 6.7 s | 5.403 s |
| Long text, 8 steps, `int8` | 11.3 s | 4.7 s | 2.755 s |
| Peak memory, `f32` | 4.0 GiB | 3.1 GiB | 1.95 GiB |
| Windowless process | 1.5 to 2 times slower | Same speed as with a window | EcoQoS opt-out retained |

---


<p align="center">
  <a href="https://github.com/nyosegawa/irodori-cpu/actions/workflows/build.yml"><img src="https://img.shields.io/github/actions/workflow/status/nyosegawa/irodori-cpu/build.yml?branch=main&style=flat-square&label=CI" alt="CI"></a>
  <a href="https://github.com/nyosegawa/irodori-cpu/releases/latest"><img src="https://img.shields.io/github/v/release/nyosegawa/irodori-cpu?style=flat-square" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/Linux-x64%20%C2%B7%20CPU-lightgrey?style=flat-square" alt="Linux x64, CPU">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-Apache--2.0-green?style=flat-square" alt="Apache License 2.0"></a>
</p>

irodori-cpu runs v5-Small and v5-Small-MF of [Irodori-TTS](https://github.com/Aratako/Irodori-TTS), a Japanese speech synthesis model, on computers without a GPU. It speaks in the voice of a recorded person, or in a voice and a way of speaking described in words.

- **Fast on the CPU alone.** On a 4-vCPU AMD EPYC, v5-Small-MF makes 2.9 seconds of speech a second, about 8 times as fast as speech.cpp on the CPU. With `--precision int8` it makes 9.3.
- **One binary.** No Python and no CUDA. A model is fetched the first time it is used.
- **A stand-in for speech.cpp's worker.** It speaks the JSON Lines of `speech worker`, and shares its model files and voice files.
- **Checked against the official code.** Every stage, from the text's normalization to the audio, is compared with the official implementation.

One request makes up to 60 s of speech. The skill's `read-aloud.py` reads a long text a sentence at a time into one file. It does not continue preceding speech, and it does not stream.

> To an agent: given this repository and asked to read text aloud or make a voice, read [skills/irodori-cpu/SKILL.md](skills/irodori-cpu/SKILL.md) and follow it.

## Install

On x86-64 Linux (glibc 2.34 or later), this installs it as `~/.local/bin/irodori-cpu`:

```sh
curl -fsSL https://raw.githubusercontent.com/nyosegawa/irodori-cpu/main/install.sh | sh
```

When a new release is out, `irodori-cpu update` installs it. Releases are signed, and `update` checks the signature before it replaces anything; when it does not hold, it stops and changes nothing. install.sh checks the same signature when the system has ssh-keygen. The keys' fingerprints are `SHA256:mfIC586dgdUuOLNQMfOnF/NOy8XO02q46goF0rZiaec` and `SHA256:PrBMLwe/C4OGxpxhO4sX1BF+S9xDHpIAVZ/Al79tFgI`. From 0.1.3 or earlier, run `update` once; the updates after it check the signature.

On Linux, a CPU without AVX-512 uses the slower plain kernels. To build from source, run `cmake -B build && cmake --build build -j` with CMake and a C++17 compiler.

On Windows x64, use the Visual Studio 2022 C++ Build Tools and CMake. Run these commands in PowerShell to build `build-win\Release\irodori-cpu.exe`. Rebuild to upgrade, as `update` is unavailable on Windows.

```powershell
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build-win --config Release
```

## Quick start

```sh
# Fetch the model (about 1.7 GB; say and the others fetch it too when given its name and it is missing)
irodori-cpu pull irodori-tts-v5-mf

# Make a voice file from a reference recording
irodori-cpu voice me.wav me.voice.gguf

# Speak in that voice; [笑い] is one of v5's tags
irodori-cpu say irodori-tts-v5-mf --voice me.voice.gguf --text "[笑い]明日の東京は晴れです。" -o out.wav

# Describe the voice and the way of speaking in words (v5-Small only)
irodori-cpu say irodori-tts-v5 --voice none --voice-caption "落ち着いた低い男性の声" \
  --instructions "ゆっくり話す" --text "明日の東京は晴れです。" -o out.wav
```

From a program, start `irodori-cpu worker`; [docs/worker.md](docs/worker.md) has its protocol.

Where the CPU time is capped, as in a container, fewer `--threads` than logical CPUs run faster.

## On Muse

Give Muse's agent this repository's URL and what you want:

```text
Speak 「今日はいい天気ですね。」 with https://github.com/nyosegawa/irodori-cpu.
```

The agent installs irodori-cpu, speaks the text and gives you the file. The speech and voices it makes are kept in `/home/hatch/irodori/`, so a replaced VM does not lose them.

You can also ask for these. Start each request with this repository's URL.

- **Speak in your own voice.** Attach a WAVE recording of one person speaking for a few seconds to a few tens of seconds, and ask "keep the voice of this recording as 'my voice'". After that, ask "read this in 'my voice'".
- **Make a voice from words.** Ask "make a calm, low male voice", and the agent makes five candidates; listen and choose one. Making them takes a few minutes.
- **Read a long text.** Attach the text and ask "read this aloud".

Do not imitate another person's voice without their consent.

Muse's VM has 4 vCPUs, but only about 1.5 CPUs of them can be used. On a VM with an AMD EPYC 9D25 it made about 2.4 seconds of speech a second on 20 sentences, about 150 s of speech (0.1.5, v5-Small-MF, `int8`, 2 threads). A VM with another CPU may run about half as fast.

## Models

| Name | Model | Default steps | Voice caption | File (q8_0 / f16) |
|---|---|---|---|---|
| `irodori-tts-v5-mf` | [Aratako/Irodori-TTS-v5-Small-MF](https://huggingface.co/Aratako/Irodori-TTS-v5-Small-MF) | 4 | no | 1.65 / 2.73 GB |
| `irodori-tts-v5` | [Aratako/Irodori-TTS-v5-Small](https://huggingface.co/Aratako/Irodori-TTS-v5-Small) | 40 (guided) | yes | 1.66 / 2.75 GB |

Both take a reference's voice, `--voice none` (the model chooses the voice), instructions on the way of speaking (`--instructions`) and v5's tags.

- Use the faster v5-Small-MF unless you need more. Use v5-Small to make a voice from a voice caption, or to tune the steps and the guidance.
- To use a voice made with v5-Small on MF, make a voice file from speech v5-Small made in it.
- A name alone uses the Q8_0 file; `:f16`, as in `irodori-tts-v5-mf:f16`, uses the F16 one.
- The model files are kept in speech.cpp's folder, so speech.cpp can share them.

## Commands

| Command | What it does |
|---|---|
| `irodori-cpu say MODEL --text TEXT -o OUT.wav` | speaks a text into a WAVE file |
| `irodori-cpu worker MODEL` | answers JSON Lines on stdin (as speech.cpp's `speech worker` does) |
| `irodori-cpu voice REF.wav... OUT.voice.gguf` | makes a voice file from reference recordings |
| `irodori-cpu pull NAME[:TYPE]...` | fetches models and prints their paths |
| `irodori-cpu update [--check]` | updates to the latest release once its signature holds; `--check` only says whether one is out |

`say` and `worker` take speech.cpp's options by its names (`--steps`, `--seed`, `--speed` and others). [docs/options.md](docs/options.md) lists them (in Japanese).

## Accuracy and speed

`--precision` chooses the precision of the DiT's and the codec's matrix products. `f32`, the default, is the closest to the official implementation. `bf16` and `int8` give another take of the same sentence. Speed depends on the CPU.

Measured on a GCP c4d-highcpu-4 (AMD EPYC 9B45, 4 vCPU) with 20 sentences, about 150 s of speech (2026-12-15). Speed is given as seconds of speech made a second (RTFx).

| | `f32` | `bf16` | `int8` |
|---|---|---|---|
| v5-Small-MF, 4 steps, 4 threads | 2.86 | 5.32 | 9.34 |
| v5-Small, 40 steps, 4 threads | 0.397 | 0.723 | 1.32 |
| v5-Small, 16 steps, 4 threads | 0.871 | 1.60 | 2.88 |
| v5-Small-MF, capped at 1.5 CPUs, 2 threads | 2.13 | 3.94 | 6.41 |
| CER heard by qwen3-asr-1.7b, MF / v5-Small | 1.66% / 1.00% | 1.66% / 1.00% | 1.33% / 1.00% |
| Peak memory, MF | 2.0 GiB | 2.0 GiB | 1.4 GiB |

speech.cpp's worker on the same CPU made 0.374 with v5-Small-MF and 0.094 with v5-Small at 40 steps. `bf16` used AVX512_BF16 and `int8` used AVX512_VNNI. For AVX2, see [docs/options.md](docs/options.md) (in Japanese). [docs/accuracy.md](docs/accuracy.md) has the checks (in Japanese).

## Documentation

- [docs/options.md](docs/options.md): the commands' and the requests' options, and how to choose a precision
- [docs/worker.md](docs/worker.md): the worker's protocol
- [docs/accuracy.md](docs/accuracy.md): the checks against the official implementation, and how speed is measured
- [AGENTS.md](AGENTS.md): the design and the measurements, for developers

## License

irodori-cpu's code is under the Apache License 2.0 ([LICENSE](LICENSE)).

The model files are the conversions [speech.cpp](https://github.com/nyosegawa/speech.cpp) put on Hugging Face. Each holds Aratako's [Irodori-TTS v5-Small](https://huggingface.co/Aratako/Irodori-TTS-v5-Small) or [v5-Small-MF](https://huggingface.co/Aratako/Irodori-TTS-v5-Small-MF), the codec [Semantic-DACVAE-Japanese-32dim](https://huggingface.co/Aratako/Semantic-DACVAE-Japanese-32dim) and the text encoders. All are under the MIT License.

Irodori-TTS comes with ethical restrictions. Imitating a person's voice without their consent and making speech to mislead are forbidden. Read the model cards before use.
