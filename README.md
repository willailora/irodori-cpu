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

## このフォークについて（Windows 版）

これは [nyosegawa/irodori-cpu](https://github.com/nyosegawa/irodori-cpu) を Windows で動かすためのフォークです。公式のものではなく、元のリポジトリとは関係ありません。Windows 版についての問い合わせは、元のリポジトリではなく、このリポジトリへお願いします。

- **Windows(MSVC)でそのまま動きます。** WSL は要りません。
- **AVX-512 のない CPU でも AVX2・FMA・F16C を使えます。** `int8` では AVX-VNNI があれば使い、なければ AVX2 の整数演算を使います。
- **元の0.2.0を取り込みました。** AVX2 のカーネルは元のリポジトリのものに替え、`int8` の積だけ、MSVC でも和をレジスタに置くように書き直しています。codec で離散フーリエ変換を使うチャンネル数と、最後の部分を分ける区間の長さは、i9-14900K で測って Windows 版だけ変えました([docs/options.md](docs/options.md) の「精度」)。同じ乱数の種でも、以前の Windows 版や Linux のビルドとは別のテイクになります。
- **`serve` と `update` は Windows では使えません。** `serve` は POSIX のソケットで書かれているためです。`worker` と `say` を使ってください。
- **窓のないプロセスからの実行にも対応しています。** Windows 11 の効率モード(EcoQoS)で速度が落ちることがあるため、`worker`・`say`・`voice` はそれを外します。
- **確かめたのは i9-14900K(Windows 11)の1台だけです。** ほかの AVX2 の CPU でも動くはずですが、確かめていません。Linux のビルドと、AVX-512 のある CPU での動きも、このフォークでは確かめていません。

### 使い方

[Releases](https://github.com/willailora/irodori-cpu/releases) の `irodori-cpu-windows-x64-*.zip` を展開して、`irodori-cpu.exe` を使います。Visual C++ の再頒布パッケージは要りません。使い方は下の[クイックスタート](#クイックスタート)と同じです(Windows では `update` と `serve` は使えません)。モデルは `%LOCALAPPDATA%\speech.cpp\models` に取得します(Windows 10 以降に入っている curl を使います)。

自分でビルドするときは、Visual Studio 2022 の C++ ビルドツールと CMake で次の2行を実行します。

```powershell
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build-win --config Release
```

### 蒸留したデコーダーで 24 kHz の WAV を作る

MF 版と v5-Small でも、モデルのファイルを変えずに DeNA が蒸留した4種類のデコーダーを使えます。24 kHz 版を選ぶと `say` は 24 kHz の WAV を出力します。12 kHz より上の音は出ません。

デコーダーは DeNA の配布物です。ライセンスは[配布元](https://huggingface.co/dena-ai/Semantic-DACVAE-Japanese-32dim-Distilled-Decoder)を見てください。配布元から4種類のフォルダーをまとめて取得し、次のように小さな GGUF ファイルにまとめます。

```powershell
python -m pip install numpy safetensors
python tools/convert-codec-decoders.py <取得したフォルダー> decoders.gguf
```

`say` に `--codec-decoders decoders.gguf` を足し、`--codec-decoder w384-24k` のように表の名前で選びます。

合成にかかった時間を i9-14900K（32 スレッド、MF 版 Q8_0、8 手、`int8`）で測りました。温まった `worker` で5種類を順に切り替えて3回ずつ測った中央値です。

| デコーダー | 長文（音声 20.7 秒） | 短文（音声 3.8 秒） |
|---|---:|---:|
| `original` | 2.49 秒 | 0.68 秒 |
| `w768-48k` | 1.91 秒 | 0.58 秒 |
| `w384-48k` | 1.79 秒 | 0.55 秒 |
| `w768-24k` | 1.83 秒 | 0.57 秒 |
| `w384-24k` | 1.72 秒 | 0.50 秒 |

### i9-14900K での速さ

2026年12月15日に Core i9-14900K で、前のリリース `v0.1.1-win.1`(d1805b9)と、元の0.1.7を取り込んだ `v0.1.7-win.1` を比べました。v5-Small-MF の Q8_0 と voice file を使い、乱数の種を1、スレッド数を32にしました。短い文と長い文を worker にそれぞれ2回ずつ読ませ、2回目の時間を測りました。新旧を交互に3回ずつ測った中央値です。モデルの読み込みと WAV の保存は含みません。

| 文 | 手数 | 精度 | 0.1.1-win.1 | 0.1.7-win.1 | 速さ | 0.1.7-win.1 の RTFx |
|---|---:|---|---:|---:|---:|---:|
| 長文(音声20.68秒) | 8 | `int8` | 5.045秒 | 2.755秒 | 1.83倍 | 7.505 |
| 短文(音声3.84秒) | 8 | `int8` | 1.464秒 | 0.768秒 | 1.91倍 | 4.999 |
| 長文(音声20.68秒) | 8 | `f32` | 6.667秒 | 5.403秒 | 1.23倍 | 3.828 |
| 短文(音声3.84秒) | 8 | `f32` | 1.926秒 | 1.282秒 | 1.50倍 | 2.996 |
| 長文(音声20.68秒) | 4 | `int8` | 3.317秒 | 1.938秒 | 1.71倍 | 10.672 |
| 短文(音声3.84秒) | 4 | `int8` | 0.975秒 | 0.514秒 | 1.90倍 | 7.468 |

長文を8手で読んだときの作業セットの最大値は、`int8` で 2.67 GiB から 1.42 GiB に、`f32` で 3.08 GiB から 1.95 GiB になりました。RTFx は1秒で作れる音声の秒数です。比べた版と測定結果は [AGENTS.md](AGENTS.md) にあります。

長文には `--steps 8` をおすすめします。以前の試聴では、20秒ほどの文を4手で読ませると、後半に音の乱れが出ました。

#### 0.2.0 を取り込んだ版

2026年12月17日に同じ Core i9-14900K で、`v0.1.7-win.1` と、元の0.2.0を取り込んだ版を比べました。条件と測り方は上の表と同じで、8手の `int8` だけを測りました。時間はその日のほかの負荷で変わるので、上の表の数字とは直接比べられません。

| 文 | 0.1.7-win.1 | 0.2.0 | 速さ | 0.2.0 の RTFx | 最初の音が出るまで |
|---|---:|---:|---:|---:|---:|
| 長文(音声20.68秒) | 2.470秒 | 2.352秒 | 1.05倍 | 8.792 | 2.450秒 → 1.891秒 |
| 短文(音声3.84秒) | 0.703秒 | 0.653秒 | 1.08倍 | 5.880 | 0.700秒 → 0.606秒 |

作業セットの最大値は、長文で 1.41 GiB から 1.10 GiB に、短文で 1.35 GiB から 0.93 GiB になりました。`voice` で42.6秒の録音から voice file を作る時間は、10.7秒から3.0秒になりました。0.2.0の worker は、文全体ができる前に、できたところから音声を送ります。

#### Windows の変更の前と後

「変更前」と「変更後」は2026年12月12日の測定です。右端には12月15日の結果を載せました。同じ条件での新旧の比較には上の表を使ってください。

| 測ったもの | 変更前 | 変更後(0.1.1-win.1) | 0.1.7-win.1 |
|---|---|---|---|
| 音声4.52秒・4手・`f32`・8スレッド | 143秒(汎用) | 3.6秒(AVX2) | 未測定 |
| 長文・8手・`f32` | 11.8秒 | 6.7秒 | 5.403秒 |
| 長文・8手・`int8` | 11.3秒 | 4.7秒 | 2.755秒 |
| メモリの山(`f32`) | 4.0 GiB | 3.1 GiB | 1.95 GiB |
| 窓のないプロセスから動かしたとき | 1.5〜2倍遅い | 窓のあるときと同じ | 効率モードを外す処理を継続 |

---


<p align="center">
  <a href="https://github.com/nyosegawa/irodori-cpu/actions/workflows/build.yml"><img src="https://img.shields.io/github/actions/workflow/status/nyosegawa/irodori-cpu/build.yml?branch=main&style=flat-square&label=CI" alt="CI"></a>
  <a href="https://github.com/nyosegawa/irodori-cpu/releases/latest"><img src="https://img.shields.io/github/v/release/nyosegawa/irodori-cpu?style=flat-square" alt="最新のリリース"></a>
  <img src="https://img.shields.io/badge/CPU-Linux%20x64%20%C2%B7%20arm64%20%C2%B7%20macOS-lightgrey?style=flat-square" alt="Linux の x64 と arm64、macOS の CPU">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-Apache--2.0-green?style=flat-square" alt="Apache License 2.0"></a>
</p>

irodori-cpu は、日本語の音声合成モデル [Irodori-TTS](https://github.com/Aratako/Irodori-TTS) の v5-Small と v5-Small-MF、DeNA が v5-Small を蒸留した PDD 版の2つを、GPU のないコンピュータで動かすプログラムです。録音した人の声で読み上げることも、声や話し方を言葉で指定することもできます。

- **CPU だけで速く動きます。** 4 vCPU の AMD EPYC では、v5-Small-MF が1秒で12秒分の音声を作ります。精度を `f32` にしても3.7秒分で、speech.cpp を CPU で動かすより約9.8倍速く動きます。
- **バイナリ1つで動きます。** Python も CUDA も要りません。モデルは初めて使うときに取得します。
- **speech.cpp の worker の代わりに使えます。** `speech worker` と同じ JSON Lines でやりとりし、モデルのファイルと voice file も共通です。
- **公式の実装と照合しています。** テキストの正規化から音声まで、各段階の出力を公式の実装と比べています。

1回のリクエストで作れる音声は60秒までです。それより長い文章は、文に分けて読み、0.3秒の間を空けてつなぎます。前の音声とその言葉を渡すと、同じ声と話し方で続きを話します([worker](docs/worker.md#前の音声の続きを話す)、[serve](docs/serve.md#前の音声の続きを話す))。

> エージェントへ:このリポジトリを渡されて、読み上げや声づくりを頼まれたら、[skills/irodori-cpu/SKILL.md](skills/irodori-cpu/SKILL.md) を読んで、その手順に従ってください。

## インストール

x86-64 か arm64 の Linux(glibc 2.34 以降)か、Apple シリコンの Mac(macOS 11 以降)で次のコマンドを実行すると、`~/.local/bin/irodori-cpu` に入ります。Linux の arm64 と Mac には 0.2.0 から対応します。

```sh
curl -fsSL https://raw.githubusercontent.com/nyosegawa/irodori-cpu/main/install.sh | sh
```

新しい版が出たら `irodori-cpu update` で更新します。リリースには署名が付いていて、`update` は署名を確かめてから入れ替えます。署名が合わなければ、何も変えずに止まります。install.sh も、ssh-keygen があれば同じ署名を確かめます。鍵の指紋は `SHA256:mfIC586dgdUuOLNQMfOnF/NOy8XO02q46goF0rZiaec` と `SHA256:PrBMLwe/C4OGxpxhO4sX1BF+S9xDHpIAVZ/Al79tFgI` です。0.1.3 以前を使っている場合は、一度 `update` すると、その次の更新から署名が確かめられるようになります。

ARM の CPU では、それぞれの CPU の命令に合わせたカーネルで動きます。いちばん速いのは SME2 のある Apple M4 以降です。x86 で AVX-512 のない CPU でも、AVX2 があればそのためのカーネルで動きます。Zen 3 の2コアでは、v5-Small-MF が `int8` で1秒あたり約2秒分の音声を作りました。AVX2 もない CPU でも動きますが、10倍ほど遅くなります。ソースからビルドするには、CMake と C++17 のコンパイラを用意して `cmake -B build && cmake --build build -j` を実行します。

Windows x64 では、Visual Studio 2022 の C++ ビルドツールと CMake を使います。PowerShell で次の2行を実行すると、`build-win\Release\irodori-cpu.exe` ができます。Windows では `update` と `serve` は使えないので、更新するときもビルドします。

```powershell
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build-win --config Release
```

## クイックスタート

```sh
# モデルを取得する(約1.7 GB。say などにモデルの名前を渡したときも、なければ取得する)
irodori-cpu pull irodori-tts-v5-mf

# 参照音声から voice file を作る
irodori-cpu voice me.wav me.voice.gguf

# その声で読み上げる。[笑い] は v5 のタグ
irodori-cpu say irodori-tts-v5-mf --voice me.voice.gguf --text "[笑い]明日の東京は晴れです。" -o out.wav

# 声と話し方を言葉で指定する(v5-Small と PDD 版)
irodori-cpu say irodori-tts-v5 --voice none --voice-caption "落ち着いた低い男性の声" \
  --instructions "ゆっくり話す" --text "明日の東京は晴れです。" -o out.wav

# OpenAI の音声合成 API として http://127.0.0.1:8080/v1 で待ち受ける
irodori-cpu serve irodori-tts-v5-mf
```

OpenAI のクライアントから使う方法は [docs/serve.md](docs/serve.md) にあります。speech.cpp の worker と同じ形式でやりとりするときは `irodori-cpu worker` を起動します([docs/worker.md](docs/worker.md))。

スレッドは、既定では物理コアの数だけ使います。cgroup で CPU の使える量が制限されていれば、その量に合わせます。Muse のように制限が外から見えない環境では、`--threads` で減らすと速くなります。

## Muse で使う

Muse のエージェントに、このリポジトリの URL とやりたいことを伝えます。

```text
https://github.com/nyosegawa/irodori-cpu で「今日はいい天気ですね。」と読み上げて。
```

エージェントが irodori-cpu を入れて読み上げ、音声のファイルを渡します。作った音声と声は `/home/hatch/irodori/` に保存されるので、VM が入れ替わっても消えません。

ほかにも次のように頼めます。どの頼み方でも、最初にこのリポジトリの URL を書きます。

- **自分の声で読ませる。** 1人が話している数秒から数十秒の録音を WAVE ファイルで添付し、「この録音の声を『わたしの声』として登録して」と頼みます。そのあとは「『わたしの声』で読み上げて」と頼みます。
- **声を言葉で作る。** 「落ち着いた低い男性の声を作って」と頼むと、エージェントが候補を5つ作ります。聴き比べて1つ選びます。候補づくりには数分かかります。
- **長い文章を読ませる。** テキストを添付して「この文章を読み上げて」と頼みます。

本人の同意なく、ほかの人の声をまねてはいけません。

Muse の VM は 4 vCPU ですが、使える CPU は1.5個分ほどです。AMD EPYC 9D25 の VM で20文(約140秒分)を読ませると、1秒あたり約3.4秒分の音声を作りました(0.1.8、v5-Small-MF、`int8`、2スレッド)。CPU の違う VM に当たると、2倍ほど遅くなることがあります。

## モデル

| 名前 | 元のモデル | 既定のステップ数 | voice caption | ファイル(q8_0 / f16) |
|---|---|---|---|---|
| `irodori-tts-v5-mf` | [Aratako/Irodori-TTS-v5-Small-MF](https://huggingface.co/Aratako/Irodori-TTS-v5-Small-MF) | 4 | 使えない | 1.65 / 2.73 GB |
| `irodori-tts-v5` | [Aratako/Irodori-TTS-v5-Small](https://huggingface.co/Aratako/Irodori-TTS-v5-Small) | 40(guidance あり) | 使える | 1.66 / 2.75 GB |
| `irodori-tts-v5-pdd4` | [dena-ai/Irodori-TTS-v5-Small-PDD-4step](https://huggingface.co/dena-ai/Irodori-TTS-v5-Small-PDD-4step) | 4(変えられない) | 使える | 1.76 / 2.85 GB |
| `irodori-tts-v5-pdd2` | [dena-ai/Irodori-TTS-v5-Small-PDD-2step](https://huggingface.co/dena-ai/Irodori-TTS-v5-Small-PDD-2step) | 2(変えられない) | 使える | 1.76 / 2.85 GB |

どのモデルも、参照音声の声、声をモデルに任せる `--voice none`、話し方の指示(`--instructions`)、v5 のタグに対応しています。PDD の2つは、DeNA が v5-Small を4ステップと2ステップで動くように蒸留したモデルです。

- ふだんは速い v5-Small-MF を使います。voice caption で声を作るときや、ステップ数と guidance を調整したいときは v5-Small を使います。
- PDD4 の速さは MF と変わりません。速さのためではなく、長い文章の続きを話させたときの正確さと、voice caption のために入れています。speech.cpp で30文の段落を、前の音声の続きとして少しずつ話させたときの聞き取りの誤り(CER)は、PDD4 が5.61%、MF が6.89%でした。
- PDD2 は MF の約1.3倍の速さで動きます。ただ、自然さが少し落ち、長い音声の続きを話させると言葉が崩れます(同じ段落で CER 19.9%)。短い文を早く作りたいときに使います。
- PDD のファイルには、codec の decoder を小さく蒸留したものが2つ入っています。`--codec-decoder w768-48k` か `w384-48k` を付けると、潜在を音声に戻す計算が速くなります。`w768-48k` は元の decoder と同じように聞こえ、`w384-48k` は少し自然さが落ちます。
- v5-Small や PDD で作った声を MF で使うには、その声で読ませた音声から voice file を作ります。
- 名前だけを渡すと Q8_0 のファイルを使います。`irodori-tts-v5-mf:f16` のように `:f16` を付けると F16 のファイルを使います。
- モデルのファイルは speech.cpp と同じフォルダに置くので、speech.cpp と共有できます。

## コマンド

| コマンド | すること |
|---|---|
| `irodori-cpu say MODEL --text TEXT -o OUT.wav` | テキストを読み上げて WAVE ファイルに書く |
| `irodori-cpu worker MODEL` | 標準入力の JSON Lines に答える(speech.cpp の `speech worker` と同じ形式) |
| `irodori-cpu serve MODEL [MODEL]` | OpenAI の音声合成 API(`/v1/audio/speech`)を HTTP で受け付ける |
| `irodori-cpu voice REF.wav... OUT.voice.gguf` | 参照音声から voice file を作る |
| `irodori-cpu options MODEL [--json]` | モデルが受け付けるオプションの名前、型、範囲、既定値を表示する |
| `irodori-cpu pull NAME[:TYPE]...` | モデルを取得して、そのパスを表示する |
| `irodori-cpu update [--check]` | 署名を確かめて最新の版に更新する。`--check` では新しい版があるかだけを表示する |

`say` と `worker` は、speech.cpp と同じ名前のオプション(`--steps`、`--seed`、`--speed` など)を受け付けます。一覧は [docs/options.md](docs/options.md) にあります。

## 精度と速度

`--precision` で、DiT と codec の行列積の精度を選べます。既定の `int8` がいちばん速く、メモリーも少なく済みます。`f32` は、公式の実装にいちばん近い音声を出します。`int8` と `bf16` の音声は、`f32` と比べると同じ文を別のテイクで読んだように聞こえますが、聞き取りやすさは変わりません。x86 では、どの精度も AVX-512F/BW/VL か AVX2 があれば動きます。AVX512_VNNI がある CPU では `int8` が数倍速くなり、AMX がある Linux の Xeon では `int8` と `bf16` の積を AMX で計算します。AVX2 の CPU では、`int8` は `f32` の1.3倍ほどの速さで、`bf16` は `f32` より速くなりません。ARM の CPU では、dotprod か i8mm があると `int8` が速くなります。

GCP の c4d-highcpu-4(AMD EPYC 9B45、4 vCPU)で20文(約150秒分)を読ませた結果です(2026年12月17日)。速さは、1秒あたりに作れる音声の秒数(RTFx)で表しています。

| | `f32` | `bf16` | `int8` |
|---|---|---|---|
| v5-Small-MF、4ステップ、4スレッド | 3.65 | 6.68 | 11.9 |
| v5-Small、40ステップ、4スレッド | 0.412 | 0.756 | 1.35 |
| v5-Small、16ステップ、4スレッド | 0.941 | 1.72 | 3.08 |
| v5-Small-MF、CPU を1.5個分に制限、2スレッド | 2.71 | 4.85 | 8.43 |
| CER(qwen3-asr-1.7b で聞き取り)、MF / v5-Small | 1.74% / 1.00% | 1.91% / 1.00% | 1.16% / 0.91% |
| ピークメモリ、MF | 1.7 GiB | 1.6 GiB | 0.9 GiB |

PDD の2つと蒸留した decoder も、同じ VM で `int8` にして測りました。v5-Small-MF の値は、上の表の `int8` の列です。

| `int8` | 4スレッド | CPU を1.5個分に制限、2スレッド | CER |
|---|---|---|---|
| PDD4 | 11.9 | 8.44 | 1.91% |
| PDD4、`--codec-decoder w768-48k` | 17.8 | 12.9 | 2.07% |
| PDD4、`--codec-decoder w384-48k` | 20.8 | 15.1 | 1.99% |
| PDD2 | 15.2 | 10.7 | 1.41% |

同じ CPU で speech.cpp の worker を動かすと、v5-Small-MF は0.374、v5-Small の40ステップは0.094でした。`bf16` と `int8` にはそれぞれ AVX512_BF16 と AVX512_VNNI を使いました。AVX2 での計算方法は [docs/options.md](docs/options.md) にあります。照合の結果は [docs/accuracy.md](docs/accuracy.md) にあります。

## ドキュメント

- [docs/options.md](docs/options.md):コマンドとリクエストのオプション、精度の選び方
- [docs/worker.md](docs/worker.md):worker のプロトコル
- [docs/serve.md](docs/serve.md):OpenAI の音声合成 API として使う方法
- [docs/accuracy.md](docs/accuracy.md):公式の実装との照合と、速度の測り方
- [AGENTS.md](AGENTS.md):開発者向けの設計と測定の記録(英語)

## ライセンス

irodori-cpu のコードは Apache License 2.0 です([LICENSE](LICENSE))。

モデルのファイルは、[speech.cpp](https://github.com/nyosegawa/speech.cpp) が変換して Hugging Face に置いたものです。中身は Aratako の [Irodori-TTS v5-Small](https://huggingface.co/Aratako/Irodori-TTS-v5-Small) か [v5-Small-MF](https://huggingface.co/Aratako/Irodori-TTS-v5-Small-MF) か、DeNA の [PDD 4ステップ版](https://huggingface.co/dena-ai/Irodori-TTS-v5-Small-PDD-4step) か [2ステップ版](https://huggingface.co/dena-ai/Irodori-TTS-v5-Small-PDD-2step)と、codec の [Semantic-DACVAE-Japanese-32dim](https://huggingface.co/Aratako/Semantic-DACVAE-Japanese-32dim) と、テキストのエンコーダです。PDD のファイルには、DeNA が蒸留した codec の [decoder](https://huggingface.co/dena-ai/Semantic-DACVAE-Japanese-32dim-Distilled-Decoder) も入っています。どれも MIT License です。

Irodori-TTS には倫理上の制限があります。本人の同意なく声をまねることと、人をだます音声を作ることは禁じられています。使う前にモデルカードを読んでください。
