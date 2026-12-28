#!/usr/bin/env python3
"""Half of a pack's experts again on another drive, so the engine reads an expert from both at once (SSDAMN_SECOND=FILE).

    second_drive.py make  PACK.basalt FILE [STRIPE_KIB]   writes FILE: stripes 1, 3, 5, ... of the pack's `experts` section
    second_drive.py check PACK.basalt FILE                hashes the section put together from both files; the pack's own
                                                          SHA-256 must come out

FILE begins with 4096 bytes: magic, the section's offset and size, the stripe, the pack's size, the section's SHA-256. The
magic is written last, so an unfinished file is never used. An existing FILE is not overwritten.
"""
import hashlib
import os
import struct
import sys
import time

HEAD = struct.Struct("<8sQQQQ32s")
MAGIC = b"SSDAMN2\0"
FIRST = 4096
MARGIN = 10 << 30   # left free on the drive


def experts(pack):
    head = os.pread(pack, 64 << 10, 0)
    assert head[:8] == b"BASALTMF", "not a .basalt pack"
    n = struct.unpack_from("<I", head, 12)[0]
    for i in range(n):
        name, off, size, sha = struct.unpack_from("<64sQQ32s", head, 64 + 128 * i)
        if name.rstrip(b"\0") == b"experts":
            return off, size, sha
    sys.exit("the pack has no experts section")


def pread(fd, n, at):
    out = os.pread(fd, n, at)
    while len(out) < n:
        more = os.pread(fd, n - len(out), at + len(out))
        if not more:
            sys.exit(f"short read at {at + len(out)}")
        out += more
    return out


def progress(done, total, t0, last=[0.0]):
    now = time.time()
    if now - last[0] > 10 or done == total:
        last[0] = now
        print(f"{done / 2**30:.1f} of {total / 2**30:.1f} GiB, {done / 2**30 / max(now - t0, .001):.2f} GiB/s", flush=True)


def make(pack_path, path, stripe):
    pack = os.open(pack_path, os.O_RDONLY)
    base, size, sha = experts(pack)
    odd = [i for i in range(1, (size + stripe - 1) // stripe, 2)]
    need = FIRST + len(odd) * stripe
    vfs = os.statvfs(os.path.dirname(os.path.abspath(path)))
    if vfs.f_bavail * vfs.f_frsize < need + MARGIN:
        sys.exit(f"needs {need / 2**30:.1f} GiB and {MARGIN >> 30} GiB left over")
    out = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o644)
    t0, done = time.time(), 0
    os.write(out, bytes(FIRST))
    for k, i in enumerate(odd):
        n = min(stripe, size - i * stripe)
        data = memoryview(pread(pack, n, base + i * stripe))
        while data:
            data = data[os.write(out, data):]
        done += n
        if k % 512 == 511:   # keep both files out of the page cache
            os.fdatasync(out)
            os.posix_fadvise(out, 0, 0, os.POSIX_FADV_DONTNEED)
            os.posix_fadvise(pack, base, (i + 1) * stripe, os.POSIX_FADV_DONTNEED)
        progress(done, need - FIRST, t0)
    os.fsync(out)
    os.pwrite(out, HEAD.pack(MAGIC, base, size, stripe, os.fstat(pack).st_size, sha), 0)
    os.fsync(out)
    os.close(out)
    print(f"written: {path}, {need / 2**30:.1f} GiB, stripe {stripe >> 10} KiB", flush=True)


def check(pack_path, path):
    pack, half = os.open(pack_path, os.O_RDONLY), os.open(path, os.O_RDONLY)
    base, size, sha = experts(pack)
    magic, b, s, stripe, pack_bytes, h_sha = HEAD.unpack(os.pread(half, HEAD.size, 0))
    assert (magic, b, s, pack_bytes, h_sha) == (MAGIC, base, size, os.fstat(pack).st_size, sha), "the head does not match the pack"
    os.posix_fadvise(half, 0, 0, os.POSIX_FADV_DONTNEED)
    h, t0 = hashlib.sha256(), time.time()
    for i in range((size + stripe - 1) // stripe):
        n = min(stripe, size - i * stripe)
        h.update(pread(half, n, FIRST + i // 2 * stripe) if i & 1 else pread(pack, n, base + i * stripe))
        if i % 1024 == 1023:
            os.posix_fadvise(half, 0, 0, os.POSIX_FADV_DONTNEED)
            os.posix_fadvise(pack, base, (i + 1) * stripe, os.POSIX_FADV_DONTNEED)
        progress(min(size, (i + 1) * stripe), size, t0)
    ok = h.digest() == sha
    print("SHA-256 of the experts from both drives: " + ("the pack's own, OK" if ok else "DIFFERENT"), flush=True)
    return 0 if ok else 1


if __name__ == "__main__":
    if len(sys.argv) < 4 or sys.argv[1] not in ("make", "check"):
        sys.exit(__doc__)
    if sys.argv[1] == "check":
        sys.exit(check(sys.argv[2], sys.argv[3]))
    kib = int(sys.argv[4]) if len(sys.argv) > 4 else 512
    assert kib % 4 == 0 and 64 <= kib <= 4096
    make(sys.argv[2], sys.argv[3], kib << 10)
