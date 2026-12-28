# Fast mode

How this fork makes DeepSeek-V4.1-Flash faster on a PC short of RAM, and how to fit it to yours. Numbers: [benchmarks](benchmarks/fast-mode.md). What it builds on: [low RAM](low-ram.md).

## Where the time goes

Every token passes 40 layers with experts, and each layer picks 6 of its 384. With 36 GiB of experts in RAM and a few on the card, about 70% of the 15,360 experts exist on the SSD only. When
the router picks one of those, the card, the CPU and the bus wait for the drive. In the first `exact` test that was 24 of about 35 seconds. Faster arithmetic does not help there. Two things do: a
faster read, or no read.

## Two drives

`tools/second_drive.py make PACK FILE` writes every other 512 KiB of the pack's experts to FILE on the second drive. The engine then fetches an expert, about 8 MiB, in pieces from both drives
at once:

| Reading one expert | Median |
|---|---:|
| Kingston FURY Renegade | 1.6 ms |
| Kingston NV3 | 2.0 ms |
| both | 1.1 ms |

- **It is safe to lose.** The pack stays complete. A read that the second file fails is made from the pack, and without the file the engine starts with one drive and says so.
- **It cannot mix packs.** FILE carries the pack's size and the SHA-256 of its experts; the engine refuses one made from another pack.
- **It only reads.** After `make`, nothing is written to either drive.
- **Any file system** that allows unbuffered reads will do. Measured: btrfs for the pack, ntfs3 for the second file. If that is a Windows drive, shut Windows down fully (no fast startup) before
  you mount it for writing.
- **Not needed** when your drives are striped already: then every read uses both.

Whether your drives gain from it, before you copy 62 GiB:

```sh
cc -O2 -pthread tools/fast_bench/drive_latency.c -o drive_latency
./drive_latency PACK.basalt                       # one drive
./drive_latency PACK.basalt /mnt/ssd2/BIG_FILE    # both; any file over 1 GB on the second drive
```

## Leaving out by weight

The router gives each of a token's 6 experts a weight, and the answer is their weighted sum. SSDamn's `--route-tail-skip 3` leaves out the experts ranked fourth to sixth when the card does not hold them.
A rank says little about the weight, though: the fourth expert can carry 5% of a token or 15%.

Here the weight decides. An expert the card does not hold is left out when its share of the token's weight is below a limit, and there are two limits, because the cost differs:

| Where the expert is | Cost | `fast` | `faster` |
|---|---|---:|---:|
| on the card | nearly nothing | never left out | never left out |
| in RAM | a copy over the bus, or CPU time | below 10% | below 12% |
| on the SSD | a read | below 20% | below 25% |

When several tokens are computed together, an expert is left out only if it is below the limit for every token that asked for it. The other experts keep their weights.

**It changes the answers.** How much: [quality](benchmarks/fast-mode.md#quality). What is on the card and in RAM depends on what ran before, so the same prompt can give different answers in these two modes, even
at temperature 0.

## Settings

`tools/deepseek-fast.sh PACK [exact|fast|faster] [serve flags...]` sets everything below. `DRY=1` in front prints the command and the settings and starts nothing.

| Script | Default | |
|---|---|---|
| `SSDAMN_SECOND` | none | the second drive's file |
| `RAM_GIB` | 42 | the most RAM the experts may take. More is faster |
| `LEAVE_GIB` | 14 | RAM left to everything else at the start |
| `MIN_FREE_MIB` | 4096 | the engine is ended below this much free RAM. 0 turns the guard off |

The engine reads these itself. A variable you set wins over the mode's value:

| Engine | `fast` | |
|---|---|---|
| `SSDAMN_RAM_SHARE`, `SSDAMN_FILE_SHARE` | 0.10, 0.20 | the two limits, 0 to 1. They need `--route-tail-skip`, whose rank they replace |
| `SSDAMN_DRAFTER_COPIES` | 4 (all modes) | the drafter stays on while the card has room for this many experts a layer. The engine's own 8 can turn it off when a browser takes a little of the card |
| `SSDAMN_AHEAD_RANKS` | 1 | how many of a token's forecast experts are read from the SSD early |
| `SSDAMN_PUSH_MOST` | 1 | how many experts a layer are sent to the card early |

To find your own limits, raise both in steps and run `tools/fast_bench/speed.sh` and `tools/fast_bench/kld.sh` for each. Speed alone says nothing: 15% and 30% write 76 tok/s here, and the answers get clearly worse.

### Tried, and left off

These are still in the engine for experiments. None won here ([numbers](benchmarks/fast-mode.md#what-did-not-help)):

| | |
|---|---|
| `SSDAMN_PIECE_KIB` | smaller reads, 64 to 1024 KiB |
| `SSDAMN_AHEAD` | several experts read ahead at once |
| `SSDAMN_PUSH`, `SSDAMN_PUSH_CALM` | limits for experts sent ahead, by kind of layer |
| `SSDAMN_HELD=memory` | leaves out only what is on the SSD |
| `SSDAMN_FILE_RANK`, `SSDAMN_RAM_PRIOR` | a rank of its own for the SSD, a preference for RAM |
| `SSDAMN_RENORM` | the kept experts take over the weight of those left out |

## When something is wrong

| | |
|---|---|
| `experts are read from one drive: ...` | the reason follows: the file is missing, unfinished or from another pack |
| `file experts read through the file cache` | the file system refuses unbuffered reads; the second drive is not used either |
| `only N GiB of RAM are free` | close programs, or lower `LEAVE_GIB`. On the measured PC, a start that left about 8 GiB was followed by a freeze; the cause was not proven |
| code is suddenly a fifth slower | the drafter is off: something else uses the card's memory |
| two agents wait for each other | one request runs at a time. `--max-running 2` at the end of the command changes that and slows each of them |
