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
- **Adds AVX2 kernels for CPUs without AVX-512.** They use AVX2, FMA and F16C, and AVX-VNNI for `int8` where the CPU has it. On an i9-14900K they are about 39 times faster than the plain kernels the original uses on CPUs without AVX-512.
- **Reworks how the codec and the DiT use memory** (on the Windows path only). The output is byte for byte the same as before.
- **Stays fast when a windowless process runs it.** Windows 11 puts windowless processes into efficiency mode (EcoQoS); `worker`, `say` and `voice` opt out of it.
- **Tested on a single machine: an i9-14900K on Windows 11.** Other AVX2 CPUs should work but have not been tested. This fork has not tested the Linux build or CPUs with AVX-512 either.

### Usage

Unzip `irodori-cpu-windows-x64-*.zip` from [Releases](../../releases) and run `irodori-cpu.exe`. The Visual C++ Redistributable is not needed. Use it as in [Quick start](#quick-start) below (`update` is not available on Windows). Models are fetched into `%LOCALAPPDATA%\speech.cpp\models` with the curl that ships with Windows 10 and later.

To build it yourself, run these two lines with the Visual Studio 2022 C++ build tools and CMake:

```powershell
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build-win --config Release
```

### Speed on an i9-14900K

Time for one `say` with v5-Small-MF, no reference voice (`--voice none`) and the default thread count (32), measured on 2026-12-12.

| Steps, precision | Short text (3.7 s of speech) | Long text (21.2 s of speech) |
|---|---|---|
| 8 steps, `f32` | 1.79 s | 6.68 s |
| 8 steps, `int8` | 1.27 s | 4.40 s |
| 4 steps, `f32` | 1.25 s | 4.76 s |
| 4 steps, `int8` | 0.84 s | 3.03 s |

With 4 steps, a long text of about 20 seconds became noisy in its second half, so `--steps 8` is recommended. `int8` sounds like another take of the same text read in `f32`.

Before and after the changes (i9-14900K, v5-Small-MF):

| | Before | After |
|---|---|---|
| Kernels on a CPU without AVX-512 (4.5 s of speech, 4 steps, `f32`, 8 threads) | 143 s (the original's plain kernels) | 3.6 s (AVX2) |
| A long text of about 21 s, 8 steps, `f32` | 11.8 s | 6.7 s |
| The same text, 8 steps, `int8` | 11.3 s | 4.7 s |
| Peak memory (`f32`) | 4.0 GiB | 3.1 GiB |
| Run from a windowless process | 1.5 to 2 times slower | The same as with a window |

From the second row on, "before" is the build that already had the AVX2 kernels. The long-text rows come from reworking how the codec and the DiT use memory.

---


<p align="center">
  <a href="https://github.com/nyosegawa/irodori-cpu/actions/workflows/build.yml"><img src="https://img.shields.io/github/actions/workflow/status/nyosegawa/irodori-cpu/build.yml?branch=main&style=flat-square&label=CI" alt="CI"></a>
  <a href="https://github.com/nyosegawa/irodori-cpu/releases/latest"><img src="https://img.shields.io/github/v/release/nyosegawa/irodori-cpu?style=flat-square" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/Linux-x64%20%C2%B7%20CPU-lightgrey?style=flat-square" alt="Linux x64, CPU">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-Apache--2.0-green?style=flat-square" alt="Apache License 2.0"></a>
</p>

irodori-cpu runs v5-Small and v5-Small-MF of [Irodori-TTS](https://github.com/Aratako/Irodori-TTS), a Japanese speech synthesis model, on computers without a GPU. It speaks in the voice of a reference recording, or in a voice and a way of speaking described in words.

- **Fast on the CPU alone.** On a 4-vCPU AMD EPYC, v5-Small-MF makes 2.2 seconds of speech a second, 5.8 times speech.cpp on the CPU. With `--precision int8` it makes 4.0.
- **One binary.** No Python and no CUDA. A model is fetched the first time it is used.
- **Used as speech.cpp's worker is.** It speaks the JSON Lines of `speech worker` and shares its voice files.
- **Checked against the official code.** Every stage, from the text's normalization to the audio, is compared with the official implementation.

It does not continue preceding speech, and it does not stream. One request makes up to 60 s of speech; the skill's `read-aloud.py` reads a long text a sentence at a time into one file.

> To an agent: given this repository and asked to read text aloud or make a voice, read [skills/irodori-cpu/SKILL.md](skills/irodori-cpu/SKILL.md) and follow it.

## Install

On x86-64 Linux (glibc 2.34 or later), run:

```sh
curl -fsSL https://raw.githubusercontent.com/nyosegawa/irodori-cpu/main/install.sh | sh
```

It is then run as `~/.local/bin/irodori-cpu`. Running the line again updates it to the latest release. The program selects AVX-512 or AVX2 with FMA and F16C. CPUs without either set run the slower plain kernels.

To build from source, run `cmake -B build && cmake --build build -j` with CMake and a C++17 compiler.

On Windows x64, use the Visual Studio 2022 C++ Build Tools and CMake. Run these commands in PowerShell to build `build-win\Release\irodori-cpu.exe`. Rebuild to upgrade, as `update` is unavailable on Windows.

```powershell
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64
cmake --build build-win --config Release
```

## Quick start

```sh
# Fetch the model (about 1.7 GB; say and the others fetch it too when it is missing)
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

The agent installs irodori-cpu, speaks the text and gives you the file. The speech and voices it makes stay in `/home/hatch/irodori/`, so a replaced VM does not lose them. Ask the same way the next time.

You can also ask:

- **Speak in your own voice.** Attach a WAVE recording of one person speaking for a few seconds to a few tens of seconds, and ask "With https://github.com/nyosegawa/irodori-cpu, keep the voice of this recording as 'my voice'"; then "With https://github.com/nyosegawa/irodori-cpu, read this in 'my voice'".
- **Make a voice from words.** Ask "With https://github.com/nyosegawa/irodori-cpu, make a calm, low male voice". The agent makes five candidates; listen and choose one. Making them takes a few minutes.
- **Read a long text.** Attach the text and ask "With https://github.com/nyosegawa/irodori-cpu, read this aloud".

A person's voice cannot be imitated without their consent.

Muse's VM has 4 vCPUs, but only about 1.5 CPUs of them can be used. On a VM with an AMD EPYC 9D25 it made about 1.3 seconds of speech a second on short sentences (v5-Small-MF, int8, 2 threads). Some VMs have another CPU and run about half as fast.

## Models

| Name | Model | Default steps | Reference | `none` | Voice caption | Instructions | Tags | File (q8_0 / f16) |
|---|---|---|---|---|---|---|---|---|
| `irodori-tts-v5-mf` | [Aratako/Irodori-TTS-v5-Small-MF](https://huggingface.co/Aratako/Irodori-TTS-v5-Small-MF) | 4 | ✓ | ✓ | no | ✓ | ✓ | 1.65 / 2.73 GB |
| `irodori-tts-v5` | [Aratako/Irodori-TTS-v5-Small](https://huggingface.co/Aratako/Irodori-TTS-v5-Small) | 40 (guided) | ✓ | ✓ | ✓ | ✓ | ✓ | 1.66 / 2.75 GB |

- For speed, use v5-Small-MF. For voice captions, or to tune the steps and the guidance, use v5-Small.
- A name alone uses the Q8_0 file; `:f16`, as in `irodori-tts-v5-mf:f16`, uses the F16 one.
- The model files are kept in speech.cpp's folder, so speech.cpp can share them.
- v5-Small-MF does not take voice captions. To use a voice described in words with MF, make a voice file from speech v5-Small made.

## Commands

| Command | What it does |
|---|---|
| `irodori-cpu say MODEL --text TEXT -o OUT.wav` | speaks a text into a WAVE file |
| `irodori-cpu worker MODEL` | answers JSON Lines on stdin (as speech.cpp's `speech worker` does) |
| `irodori-cpu voice REF.wav... OUT.voice.gguf` | makes a voice file from reference recordings |
| `irodori-cpu pull NAME[:TYPE]...` | fetches models and prints their paths |
| `irodori-cpu update [--check]` | updates to the latest release; `--check` only says whether one is out |

`say` and `worker` take speech.cpp's options by its names (`--steps`, `--seed`, `--speed` and others). [docs/options.md](docs/options.md) lists them (in Japanese).

## Accuracy and speed

`--precision` chooses the precision of the DiT's and the codec's matrix products. `f32`, the default, is the closest to the official implementation. `bf16` and `int8` give another take of the same sentence. Speed depends on the CPU.

Measured on a GCP c4d-highcpu-4 (AMD EPYC 9B45, 4 vCPU) with 20 sentences (about 150 s of speech), on 2026-12-11. The numbers are seconds of speech made a second (RTFx).

| | `f32` | `bf16` | `int8` |
|---|---|---|---|
| v5-Small-MF, 4 steps, 4 threads | 2.18 | 3.02 | 4.03 |
| v5-Small, 40 steps, 4 threads | 0.340 | 0.543 | 0.750 |
| v5-Small, 16 steps, 4 threads | 0.728 | 1.124 | 1.549 |
| v5-Small-MF, capped at 1.5 CPUs, 2 threads | 1.68 | 2.46 | 3.25 |
| CER heard by qwen3-asr-1.7b, MF / v5-Small | 1.74% / 1.00% | 1.82% / 1.08% | 1.16% / 0.91% |
| Peak memory, MF | 3.1 GiB | 3.0 GiB | 2.4 GiB |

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
