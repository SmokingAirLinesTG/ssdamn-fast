# SSDamn Fast

**DeepSeek-V4.1-Flash, a 260 GB model, at 55 to 65 tokens per second on one 16 GB card, 64 GB of RAM and two ordinary PCIe 4.0 SSDs.**

[Русская версия](README.ru.md)

This is a fork of [SSDamn](https://github.com/selimsengil/ssdamn), which is [Basalt](https://github.com/jesdga95/basalt) for PCs that cannot hold a mixture-of-experts
model in memory. The engine is their work. On a PC like the one below it still spends most of its time waiting for the SSD. The fork adds two ways to wait less:

- **Two SSDs without RAID.** Half of the model's experts are copied to a second drive, and the engine reads every expert from both at once. The drives can differ in model, size and
  file system. The answers do not change.
- **Leaving out experts by weight.** SSDamn can already skip experts by their rank. Here an expert is skipped only when it carries little of its token's weight, and sooner when it
  would have to come from the SSD. This is faster *and* closer to the full model than skipping by rank, but it does change the answers.

## Results

| Mode | SSDamn, one SSD | This fork, two SSDs | Distance from the full model (KLD, lower is better) |
|---|---:|---:|---|
| `exact` | 19.6 tok/s | **26.5 tok/s** | 0.413, the same for both |
| `fast` | 38.5 tok/s ¹ | **55.1 tok/s** | 0.476 before, **0.452** now |
| `faster` | | **65.0 tok/s** | 0.495 |

¹ SSDamn's own lossy flags, `--route-prior 0.1 --route-tail-skip 3`. The first column was measured with this build and its additions switched off.

**In real use:** 12.9 hours as the model of a coding agent in `fast` mode, 1,124 requests and 734,388 tokens written, at **63.2 tok/s** on average.

The PC: RTX 5080 16 GB (PCIe 5.0 x8, with the desktop on it), Ryzen 7 9800X3D, 64 GB DDR5-6000, Kingston FURY Renegade and Kingston NV3, 1 TB each. The table's speeds are single runs of
two short answers, so a few tok/s either way are noise. Method, every run, and what did not help: [benchmarks](docs/benchmarks/fast-mode.md).

> [!IMPORTANT]
> `fast` and `faster` trade accuracy for speed. `exact` never does. If you compare answers or run evaluations, use `exact`.

## Is it for you?

| Your PC | Use |
|---|---|
| DeepSeek does not fit in RAM, and your SSDs are separate, of different kinds, or on btrfs | **this fork** |
| Two fast NVMe drives you can stripe, on ext4, xfs or ntfs3 | [SSDamn](https://github.com/selimsengil/ssdamn) with its direct path: its author measures 57 tok/s that way without leaving anything out |
| RAM and card hold the whole model | [Basalt](https://github.com/jesdga95/basalt) |

Two drives are read on Linux only. Leaving out by weight is not tied to a system, but it has only been run on Linux.

## Quick start

You need what [SSDamn needs](docs/low-ram.md#install-it-on-linux): an RTX 50 series card, the R580 driver or newer, CUDA 13, CMake 3.30+, Ninja and GCC 13+. Plan for 64 GB of RAM,
260 GB on the first SSD and 62 GiB on the second.

**1. Build**

```sh
git clone https://github.com/SmokingAirLinesTG/ssdamn-fast
cd ssdamn-fast
cmake --preset release -DBASALT_MODELS="deepseek41"
cmake --build --preset release        # short of RAM: add -j 4
bin/ssdamn doctor
```

**2. Download the model** (260 GB)

```sh
uv tool run --from huggingface-hub hf download jesdga/DeepSeek-V4.1-Flash-1214-Basalt \
    DeepSeek-V4.1-Flash-1214-UD-IQ1_M.basalt --local-dir models
```

**3. Copy half of the experts to the second SSD** (optional, once)

```sh
python3 tools/second_drive.py make  models/DeepSeek-V4.1-Flash-1214-UD-IQ1_M.basalt /mnt/ssd2/deepseek.half
python3 tools/second_drive.py check models/DeepSeek-V4.1-Flash-1214-UD-IQ1_M.basalt /mnt/ssd2/deepseek.half
```

`check` puts the experts together from both drives and compares their SHA-256 with the pack's own.

**4. Start**

```sh
SSDAMN_SECOND=/mnt/ssd2/deepseek.half tools/deepseek-fast.sh models/DeepSeek-V4.1-Flash-1214-UD-IQ1_M.basalt fast
```

The modes are `exact`, `fast` and `faster`. The server speaks the OpenAI and Anthropic APIs on <http://127.0.0.1:8080> and has a web console there. No root and no kernel module.
Further flags go to the server, for example `--port 9000` or `--vision dynamic`. The log says `experts are read from two drives` when the second one is in use.

> [!TIP]
> The script leaves 14 GiB of RAM to the rest of the PC and ends the engine if less than 4 GiB remain. Both limits, the settings behind the modes and how to tune them:
> [fast mode](docs/fast-mode.md).

## What is different from SSDamn

| | |
|---|---|
| Two drives | `src/core/file_reads.cpp`, `src/platform/direct_file*.cpp`, `tools/second_drive.py`, with a test |
| Leaving out by weight | `src/kernels/cuda/route_tail_skip.cu`, `src/kernels/cuda/router.cu`, `include/basalt/kernels/route_lossy.hpp`, `src/core/expert_tier_ram.cpp` |
| Smaller settings | `src/core/expert_tier_low_ram.cpp`, `src/models/deepseek41/` |
| Start and measure | `tools/deepseek-fast.sh`, `tools/fast_bench/` |

Everything is off until its environment variable is set; without them the engine does what SSDamn at [`b5794da`](https://github.com/selimsengil/ssdamn/commit/b5794da) does. The rest
of the documentation is SSDamn's and Basalt's: [low RAM](docs/low-ram.md), [running](docs/running.md), [configuration](docs/configuration/index.md), [API](docs/api.md).

## Status

Measured on one PC with one pack. Not tested: other cards, Windows, other models than DeepSeek-V4.1-Flash, and the second drive together with SSDamn's direct path (`--drive-map`).

Results from other PCs are the most useful contribution, good or bad: `tools/fast_bench/speed.sh PACK.basalt fast` prints what to post in an
[issue](https://github.com/SmokingAirLinesTG/ssdamn-fast/issues). More in [CONTRIBUTING](CONTRIBUTING.md).

## Credits

- [SSDamn](https://github.com/selimsengil/ssdamn) by selimsengil and [Basalt](https://github.com/jesdga95/basalt) by Jesús Gulfo and its contributors: the engine. If this is useful to
  you, please star and support them first.
- [DeepSeek](https://huggingface.co/deepseek-ai) for the model and [Unsloth](https://huggingface.co/unsloth) for the UD-IQ1_M quantization.
- What the engine builds on: [THIRD_PARTY_LICENSES](THIRD_PARTY_LICENSES).
- The changes here were made with [Claude Code](https://claude.com/claude-code).

An independent project, not affiliated with or endorsed by any of them.

## License

[MIT](LICENSE), as SSDamn and Basalt. The kernel module in `tools/direct`, which this fork does not need, is GPL-2.0. The models have licences of their own.
