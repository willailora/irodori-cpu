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
- **Merges upstream 0.2.0.** The AVX2 kernels are now upstream's. Only the `int8` products are rewritten so that MSVC keeps their sums in registers. The Windows build alone changes how many channels the codec takes through the DFT and how long its last chunks are, as measured on an i9-14900K (see "Precision" in [docs/options.md](docs/options.md)). The same seed gives a different take than earlier Windows builds and than Linux builds.
- **`serve` and `update` are not available on Windows.** `serve` is written for POSIX sockets. Use `worker` and `say`.
- **Handles windowless processes.** Windows 11 efficiency mode (EcoQoS) can slow these processes down. `worker`, `say` and `voice` opt out of it.
- **Tested on a single machine: an i9-14900K on Windows 11.** Other AVX2 CPUs should work but have not been tested. This fork has not tested the Linux build or CPUs with AVX-512 either.

### Usage

Unzip `irodori-cpu-windows-x64-*.zip` from [Releases](https://github.com/willailora/irodori-cpu/releases) and run `irodori-cpu.exe`. The Visual C++ Redistributable is not needed. Use it as in [Quick start](#quick-start) below (`update` and `serve` are not available on Windows). Models are fetched into `%LOCALAPPDATA%\speech.cpp\models` with the curl that ships with Windows 10 and later.

To build it yourself, run these two lines with the Visual Studio 2022 C++ build tools and CMake:

```powershell
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build-win --config Release
```

### Writing a 24 kHz WAV with a distilled decoder

The MF model and v5-Small can use all four of DeNA's distilled decoders without changing the model file. With a 24 kHz decoder, `say` writes a 24 kHz WAV with no frequencies above 12 kHz.

DeNA distributes the decoders. See [DeNA's repository](https://huggingface.co/dena-ai/Semantic-DACVAE-Japanese-32dim-Distilled-Decoder) for the license. Download the directory containing all four decoder folders and pack them into one small GGUF file:

```powershell
python -m pip install numpy safetensors
python tools/convert-codec-decoders.py <downloaded-directory> decoders.gguf
```

Add `--codec-decoders decoders.gguf` to `say` and choose a decoder by name from the table, for example `--codec-decoder w384-24k`.

We measured synthesis time on an i9-14900K with 32 threads, the MF Q8_0 model, 8 steps and `int8`. Each time is the median of three runs, cycling through the five decoders on a warm `worker`.

| Decoder | Long sentence (20.7 s of audio) | Short sentence (3.8 s of audio) |
|---|---:|---:|
| `original` | 2.49 s | 0.68 s |
| `w768-48k` | 1.91 s | 0.58 s |
| `w384-48k` | 1.79 s | 0.55 s |
| `w768-24k` | 1.83 s | 0.57 s |
| `w384-24k` | 1.72 s | 0.50 s |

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

#### With upstream 0.2.0

We compared `v0.1.7-win.1` with the build that merges upstream 0.2.0 on the same Core i9-14900K on 2026-12-17, under the conditions of the table above, at 8 steps and `int8` only. Times change with the machine's other load from day to day, so they are not comparable with the table above.

| Text | 0.1.7-win.1 | 0.2.0 | Speed-up | RTFx in 0.2.0 | Time to the first audio |
|---|---:|---:|---:|---:|---:|
| Long (20.68 s) | 2.470 s | 2.352 s | 1.05x | 8.792 | 2.450 s to 1.891 s |
| Short (3.84 s) | 0.703 s | 0.653 s | 1.08x | 5.880 | 0.700 s to 0.606 s |

The peak working set fell from 1.41 to 1.10 GiB for the long text and from 1.35 to 0.93 GiB for the short one. Making a voice file from a 42.6 s recording with `voice` fell from 10.7 s to 3.0 s. The 0.2.0 worker sends audio as it is decoded, before the whole sentence is done.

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
  <img src="https://img.shields.io/badge/CPU-Linux%20x64%20%C2%B7%20arm64%20%C2%B7%20macOS-lightgrey?style=flat-square" alt="CPU on Linux x64 and arm64, and macOS">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-Apache--2.0-green?style=flat-square" alt="Apache License 2.0"></a>
</p>

irodori-cpu runs v5-Small and v5-Small-MF of [Irodori-TTS](https://github.com/Aratako/Irodori-TTS), a Japanese speech synthesis model, and DeNA's two PDD distillations of v5-Small, on computers without a GPU. It speaks in the voice of a recorded person, or in a voice and a way of speaking described in words.

- **Fast on the CPU alone.** On a 4-vCPU AMD EPYC, v5-Small-MF makes 12 seconds of speech a second. At `--precision f32` it still makes 3.7, about 9.8 times as fast as speech.cpp on the CPU.
- **One binary.** No Python and no CUDA. A model is fetched the first time it is used.
- **A stand-in for speech.cpp's worker.** It speaks the JSON Lines of `speech worker`, and shares its model files and voice files.
- **Checked against the official code.** Every stage, from the text's normalization to the audio, is compared with the official implementation.

One request makes up to 60 s of speech. A longer text is read a sentence at a time, joined with 0.3 s of silence. Given preceding speech and its words, it continues them in the same voice and manner ([worker](docs/worker.md#前の音声の続きを話す), [serve](docs/serve.md#前の音声の続きを話す)).

> To an agent: given this repository and asked to read text aloud or make a voice, read [skills/irodori-cpu/SKILL.md](skills/irodori-cpu/SKILL.md) and follow it.

## Install

On x86-64 or arm64 Linux (glibc 2.34 or later) or a Mac with Apple silicon (macOS 11 or later), this installs it as `~/.local/bin/irodori-cpu`. Linux arm64 and the Mac are supported from 0.2.0.

```sh
curl -fsSL https://raw.githubusercontent.com/nyosegawa/irodori-cpu/main/install.sh | sh
```

When a new release is out, `irodori-cpu update` installs it. Releases are signed, and `update` checks the signature before it replaces anything; when it does not hold, it stops and changes nothing. install.sh checks the same signature when the system has ssh-keygen. The keys' fingerprints are `SHA256:mfIC586dgdUuOLNQMfOnF/NOy8XO02q46goF0rZiaec` and `SHA256:PrBMLwe/C4OGxpxhO4sX1BF+S9xDHpIAVZ/Al79tFgI`. From 0.1.3 or earlier, run `update` once; the updates after it check the signature.

On ARM it runs on kernels written for each CPU's instructions, fastest on an Apple M4 or later, which has SME2. On an x86 CPU without AVX-512 it runs on kernels written for AVX2: on two cores of a Zen 3, v5-Small-MF made about 2 seconds of speech a second at `int8`. It runs without AVX2 too, about 10 times slower. To build from source, run `cmake -B build && cmake --build build -j` with CMake and a C++17 compiler.

On Windows x64, use the Visual Studio 2022 C++ Build Tools and CMake. Run these commands in PowerShell to build `build-win\Release\irodori-cpu.exe`. Rebuild to upgrade, as `update` and `serve` are unavailable on Windows.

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

# Describe the voice and the way of speaking in words (v5-Small and PDD)
irodori-cpu say irodori-tts-v5 --voice none --voice-caption "落ち着いた低い男性の声" \
  --instructions "ゆっくり話す" --text "明日の東京は晴れです。" -o out.wav

# Serve OpenAI's speech API at http://127.0.0.1:8080/v1
irodori-cpu serve irodori-tts-v5-mf
```

[docs/serve.md](docs/serve.md) shows how to use it from OpenAI's clients. To talk to it as to speech.cpp's worker, start `irodori-cpu worker` ([docs/worker.md](docs/worker.md)).

By default it runs a thread for each physical core, and no more than a cgroup's CPU quota allows. Where the cap cannot be seen, as on Muse, fewer `--threads` run faster.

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

Muse's VM has 4 vCPUs, but only about 1.5 CPUs of them can be used. On a VM with an AMD EPYC 9D25 it made about 3.4 seconds of speech a second on 20 sentences, about 140 s of speech (0.1.8, v5-Small-MF, `int8`, 2 threads). A VM with another CPU may run about half as fast.

## Models

| Name | Model | Default steps | Voice caption | File (q8_0 / f16) |
|---|---|---|---|---|
| `irodori-tts-v5-mf` | [Aratako/Irodori-TTS-v5-Small-MF](https://huggingface.co/Aratako/Irodori-TTS-v5-Small-MF) | 4 | no | 1.65 / 2.73 GB |
| `irodori-tts-v5` | [Aratako/Irodori-TTS-v5-Small](https://huggingface.co/Aratako/Irodori-TTS-v5-Small) | 40 (guided) | yes | 1.66 / 2.75 GB |
| `irodori-tts-v5-pdd4` | [dena-ai/Irodori-TTS-v5-Small-PDD-4step](https://huggingface.co/dena-ai/Irodori-TTS-v5-Small-PDD-4step) | 4 (fixed) | yes | 1.76 / 2.85 GB |
| `irodori-tts-v5-pdd2` | [dena-ai/Irodori-TTS-v5-Small-PDD-2step](https://huggingface.co/dena-ai/Irodori-TTS-v5-Small-PDD-2step) | 2 (fixed) | yes | 1.76 / 2.85 GB |

Every model takes a reference's voice, `--voice none` (the model chooses the voice), instructions on the way of speaking (`--instructions`) and v5's tags. The two PDD models are DeNA's distillations of v5-Small into 4 and 2 steps.

- Use the faster v5-Small-MF unless you need more. Use v5-Small to make a voice from a voice caption, or to tune the steps and the guidance.
- PDD4 runs no faster than MF. It is here for its accuracy when it continues a long text, and for voice captions, not for speed. Asked by speech.cpp to speak a paragraph of 30 sentences, each continuing the speech before it, PDD4 was heard at a CER of 5.61% and MF at 6.89%.
- PDD2 runs about 1.3 times as fast as MF. It sounds slightly less natural, though, and slurs words when it continues long speech (a CER of 19.9% on the same paragraph). Use it for a short text that should come sooner.
- The PDD files also hold two distilled, smaller decoders of the codec. `--codec-decoder w768-48k` or `w384-48k` turns the latent into audio faster. `w768-48k` sounds as the original decoder does; `w384-48k` slightly less natural.
- To use a voice made with v5-Small or PDD on MF, make a voice file from speech made in it.
- A name alone uses the Q8_0 file; `:f16`, as in `irodori-tts-v5-mf:f16`, uses the F16 one.
- The model files are kept in speech.cpp's folder, so speech.cpp can share them.

## Commands

| Command | What it does |
|---|---|
| `irodori-cpu say MODEL --text TEXT -o OUT.wav` | speaks a text into a WAVE file |
| `irodori-cpu worker MODEL` | answers JSON Lines on stdin (as speech.cpp's `speech worker` does) |
| `irodori-cpu serve MODEL [MODEL]` | serves OpenAI's speech API (`/v1/audio/speech`) over HTTP |
| `irodori-cpu voice REF.wav... OUT.voice.gguf` | makes a voice file from reference recordings |
| `irodori-cpu options MODEL [--json]` | lists the options a model takes, with their types, ranges and defaults |
| `irodori-cpu pull NAME[:TYPE]...` | fetches models and prints their paths |
| `irodori-cpu update [--check]` | updates to the latest release once its signature holds; `--check` only says whether one is out |

`say` and `worker` take speech.cpp's options by its names (`--steps`, `--seed`, `--speed` and others). [docs/options.md](docs/options.md) lists them (in Japanese).

## Accuracy and speed

`--precision` chooses the precision of the DiT's and the codec's matrix products. `int8`, the default, is the fastest and takes the least memory. `f32` gives the speech closest to the official implementation. Against `f32`, `int8` and `bf16` sound like another take of the same sentence, as easy to make out. On x86 every precision runs with AVX-512F/BW/VL or AVX2. `int8` runs several times faster on a CPU with AVX512_VNNI, and on a Xeon with AMX under Linux, `int8` and `bf16` multiply on AMX. With AVX2, `int8` runs about 1.3 times as fast as `f32`, and `bf16` no faster than `f32`. On ARM, `int8` runs faster with dotprod or i8mm.

Measured on a GCP c4d-highcpu-4 (AMD EPYC 9B45, 4 vCPU) with 20 sentences, about 150 s of speech (2026-12-17). Speed is given as seconds of speech made a second (RTFx).

| | `f32` | `bf16` | `int8` |
|---|---|---|---|
| v5-Small-MF, 4 steps, 4 threads | 3.65 | 6.68 | 11.9 |
| v5-Small, 40 steps, 4 threads | 0.412 | 0.756 | 1.35 |
| v5-Small, 16 steps, 4 threads | 0.941 | 1.72 | 3.08 |
| v5-Small-MF, capped at 1.5 CPUs, 2 threads | 2.71 | 4.85 | 8.43 |
| CER heard by qwen3-asr-1.7b, MF / v5-Small | 1.74% / 1.00% | 1.91% / 1.00% | 1.16% / 0.91% |
| Peak memory, MF | 1.7 GiB | 1.6 GiB | 0.9 GiB |

The PDD models and the distilled decoders were measured on the same VM at `int8` too. v5-Small-MF's numbers are the `int8` column above.

| `int8` | 4 threads | Capped at 1.5 CPUs, 2 threads | CER |
|---|---|---|---|
| PDD4 | 11.9 | 8.44 | 1.91% |
| PDD4, `--codec-decoder w768-48k` | 17.8 | 12.9 | 2.07% |
| PDD4, `--codec-decoder w384-48k` | 20.8 | 15.1 | 1.99% |
| PDD2 | 15.2 | 10.7 | 1.41% |

speech.cpp's worker on the same CPU made 0.374 with v5-Small-MF and 0.094 with v5-Small at 40 steps. `bf16` used AVX512_BF16 and `int8` used AVX512_VNNI. For AVX2, see [docs/options.md](docs/options.md) (in Japanese). [docs/accuracy.md](docs/accuracy.md) has the checks (in Japanese).

## Documentation

- [docs/options.md](docs/options.md): the commands' and the requests' options, and how to choose a precision
- [docs/worker.md](docs/worker.md): the worker's protocol
- [docs/serve.md](docs/serve.md): using it as OpenAI's speech API
- [docs/accuracy.md](docs/accuracy.md): the checks against the official implementation, and how speed is measured
- [AGENTS.md](AGENTS.md): the design and the measurements, for developers

## License

irodori-cpu's code is under the Apache License 2.0 ([LICENSE](LICENSE)).

The model files are the conversions [speech.cpp](https://github.com/nyosegawa/speech.cpp) put on Hugging Face. Each holds Aratako's [Irodori-TTS v5-Small](https://huggingface.co/Aratako/Irodori-TTS-v5-Small) or [v5-Small-MF](https://huggingface.co/Aratako/Irodori-TTS-v5-Small-MF), or DeNA's [4-step PDD model](https://huggingface.co/dena-ai/Irodori-TTS-v5-Small-PDD-4step) or [2-step one](https://huggingface.co/dena-ai/Irodori-TTS-v5-Small-PDD-2step), with the codec [Semantic-DACVAE-Japanese-32dim](https://huggingface.co/Aratako/Semantic-DACVAE-Japanese-32dim) and the text encoders. The PDD files also hold DeNA's distilled [decoders](https://huggingface.co/dena-ai/Semantic-DACVAE-Japanese-32dim-Distilled-Decoder) of the codec. All are under the MIT License.

Irodori-TTS comes with ethical restrictions. Imitating a person's voice without their consent and making speech to mislead are forbidden. Read the model cards before use.
