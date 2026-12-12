<!-- Modified in 2026 by willailora: added the section about the Windows fork. -->
<p align="center"><img src="docs/images/banner.png" alt="irodori-cpu" width="768"></p>

<p align="center">
  CPU だけで動く Irodori-TTS 向けの高速ランタイム。Muse でも使えます
</p>

<p align="center">
  <a href="#インストール">インストール</a> ·
  <a href="#クイックスタート">クイックスタート</a> ·
  <a href="#muse-で使う">Muse で使う</a> ·
  <a href="#モデル">モデル</a> ·
  <a href="#コマンド">コマンド</a> ·
  <a href="#精度と速度">精度と速度</a> ·
  <a href="#ドキュメント">ドキュメント</a>
</p>

<p align="center">
  日本語 · <a href="README.en.md">English</a>
</p>

## このフォークについて(Windows 版)

これは [nyosegawa/irodori-cpu](https://github.com/nyosegawa/irodori-cpu) を Windows で動かすためのフォークです。公式のものではなく、元のリポジトリとは関係ありません。Windows 版についての問い合わせは、元のリポジトリではなく、このリポジトリへお願いします。

- **Windows(MSVC)でそのまま動きます。** WSL は要りません。
- **AVX-512 のない CPU のために、AVX2 の計算を足しました。** AVX2・FMA・F16C を使い、`int8` では AVX-VNNI があれば使います。i9-14900K では、元の版が AVX-512 のない CPU で使う汎用の計算より、約39倍速くなりました。
- **音への戻し(codec)と DiT の、メモリの使い方を直しました**(Windows の道だけ)。出力の音は直す前とバイト単位で同じです。
- **窓のないプロセスから動かしても遅くなりません。** Windows 11 は窓のないプロセスを効率モード(EcoQoS)にするので、`worker`・`say`・`voice` はそれを外します。
- **確かめたのは i9-14900K(Windows 11)の1台だけです。** ほかの AVX2 の CPU でも動くはずですが、確かめていません。Linux のビルドと、AVX-512 のある CPU での動きも、このフォークでは確かめていません。

### 使い方

[Releases](../../releases) の `irodori-cpu-windows-x64-*.zip` を展開して、`irodori-cpu.exe` を使います。Visual C++ の再頒布パッケージは要りません。使い方は下の[クイックスタート](#クイックスタート)と同じです(Windows では `update` は使えません)。モデルは `%LOCALAPPDATA%\speech.cpp\models` に取得します(Windows 10 以降に入っている curl を使います)。

自分でビルドするときは、Visual Studio 2022 の C++ ビルドツールと CMake で次の2行を実行します。

```powershell
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build-win --config Release
```

### i9-14900K での速さ

v5-Small-MF・参照音声なし(`--voice none`)・スレッドは既定(32)で、1回の `say` で作るのにかかった時間です(2026年12月12日)。

| 手数・精度 | 短い文(音声3.7秒) | 長い文(音声21.2秒) |
|---|---|---|
| 8手・`f32` | 1.79秒 | 6.68秒 |
| 8手・`int8` | 1.27秒 | 4.40秒 |
| 4手・`f32` | 1.25秒 | 4.76秒 |
| 4手・`int8` | 0.84秒 | 3.03秒 |

20秒ほどの長い文では、4手だと後半に音の乱れが出たので、`--steps 8` をおすすめします。`int8` は `f32` と同じ文を別のテイクで読んだような音声になります。

直す前と後の比べです(i9-14900K・v5-Small-MF)。

| | 直す前 | 直した後 |
|---|---|---|
| AVX-512 のない CPU での計算(音声4.5秒・4手・`f32`・8スレッド) | 143秒(元の汎用の計算) | 3.6秒(AVX2) |
| 約21秒の長い文・8手・`f32` | 11.8秒 | 6.7秒 |
| 同じ文・8手・`int8` | 11.3秒 | 4.7秒 |
| メモリの山(`f32`) | 4.0 GiB | 3.1 GiB |
| 窓のないプロセスから動かしたとき | 1.5〜2倍遅い | 窓のあるときと同じ |

2行目からは、AVX2 の計算を足したあとの版と比べています。長い文の2行は、音への戻し(codec)と DiT のメモリの使い方を直したことによるものです。

---


<p align="center">
  <a href="https://github.com/nyosegawa/irodori-cpu/actions/workflows/build.yml"><img src="https://img.shields.io/github/actions/workflow/status/nyosegawa/irodori-cpu/build.yml?branch=main&style=flat-square&label=CI" alt="CI"></a>
  <a href="https://github.com/nyosegawa/irodori-cpu/releases/latest"><img src="https://img.shields.io/github/v/release/nyosegawa/irodori-cpu?style=flat-square" alt="最新のリリース"></a>
  <img src="https://img.shields.io/badge/Linux-x64%20%C2%B7%20CPU-lightgrey?style=flat-square" alt="Linux x64 の CPU">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-Apache--2.0-green?style=flat-square" alt="Apache License 2.0"></a>
</p>

irodori-cpu は、日本語の音声合成モデル [Irodori-TTS](https://github.com/Aratako/Irodori-TTS) の v5-Small と v5-Small-MF を GPU のないコンピュータで動かします。参照音声の声で読み上げるほか、声や話し方を言葉で指定することもできます。

- **CPU だけで速く動きます。** 4 vCPU の AMD EPYC では、v5-Small-MF が1秒で2.2秒分の音声を作ります。speech.cpp を CPU で動かした場合の5.8倍です。`--precision int8` にすると4.0秒分になります。
- **バイナリ1つで動きます。** Python も CUDA も要りません。モデルは最初に使うときに自動で取得します。
- **speech.cpp の worker と同じ形式で使えます。** `speech worker` と同じ JSON Lines でやりとりし、voice file も共通です。
- **公式の実装と照合しています。** テキストの正規化から音声まで、各段階の出力を公式の実装と比べています。

前の音声の続きを話す機能には対応していません。ストリーミングもしません。irodori-cpu は1回のリクエストで60秒までの音声を作ります。長い文章は、skill の `read-aloud.py` が1文ずつ読んで1つのファイルにまとめます。

> エージェントへ:このリポジトリを渡されて、読み上げや声づくりを頼まれたら、[skills/irodori-cpu/SKILL.md](skills/irodori-cpu/SKILL.md) を読んで、その手順に従ってください。

## インストール

x86-64 の Linux(glibc 2.34 以降)で次のコマンドを実行します。

```sh
curl -fsSL https://raw.githubusercontent.com/nyosegawa/irodori-cpu/main/install.sh | sh
```

`~/.local/bin/irodori-cpu` から使えるようになります。もう一度実行すると最新の版に更新します。CPU に合わせて AVX-512 か AVX2(FMA、F16C が必要)を使います。どちらも使えない場合は低速な汎用の実装で動きます。

ソースからビルドするには、CMake と C++17 のコンパイラを用意して `cmake -B build && cmake --build build -j` を実行します。

Windows x64 では、Visual Studio 2022 の C++ ビルドツールと CMake を使います。PowerShell で次の2行を実行すると、`build-win\Release\irodori-cpu.exe` ができます。Windows では `update` は使えないので、更新するときもビルドします。

```powershell
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64
cmake --build build-win --config Release
```

## クイックスタート

```sh
# モデルを取得する(約1.7 GB。say などに名前を渡したときも、なければ取得する)
irodori-cpu pull irodori-tts-v5-mf

# 参照音声から voice file を作る
irodori-cpu voice me.wav me.voice.gguf

# その声で読み上げる。[笑い] は v5 のタグ
irodori-cpu say irodori-tts-v5-mf --voice me.voice.gguf --text "[笑い]明日の東京は晴れです。" -o out.wav

# 声と話し方を言葉で指定する(v5-Small だけ)
irodori-cpu say irodori-tts-v5 --voice none --voice-caption "落ち着いた低い男性の声" \
  --instructions "ゆっくり話す" --text "明日の東京は晴れです。" -o out.wav
```

プログラムから使うときは `irodori-cpu worker` を起動します。やりとりの形式は [docs/worker.md](docs/worker.md) にあります。

コンテナのように CPU の使える量が制限されている環境では、`--threads` を論理 CPU の数より少なくすると速くなります。

## Muse で使う

Muse のエージェントに、このリポジトリの URL とやりたいことを伝えます。

```text
https://github.com/nyosegawa/irodori-cpu で「今日はいい天気ですね。」と読み上げて。
```

エージェントが irodori-cpu を入れて読み上げ、音声のファイルを渡します。作った音声と声は `/home/hatch/irodori/` に残るので、VM が入れ替わっても消えません。2回目からも同じように頼みます。

ほかにも次のように頼めます。

- **自分の声で読ませる。** 1人が話している数秒から数十秒の録音を、WAVE ファイルで添付します。「https://github.com/nyosegawa/irodori-cpu で、この録音の声を『わたしの声』として登録して」と頼み、そのあと「https://github.com/nyosegawa/irodori-cpu で、『わたしの声』で読み上げて」と頼みます。
- **声を言葉で作る。** 「https://github.com/nyosegawa/irodori-cpu で、落ち着いた低い男性の声を作って」と頼みます。エージェントが候補を5つ作るので、聴いて1つ選びます。候補づくりには数分かかります。
- **長い文章を読ませる。** テキストを添付して「https://github.com/nyosegawa/irodori-cpu で、この文章を読み上げて」と頼みます。

本人の同意なく、ほかの人の声をまねることはできません。

Muse の VM は 4 vCPU ですが、使える CPU は1.5個分ほどです。AMD EPYC 9D25 の VM で短い文を読ませると、1秒あたり約1.3秒分の音声を作りました(v5-Small-MF、int8、2スレッド)。VM によっては CPU が違い、2倍ほど遅くなることがあります。

## モデル

| 名前 | 元のモデル | 既定のステップ数 | 参照音声 | `none`(声を任せる) | voice caption | 話し方の指示 | タグ | ファイル(q8_0 / f16) |
|---|---|---|---|---|---|---|---|---|
| `irodori-tts-v5-mf` | [Aratako/Irodori-TTS-v5-Small-MF](https://huggingface.co/Aratako/Irodori-TTS-v5-Small-MF) | 4 | ✓ | ✓ | なし | ✓ | ✓ | 1.65 / 2.73 GB |
| `irodori-tts-v5` | [Aratako/Irodori-TTS-v5-Small](https://huggingface.co/Aratako/Irodori-TTS-v5-Small) | 40(guidance あり) | ✓ | ✓ | ✓ | ✓ | ✓ | 1.66 / 2.75 GB |

- 速さを優先するなら v5-Small-MF を使います。voice caption を使うときや、ステップ数と guidance を調整したいときは v5-Small を使います。
- 名前だけを渡すと Q8_0 のファイルを使います。`irodori-tts-v5-mf:f16` のように `:f16` を付けると F16 のファイルを使います。
- モデルのファイルは speech.cpp と同じフォルダに置くので、speech.cpp と共有できます。
- v5-Small-MF は voice caption に対応していません。言葉で指定した声を MF で使うには、v5-Small で作った音声から voice file を作ります。

## コマンド

| コマンド | すること |
|---|---|
| `irodori-cpu say MODEL --text TEXT -o OUT.wav` | テキストを読み上げて WAVE ファイルに書く |
| `irodori-cpu worker MODEL` | 標準入力の JSON Lines に答える(speech.cpp の `speech worker` と同じ形式) |
| `irodori-cpu voice REF.wav... OUT.voice.gguf` | 参照音声から voice file を作る |
| `irodori-cpu pull NAME[:TYPE]...` | モデルを取得して、そのパスを表示する |
| `irodori-cpu update [--check]` | 最新の版に更新する。`--check` では新しい版があるかだけを表示する |

`say` と `worker` は speech.cpp と同じ名前のオプションを受け付けます(`--steps` や `--seed`、`--speed` など)。一覧は [docs/options.md](docs/options.md) にあります。

## 精度と速度

`--precision` で、DiT と codec の行列積の精度を選べます。既定の `f32` がいちばん公式の実装に近い音声を出します。`bf16` と `int8` では、同じ文を別のテイクで読んだような音声になります。速度は CPU によって変わります。

GCP の c4d-highcpu-4(AMD EPYC 9B45、4 vCPU)で20文(約150秒分)を読ませて測りました(2026年12月11日)。数字は1秒あたりに作れる音声の秒数(RTFx)です。

| | `f32` | `bf16` | `int8` |
|---|---|---|---|
| v5-Small-MF、4ステップ、4スレッド | 2.18 | 3.02 | 4.03 |
| v5-Small、40ステップ、4スレッド | 0.340 | 0.543 | 0.750 |
| v5-Small、16ステップ、4スレッド | 0.728 | 1.124 | 1.549 |
| v5-Small-MF、CPU を1.5個分に制限、2スレッド | 1.68 | 2.46 | 3.25 |
| CER(qwen3-asr-1.7b で聞き取り)、MF / v5-Small | 1.74% / 1.00% | 1.82% / 1.08% | 1.16% / 0.91% |
| ピークメモリ、MF | 3.1 GiB | 3.0 GiB | 2.4 GiB |

同じ CPU で speech.cpp の worker を動かすと、v5-Small-MF は0.374、v5-Small の40ステップは0.094でした。`bf16` と `int8` にはそれぞれ AVX512_BF16 と AVX512_VNNI を使いました。AVX2 での計算方法は [docs/options.md](docs/options.md) にあります。照合の結果は [docs/accuracy.md](docs/accuracy.md) にあります。

## ドキュメント

- [docs/options.md](docs/options.md):コマンドとリクエストのオプション、精度の選び方
- [docs/worker.md](docs/worker.md):worker のプロトコル
- [docs/accuracy.md](docs/accuracy.md):公式の実装との照合と、速度の測り方
- [AGENTS.md](AGENTS.md):開発者向けの設計と測定の記録(英語)

## ライセンス

irodori-cpu のコードは Apache License 2.0 です([LICENSE](LICENSE))。

モデルのファイルは、[speech.cpp](https://github.com/nyosegawa/speech.cpp) が変換して Hugging Face に置いたものです。中身は Aratako の [Irodori-TTS v5-Small](https://huggingface.co/Aratako/Irodori-TTS-v5-Small) か [v5-Small-MF](https://huggingface.co/Aratako/Irodori-TTS-v5-Small-MF) と、codec の [Semantic-DACVAE-Japanese-32dim](https://huggingface.co/Aratako/Semantic-DACVAE-Japanese-32dim) と、テキストのエンコーダです。どれも MIT License です。

Irodori-TTS には倫理上の制限があります。本人の同意なく声をまねることと、人をだます音声を作ることは禁じられています。使う前にモデルカードを読んでください。
