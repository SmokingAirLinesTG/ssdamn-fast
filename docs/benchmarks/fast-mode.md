# Fast mode benchmarks

What the [two changes](../fast-mode.md) of this fork bring, measured on 2026-12-27 on one PC. Raw output: [speed](runs/fast/speed.txt), [quality and long use](runs/fast).

**The PC:** RTX 5080 16 GB (360 W, PCIe 5.0 x8, driver 620.85, a 5120x1440 desktop on it), Ryzen 7 9800X3D, 64 GB DDR5-6000, Kingston FURY Renegade 1 TB (btrfs, the pack) and Kingston NV3 1 TB
(ntfs3, the second file), both PCIe 4.0 x4. Linux 7.3, CUDA 13.5.

**The pack:** [DeepSeek-V4.1-Flash-1214-XBY-Uncensored-UD-IQ1_M](https://huggingface.co/endystrike/DeepSeek-V4.1-Flash-1214-XBY-Uncensored-UD-IQ1_M-Basalt), 260 GB, a community variant in the same UD-IQ1_M format as
[Basalt's own](https://huggingface.co/jesdga/DeepSeek-V4.1-Flash-1214-Basalt). 35 to 37 GiB of experts in RAM, 262,144 tokens of context.

## Speed

One run each: a warm-up, then 250 tokens of Python and 250 tokens of a Russian chat answer, at temperature 0. "ms per pass" is the time of one run of the model. It does not depend on how many
drafted tokens happened to be right, so it is the steadier number.

| | Code | Chat | Both | ms per pass, code / chat | Waited for the SSD |
|---|---:|---:|---:|---:|---:|
| `exact`, one drive | 19.5 | 19.6 | 19.6 | 142.1 / 66.4 | 23.1 s |
| `exact`, two drives | 27.4 | 25.6 | **26.5** | 106.2 / 54.8 | 12.2 s |
| SSDamn's `--route-prior 0.1 --route-tail-skip 3`, one drive ¹ | 40.6 | 36.6 | 38.5 | 84.9 / 42.0 | 12.0 s |
| `fast`, one drive | 55.7 | 48.2 | 51.7 | 63.2 / 33.9 | 5.6 s |
| `fast`, two drives | 66.6 | 47.0 | **55.1** | 48.7 / 30.2 | 2.8 s |
| `faster`, one drive | 69.2 | 60.3 | 64.4 | 47.7 / 26.9 | not noted |
| `faster`, two drives | 75.3 | 57.2 | **65.0** | 44.3 / 25.7 | 2.1 s |

¹ 300 tokens an answer. All rows, this one too, ran on this fork's build with `SSDAMN_DRAFTER_COPIES=4`, so the drafter was on in each.

**The second drive helps `exact` most**, by 35%. The more is left out, the less there is to read: in `fast` it takes 11 to 23% off a pass, in `faster` 4 to 7%, which these two answers do not show as speed.

A later check of `fast` with two drives gave 57.1 tok/s over 150 tokens. A prompt of 19,332 tokens was read at 629 tok/s, in 31 seconds.

## Long use

`fast` with two drives behind a coding agent, from the server's own counters:

| | |
|---|---:|
| Time since the start | 12.9 hours |
| Requests | 1,124 |
| Tokens written | 734,388 |
| **Average while writing** | **63.2 tok/s** |
| Best request | 83.8 tok/s |

The conversations grew past 150,000 tokens. The average is above the short test because agents write mostly code and tool calls, which the drafter guesses well. The engine kept running throughout.

## Quality

`basalt-bench --kld` in the engine's normal mode: 8 chunks of wikitext-2, 2,040 scored tokens, against Basalt's [BF16 reference](https://huggingface.co/datasets/jesdga/basalt-kld-bases).

| | KLD, mean | Median | Perplexity | Same first choice |
|---|---:|---:|---:|---:|
| `exact` | 0.413 | 0.039 | 2.197 | 85.0% |
| 8% / 16% | 0.423 | 0.046 | 2.190 | 84.3% |
| **`fast`**, 10% / 20% | **0.452** | 0.053 | 2.256 | 83.6% |
| SSDamn's `--route-prior 0.1 --route-tail-skip 3` | 0.476 | 0.069 | 2.313 | 82.9% |
| **`faster`**, 12% / 25% | **0.495** | 0.074 | 2.379 | 82.6% |
| 15% / 30% | 0.560 | 0.108 | 2.538 | 80.7% |
| never waiting for the SSD | 0.692 to 0.788 | 0.133 to 0.217 | 2.916 to 3.147 | 74.7 to 77.7% |

- **Compare the rows, not the absolute values.** The reference is the official 1017 release, the pack a community variant of 1214. `exact` is 0.413 away mostly for that reason and because of the 1-bit quantization.
- **8 chunks are a small sample.** The full test has 100. Two runs at 10% / 20% gave 0.446 and 0.452, so differences below about 0.01 mean nothing here.
- These runs used one drive. The second one delivers the same bytes, so it has no quality of its own to measure.
- `fast` answered 12 of 12 short questions with one right answer (`tools/fast_bench/answers.py`). So did SSDamn's flags and `exact`; the test only catches a broken setup.

## Checks

- The experts put together from both drives have the pack's own SHA-256.
- After a run with two drives, 0 of 4,480 experts in RAM and 0 of 360 on the card differ from the pack (`--diag-check-experts`).
- `tests/core/file_reads_test.cpp` covers the second file: its bytes land where they belong, and a file that is cut short, missing or from another pack falls back to the pack.
- The published source differs from the measured build in one way: two diagnostic reports were removed and one function was shortened. It compiles, and the test above passes. The speeds were not measured again. SSDamn's
  full test suite was not run.

## What did not help

| | Result |
|---|---|
| More CPU workers: 8, 12, 15 | 49.3, 48.5 and 44.9 tok/s; the engine's own choice is best |
| Reads of 256 KiB instead of 1 MiB | 34.6 against 35.6 |
| Two experts read ahead instead of one | 34.3 against 35.6; the drive was busy with guesses |
| Leaving out only what is on the SSD, by rank | 35.2 against 38.5 |
| 0, 1, 2 or 3 experts sent ahead over the bus | 50.7 to 51.7, noise |
| Without the drafter | code 31.7 instead of 40.2, chat the same |
| Moving the left-out weight to the kept experts | same speed, KLD 0.495 instead of 0.446 |
| Never waiting for the SSD | 61 to 67 tok/s, but the worst answers of all |

## Run it yourself

```sh
tools/fast_bench/speed.sh PACK.basalt exact
SSDAMN_SECOND=/mnt/ssd2/deepseek.half tools/fast_bench/speed.sh PACK.basalt fast
tools/fast_bench/kld.sh PACK.basalt dsv41-bf16-base.kld fast     # K=100 for the full test
tools/fast_bench/answers.py http://127.0.0.1:8080                # against a running server
```
