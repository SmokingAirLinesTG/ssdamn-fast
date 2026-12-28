// src/core/file_reads.cpp - expert blobs read from the pack into RAM places, off the caller's thread.
#include "basalt/core/file_reads.hpp"

#include "basalt/log.hpp"
#include "basalt/platform/file.hpp"
#include "basalt/platform/memory.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace basalt::core {
namespace {

constexpr uint32_t kPiece = 1u << 20;    // one unbuffered read
constexpr int kDepth = 32;               // pieces in flight: dst-aligned pieces hold no staging buffer to wait behind
constexpr int kReaders = 8;              // threads issuing the reads
constexpr uint64_t kAlign = platform::DirectFile::alignment();
constexpr size_t kStage = kPiece + kAlign;   // a piece and the alignment its ends round out to

/// SSDAMN_PIECE_KIB: a smaller read, for drives that answer several small reads sooner than one of 1 MiB.
uint32_t piece_bytes() {
    static const uint32_t n = [] {
        const char* v = std::getenv("SSDAMN_PIECE_KIB");
        const long k = v ? std::atol(v) : 0;
        return k >= 64 && k <= 1024 && k % 64 == 0 ? (uint32_t) k << 10 : kPiece;
    }();
    return n;
}

}  // namespace

FileReads::~FileReads() {
    if (thread_.joinable()) {
        std::string e;
        wait(e);
        {
            std::lock_guard<std::mutex> g(mu_);
            quit_ = true;
        }
        cv_.notify_all();
        thread_.join();
    }
    direct_.close();
    platform::free_aligned(stage_);
}

bool FileReads::open(const std::string& path, int fd, std::string& err, bool mapped_elsewhere) {
    fd_ = fd;
    std::string why;
    if (direct_.open(path, why, kReaders, mapped_elsewhere)) {
        stage_ = (uint8_t*) platform::alloc_aligned(kStage * kDepth, kAlign);
        if (stage_ == nullptr) {
            err = "cannot allocate the file read buffers";
            return false;
        }
        if (const char* second = std::getenv("SSDAMN_SECOND"); second && *second) {
            if (open_second(second, why)) basalt::log::info("basalt", "experts are read from two drives: %s", second);
            else basalt::log::warn("basalt", "experts are read from one drive: %s", why.c_str());
        }
    } else {
        basalt::log::warn("basalt", "file experts read through the file cache: %s", why.c_str());
    }
    try {
        thread_ = std::thread([this] { run(); });
    } catch (const std::exception& e) {
        err = std::string("cannot start the file read thread: ") + e.what();
        return false;
    }
    return true;
}

// The second file: a 4096-byte head {magic, base, bytes, stripe, the pack's size, the experts' SHA-256 as the pack's own
// table lists it}, then the pack's stripes 1, 3, 5, ... of [base, base + bytes) one after another.
bool FileReads::open_second(const char* path, std::string& why) {
    struct Head {
        char magic[8];
        uint64_t base, bytes, stripe, pack_bytes;
        uint8_t sha[32];
    } h{};
    const int fd = platform::open_fd_utf8(path);
    if (fd < 0) { why = std::string("cannot open ") + path; return false; }
    const bool got = platform::pread_all(fd, &h, sizeof h, 0);
    platform::close_fd(fd);
    if (!got || std::memcmp(h.magic, "SSDAMN2", 8) != 0) { why = std::string(path) + " is not a finished second file"; return false; }
    if (h.stripe < kAlign || h.stripe % kAlign || h.base % kAlign || h.bytes == 0 || h.base + h.bytes > h.pack_bytes ||
        h.pack_bytes != direct_.size()) {
        why = std::string(path) + " was made from another pack";
        return false;
    }
    std::vector<uint8_t> table(64u << 10);
    if (!platform::pread_all(fd_, table.data(), table.size(), 0) ||
        std::search(table.begin(), table.end(), h.sha, h.sha + sizeof h.sha) == table.end()) {
        why = std::string(path) + " was made from another pack";
        return false;
    }
    if (!direct_.add_second(path, why)) return false;
    second_ = {h.base, h.bytes, h.stripe};
    return true;
}

void FileReads::start(const std::vector<Blob>& blobs) {
    {
        std::lock_guard<std::mutex> g(mu_);
        batch_ = blobs;
        for (const Blob& blob : batch_)
            if (blob.state) blob.state->store(State::Pending, std::memory_order_relaxed);
        ready_ = true;
        done_ = false;
        landed_.store(0, std::memory_order_relaxed);
    }
    cv_.notify_all();
    started_ = true;
}

bool FileReads::wait(std::string& err) {
    if (!started_) return true;
    std::unique_lock<std::mutex> lk(mu_);
    cv_.wait(lk, [&] { return done_; });
    started_ = false;
    if (ok_) return true;
    ok_ = true;
    err = "cannot read an expert from the pack";
    return false;
}

bool FileReads::wait_one(const ReadState& state, std::string& err) {
    std::unique_lock<std::mutex> lk(mu_);
    cv_.wait(lk, [&] { return done_ || state.load(std::memory_order_acquire) != State::Pending; });
    if (state.load(std::memory_order_acquire) == State::Ready) return true;
    err = "cannot read an expert from the pack";
    return false;
}

void FileReads::complete(const Blob& blob, bool ok) {
    if (!blob.state) return;
    {
        std::lock_guard<std::mutex> lock(mu_);
        blob.state->store(ok ? State::Ready : State::Failed, std::memory_order_release);
    }
    cv_.notify_all();
}

void FileReads::run() {
    std::unique_lock<std::mutex> lk(mu_);
    for (;;) {
        cv_.wait(lk, [&] { return quit_ || ready_; });
        if (quit_) return;
        ready_ = false;
        lk.unlock();
        const bool ok = direct_.is_open() ? read_direct(batch_) : read_buffered(batch_);
        lk.lock();
        ok_ = ok;
        done_ = true;
        cv_.notify_all();
    }
}

bool FileReads::read_buffered(const std::vector<Blob>& blobs) {
    bool ok = true;
    for (const Blob& b : blobs) {
        const bool landed = b.bytes == 0 || platform::pread_all(fd_, b.dst, b.bytes, b.off);
        complete(b, landed);
        ok = ok && landed;
    }
    return ok;
}

// Each blob in aligned pieces; a landed piece's wanted bytes are copied to their place and its buffer takes the next piece.
// A blob is ready only if all its pieces land.
// A piece the unbuffered read fails goes through the file cache.
bool FileReads::read_direct(const std::vector<Blob>& blobs) {
    struct Progress {
        size_t pending = 0;
        bool ok = true;
    };
    std::vector<Progress> progress(blobs.size());
    pieces_.clear();
    for (size_t i = 0; i < blobs.size(); ++i) {
        const Blob& b = blobs[i];
        if (b.bytes == 0) { complete(b, true); continue; }
        const uint64_t end = b.off + b.bytes;
        const uint32_t piece = piece_bytes();
        for (uint64_t at = b.off / kAlign * kAlign, next_at = 0; at < end; at = next_at) {
            next_at = at + piece;
            uint64_t from = at;
            if (second_.stripe && at < second_.base) {
                next_at = std::min(next_at, second_.base);
            } else if (second_.stripe && at - second_.base < second_.bytes) {
                const uint64_t rel = at - second_.base, i_stripe = rel / second_.stripe;
                next_at = std::min(next_at, second_.base + (i_stripe + 1) * second_.stripe);
                if (i_stripe & 1) from = platform::DirectFile::kSecond | (kAlign + i_stripe / 2 * second_.stripe + rel % second_.stripe);
            }
            const uint64_t lo = std::max(at, b.off), hi = std::min(next_at, end);
            const uint64_t stop = (hi + kAlign - 1) / kAlign * kAlign;
            uint8_t* dst = b.dst + (lo - b.off);
            // the O_DIRECT contract holds: land the piece in its slot, no staging copy
            const bool direct = at == lo && stop == hi && (reinterpret_cast<uintptr_t>(dst) % kAlign) == 0;
            pieces_.push_back({at, (uint32_t) (stop - at), (uint32_t) (lo - at), (uint32_t) (hi - lo), dst, direct, i, from});
            ++progress[i].pending;
        }
    }
    order_.assign(pieces_.size(), 0);
    bool ok = true;
    int n_landed = 0;
    const auto landed = [&](size_t i, bool success) {
        const Piece& p = pieces_[i];
        Progress& b = progress[p.blob];
        b.ok = b.ok && success;
        ok = ok && success;
        if (--b.pending == 0) complete(blobs[p.blob], b.ok);
        order_[(size_t) n_landed] = (int) i;
        landed_.store(++n_landed, std::memory_order_release);
    };
    const auto by_cache = [&](size_t i) {
        const Piece& p = pieces_[i];
        landed(i, platform::pread_all(fd_, p.dst, p.copy, p.at + p.skip));
    };
    size_t next = 0;
    int in_flight = 0;
    int piece_of[kDepth] = {};
    bool active[kDepth] = {};
    std::string err;
    const auto submit = [&](int buf) {
        while (next < pieces_.size()) {
            const size_t i = next++;
            const Piece& pc = pieces_[i];
            uint8_t* into = pc.direct ? pc.dst : stage_ + (size_t) buf * kStage;
            if (direct_.submit(pc.from, into, pc.length, (uint64_t) buf, err)) {
                piece_of[buf] = (int) i;
                active[buf] = true;
                ++in_flight;
                return;
            }
            by_cache(i);
        }
    };
    for (int buf = 0; buf < kDepth; ++buf) submit(buf);
    platform::Completion done[kDepth];
    while (in_flight > 0) {
        const int n = direct_.wait(done, kDepth, -1);
        if (n <= 0) {
            direct_.close();
            for (int buf = 0; buf < kDepth; ++buf) {
                if (active[buf]) {
                    by_cache((size_t) piece_of[buf]);
                    active[buf] = false;
                }
            }
            while (next < pieces_.size()) by_cache(next++);
            break;
        }
        for (int c = 0; c < n; ++c) {
            if (done[c].tag == platform::DirectFile::WAKE_TAG) continue;
            if (done[c].tag >= (uint64_t) kDepth) continue;
            const int buf = (int) done[c].tag;
            if (!active[buf]) continue;
            const Piece& p = pieces_[(size_t) piece_of[buf]];
            active[buf] = false;
            --in_flight;
            if (done[c].ok && p.direct && done[c].bytes == p.length) landed((size_t) piece_of[buf], true);
            else if (done[c].ok && !p.direct && done[c].bytes >= p.skip + p.copy) {
                std::memcpy(p.dst, stage_ + (size_t) buf * kStage + p.skip, p.copy);
                landed((size_t) piece_of[buf], true);
            }
            else by_cache((size_t) piece_of[buf]);
            submit(buf);
        }
    }
    return ok;
}

}  // namespace basalt::core
