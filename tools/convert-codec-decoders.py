"""Pack DeNA's four decoders into one GGUF file for irodori-cpu.

python -B tools/convert-codec-decoders.py models/decoders decoders.gguf
"""
import argparse
import json
import math
from pathlib import Path
import struct

import numpy as np
from safetensors.numpy import load_file


RATES = {48000: (12, 10, 8, 2), 24000: (12, 10, 4, 2)}
NAMES = [f"w{width}-{sr // 1000}k" for sr in RATES for width in (768, 384)]
ALIGN = 32
U32, STRING, ARRAY = 4, 8, 9


def string(value):
    data = value.encode("utf-8")
    return struct.pack("<Q", len(data)) + data


def field(key, value):
    if isinstance(value, str):
        return string(key) + struct.pack("<I", STRING) + string(value)
    if isinstance(value, int):
        return string(key) + struct.pack("<II", U32, value)
    kind = STRING if isinstance(value[0], str) else U32
    items = b"".join(string(v) if kind == STRING else struct.pack("<I", v) for v in value)
    return string(key) + struct.pack("<IIQ", ARRAY, kind, len(value)) + items


def write_gguf(path, metadata, tensors):
    # GGUF v3 lists the contiguous dimension first. Align each tensor to 32 bytes.
    with path.open("xb") as f:
        f.write(struct.pack("<4sIQQ", b"GGUF", 3, len(tensors), len(metadata)))
        for key, value in metadata.items():
            f.write(field(key, value))
        offset = 0
        for name, data in tensors.items():
            f.write(string(name) + struct.pack("<I", data.ndim))
            f.write(struct.pack("<" + "Q" * data.ndim, *reversed(data.shape)))
            f.write(struct.pack("<IQ", 0, offset))  # GGML_TYPE_F32
            offset += data.nbytes + (-data.nbytes % ALIGN)
        f.write(bytes(-f.tell() % ALIGN))
        for data in tensors.values():
            f.write(data.tobytes(order="C"))
            f.write(bytes(-data.nbytes % ALIGN))


def convert(folder, metadata, tensors):
    cfg = json.loads((folder / "config.json").read_text(encoding="utf-8"))
    width, sr = cfg["width"], cfg["sample_rate"]
    if sr not in RATES or width not in (384, 768) or folder.name != f"w{width}-{sr // 1000}k":
        raise ValueError(f"{folder}: width or sample rate does not match config.json")
    rates = RATES[sr]
    prefix = f"codec.distilled.{folder.name}."
    key = "irodori-tts." + prefix
    metadata[key + "sample_rate"] = sr
    metadata[key + "hop_length"] = math.prod(rates)
    metadata[key + "decoder_rates"] = rates
    state = load_file(str(folder / "model.safetensors"))

    def take(name, shape):
        x = state.pop(name)
        if x.dtype != np.dtype("<f4") or x.shape != shape or not np.isfinite(x).all():
            raise ValueError(f"{folder.name}/{name} must contain finite F32 values of shape {shape}")
        return x

    def snake(src, dst, channels):
        a = take(src + ".alpha", (1, channels, 1)).reshape(channels)
        tensors[prefix + dst + ".alpha"] = a
        tensors[prefix + dst + ".inv_alpha"] = np.reciprocal(a + np.float32(1e-9))

    def conv(src, dst, cin, cout, k, up=False):
        # Store both ordinary weights [out, in, width] and transposed convolution
        # weights [in, out, width] in [width, out, in] order.
        shape = (cin, cout, k) if up else (cout, cin, k)
        w = take(src + ".weight", shape)
        tensors[prefix + dst + ".weight"] = w.transpose(2, 1, 0) if up else w.transpose(2, 0, 1)
        tensors[prefix + dst + ".bias"] = take(src + ".bias", (cout,))

    conv("projection", "in_proj", 32, 1024, 1)
    conv("intro", "conv_in", 1024, width, 7)
    channels = width
    for i, stride in enumerate(rates):
        src, dst = f"blocks.{i}", f"blk.{i}"
        snake(src + ".0", dst + ".snake", channels)
        conv(src + ".1", dst + ".up", channels, channels // 2, 2 * stride, up=True)
        channels //= 2
        for j in range(3):
            layers, res = f"{src}.{j + 2}.layers", f"{dst}.res.{j}"
            snake(layers + ".0", res + ".snake1", channels)
            conv(layers + ".1", res + ".conv1", channels, channels, 7)
            snake(layers + ".2", res + ".snake2", channels)
            conv(layers + ".3", res + ".conv2", channels, channels, 1)
    snake("post.0", "out_snake", channels)
    conv("post.1", "conv_out", channels, 1, 7)
    if state:
        raise ValueError(f"{folder.name}: unconverted weights: {list(state)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    metadata = {
        "general.architecture": "irodori-tts-codec-decoders",
        "general.name": "dena-ai/Semantic-DACVAE-Japanese-32dim-Distilled-Decoder",
        "general.license": "mit",
        "irodori-tts.latent_dim": 32,
        "irodori-tts.codec.distilled_decoders": NAMES,
    }
    license_file = args.directory / "LICENSE"
    if license_file.is_file():
        metadata["general.license.text"] = license_file.read_text(encoding="utf-8")
    tensors = {}
    for name in NAMES:
        convert(args.directory / name, metadata, tensors)
    write_gguf(args.output, metadata, tensors)
    print(f"{args.output}  {len(tensors)} tensors  {args.output.stat().st_size:,} bytes")


if __name__ == "__main__":
    main()
