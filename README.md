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
- **0.1.7の DiT と codec の改良を取り込みました。** 入力の変換を複数の層で共有し、音声に戻す最後の部分を短い区間に分けて計算します。`int8` は行ごとに丸めるため、同じ乱数の種でも以前の Windows 版とは読み方が変わることがあります。
- **窓のないプロセスからの実行にも対応しています。** Windows 11 の効率モード(EcoQoS)で速度が落ちることがあるため、`worker`・`say`・`voice` はそれを外します。
- **確かめたのは i9-14900K(Windows 11)の1台だけです。** ほかの AVX2 の CPU でも動くはずですが、確かめていません。Linux のビルドと、AVX-512 のある CPU での動きも、このフォークでは確かめていません。

### 使い方

[Releases](https://github.com/willailora/irodori-cpu/releases) の `irodori-cpu-windows-x64-*.zip` を展開して、`irodori-cpu.exe` を使います。Visual C++ の再頒布パッケージは要りません。使い方は下の[クイックスタート](#クイックスタート)と同じです(Windows では `update` は使えません)。モデルは `%LOCALAPPDATA%\speech.cpp\models` に取得します(Windows 10 以降に入っている curl を使います)。

自分でビルドするときは、Visual Studio 2022 の C++ ビルドツールと CMake で次の2行を実行します。

```powershell
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build-win --config Release
```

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
  <img src="https://img.shields.io/badge/Linux-x64%20%C2%B7%20CPU-lightgrey?style=flat-square" alt="Linux x64 の CPU">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-Apache--2.0-green?style=flat-square" alt="Apache License 2.0"></a>
</p>

irodori-cpu は、日本語の音声合成モデル [Irodori-TTS](https://github.com/Aratako/Irodori-TTS) の v5-Small と v5-Small-MF を、GPU のないコンピュータで動かすプログラムです。録音した人の声で読み上げることも、声や話し方を言葉で指定することもできます。

- **CPU だけで速く動きます。** 4 vCPU の AMD EPYC では、v5-Small-MF が1秒で2.9秒分の音声を作ります。speech.cpp を CPU で動かすより約8倍速く、`--precision int8` では9.3秒分になります。
- **バイナリ1つで動きます。** Python も CUDA も要りません。モデルは初めて使うときに取得します。
- **speech.cpp の worker の代わりに使えます。** `speech worker` と同じ JSON Lines でやりとりし、モデルのファイルと voice file も共通です。
- **公式の実装と照合しています。** テキストの正規化から音声まで、各段階の出力を公式の実装と比べています。

1回のリクエストで作れる音声は60秒までです。長い文章は、skill の `read-aloud.py` が1文ずつ読んで1つのファイルにまとめます。前の音声の続きを話す機能とストリーミングには対応していません。

> エージェントへ:このリポジトリを渡されて、読み上げや声づくりを頼まれたら、[skills/irodori-cpu/SKILL.md](skills/irodori-cpu/SKILL.md) を読んで、その手順に従ってください。

## インストール

x86-64 の Linux(glibc 2.34 以降)で次のコマンドを実行すると、`~/.local/bin/irodori-cpu` に入ります。

```sh
curl -fsSL https://raw.githubusercontent.com/nyosegawa/irodori-cpu/main/install.sh | sh
```

新しい版が出たら `irodori-cpu update` で更新します。リリースには署名が付いていて、`update` は署名を確かめてから入れ替えます。署名が合わなければ、何も変えずに止まります。install.sh も、ssh-keygen があれば同じ署名を確かめます。鍵の指紋は `SHA256:mfIC586dgdUuOLNQMfOnF/NOy8XO02q46goF0rZiaec` と `SHA256:PrBMLwe/C4OGxpxhO4sX1BF+S9xDHpIAVZ/Al79tFgI` です。0.1.3 以前を使っている場合は、一度 `update` すると、その次の更新から署名が確かめられるようになります。

Linux では AVX-512 のない CPU で低速な汎用の実装を使います。ソースからビルドするには、CMake と C++17 のコンパイラを用意して `cmake -B build && cmake --build build -j` を実行します。

Windows x64 では、Visual Studio 2022 の C++ ビルドツールと CMake を使います。PowerShell で次の2行を実行すると、`build-win\Release\irodori-cpu.exe` ができます。Windows では `update` は使えないので、更新するときもビルドします。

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

エージェントが irodori-cpu を入れて読み上げ、音声のファイルを渡します。作った音声と声は `/home/hatch/irodori/` に保存されるので、VM が入れ替わっても消えません。

ほかにも次のように頼めます。どの頼み方でも、最初にこのリポジトリの URL を書きます。

- **自分の声で読ませる。** 1人が話している数秒から数十秒の録音を WAVE ファイルで添付し、「この録音の声を『わたしの声』として登録して」と頼みます。そのあとは「『わたしの声』で読み上げて」と頼みます。
- **声を言葉で作る。** 「落ち着いた低い男性の声を作って」と頼むと、エージェントが候補を5つ作ります。聴き比べて1つ選びます。候補づくりには数分かかります。
- **長い文章を読ませる。** テキストを添付して「この文章を読み上げて」と頼みます。

本人の同意なく、ほかの人の声をまねてはいけません。

Muse の VM は 4 vCPU ですが、使える CPU は1.5個分ほどです。AMD EPYC 9D25 の VM で20文(約150秒分)を読ませると、1秒あたり約2.4秒分の音声を作りました(0.1.5、v5-Small-MF、`int8`、2スレッド)。CPU の違う VM に当たると、2倍ほど遅くなることがあります。

## モデル

| 名前 | 元のモデル | 既定のステップ数 | voice caption | ファイル(q8_0 / f16) |
|---|---|---|---|---|
| `irodori-tts-v5-mf` | [Aratako/Irodori-TTS-v5-Small-MF](https://huggingface.co/Aratako/Irodori-TTS-v5-Small-MF) | 4 | 使えない | 1.65 / 2.73 GB |
| `irodori-tts-v5` | [Aratako/Irodori-TTS-v5-Small](https://huggingface.co/Aratako/Irodori-TTS-v5-Small) | 40(guidance あり) | 使える | 1.66 / 2.75 GB |

どちらのモデルも、参照音声の声、声をモデルに任せる `--voice none`、話し方の指示(`--instructions`)、v5 のタグに対応しています。

- ふだんは速い v5-Small-MF を使います。voice caption で声を作るときや、ステップ数と guidance を調整したいときは v5-Small を使います。
- v5-Small で作った声を MF で使うには、その声で読ませた音声から voice file を作ります。
- 名前だけを渡すと Q8_0 のファイルを使います。`irodori-tts-v5-mf:f16` のように `:f16` を付けると F16 のファイルを使います。
- モデルのファイルは speech.cpp と同じフォルダに置くので、speech.cpp と共有できます。

## コマンド

| コマンド | すること |
|---|---|
| `irodori-cpu say MODEL --text TEXT -o OUT.wav` | テキストを読み上げて WAVE ファイルに書く |
| `irodori-cpu worker MODEL` | 標準入力の JSON Lines に答える(speech.cpp の `speech worker` と同じ形式) |
| `irodori-cpu voice REF.wav... OUT.voice.gguf` | 参照音声から voice file を作る |
| `irodori-cpu pull NAME[:TYPE]...` | モデルを取得して、そのパスを表示する |
| `irodori-cpu update [--check]` | 署名を確かめて最新の版に更新する。`--check` では新しい版があるかだけを表示する |

`say` と `worker` は、speech.cpp と同じ名前のオプション(`--steps`、`--seed`、`--speed` など)を受け付けます。一覧は [docs/options.md](docs/options.md) にあります。

## 精度と速度

`--precision` で、DiT と codec の行列積の精度を選べます。既定の `f32` がいちばん公式の実装に近い音声を出します。`bf16` と `int8` では、同じ文を別のテイクで読んだような音声になります。速度は CPU によって変わります。

GCP の c4d-highcpu-4(AMD EPYC 9B45、4 vCPU)で20文(約150秒分)を読ませた結果です(2026年12月15日)。速さは、1秒あたりに作れる音声の秒数(RTFx)で表しています。

| | `f32` | `bf16` | `int8` |
|---|---|---|---|
| v5-Small-MF、4ステップ、4スレッド | 2.86 | 5.32 | 9.34 |
| v5-Small、40ステップ、4スレッド | 0.397 | 0.723 | 1.32 |
| v5-Small、16ステップ、4スレッド | 0.871 | 1.60 | 2.88 |
| v5-Small-MF、CPU を1.5個分に制限、2スレッド | 2.13 | 3.94 | 6.41 |
| CER(qwen3-asr-1.7b で聞き取り)、MF / v5-Small | 1.66% / 1.00% | 1.66% / 1.00% | 1.33% / 1.00% |
| ピークメモリ、MF | 2.0 GiB | 2.0 GiB | 1.4 GiB |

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
