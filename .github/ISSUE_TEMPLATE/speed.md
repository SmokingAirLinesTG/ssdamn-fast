---
name: Speed report
about: Numbers from your PC, good or bad. The most useful contribution right now
---
**Machine**: card and power limit, CPU, RAM, drives and file system of the pack, Linux kernel or Windows version, NVIDIA driver, what the monitor is plugged into

**SSDamn**: `bin/ssdamn --version`, or the release

**Pack**

**Command**, for example
`bin/basalt-bench --model PACK.basalt --seed 1 -t conv,prose -p 2048,16384 -o json -- --low-ram`

or, for the modes of this fork, `tools/fast_bench/speed.sh PACK.basalt fast`, and the same with `exact`

**Results** (attach the JSON if you can)

**From the log**: the `expert homes ...` line
