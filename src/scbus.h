// DualBank sidechain bus: how "DualBank SC Send" (on the key/trigger track) hands audio to "DualBank 2"
// (on the processed track).
//
// Why a bus: the MPC host gives an insert effect exactly 2 inputs and 2 outputs ("an effect declaring more inputs
// than the track provides is skipped", SDK docs/host-contract.md), so a VST sidechain input is not possible. Both
// plugins run inside the same MPC process, but they are separate .so files, so their statics are not shared. A small
// shared-memory file (/dev/shm, falling back to /tmp) is mapped by every instance of either plugin; it holds four
// lock-free single-producer rings, one per sidechain channel SC 1..SC 4.
//
// Real-time rules: the file is opened and mapped in the constructor (UI thread), never in process(). process() only
// does relaxed atomic float stores/loads and one acquire/release counter per block. If mapping fails (no /dev/shm
// and no /tmp), the bus falls back to a process-local block, so everything still works within one .so and the
// receiver simply reads silence from the other plugin.
//
// Latency: the reader stays one host block behind the writer (the MPC may process the two tracks in either order or
// on different cores), so a sidechain arrives 1-2 blocks late: 2.9-5.8 ms at the default 128-frame buffer. That is
// below the trigger detector's own hold time and inaudible for envelope following.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>

#if defined(__linux__) || defined(__APPLE__)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#define DUALBANK_HAS_MMAP 1
#else
#define DUALBANK_HAS_MMAP 0
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace dualbank {

constexpr int kScChannels = 4;
constexpr uint32_t kScRing = 8192;              // frames per channel (186 ms at 44.1 kHz), power of two
constexpr uint32_t kScMask = kScRing - 1;
constexpr uint32_t kScMagic = 0x44425343u;      // 'DBSC'
constexpr uint32_t kScVersion = 1;

struct ScChannel
{
    std::atomic<uint64_t> written;               // total frames ever written (release-stored after the samples)
    std::atomic<uint32_t> writerId;              // id of the instance that wrote last (collision display)
    std::atomic<uint32_t> blocks;                // number of blocks written (activity counter)
    std::atomic<float> ring[kScRing];
};

struct ScBusShared
{
    std::atomic<uint32_t> magic;
    std::atomic<uint32_t> version;
    std::atomic<uint32_t> nextId;
    std::atomic<uint32_t> pad;
    ScChannel ch[kScChannels];
};

static_assert(std::atomic<float>::is_always_lock_free, "atomic<float> must be lock free for the bus");
static_assert(std::atomic<uint64_t>::is_always_lock_free, "64-bit counter must be lock free (shared between processes)");

// One mapping per instance (cheap: ~128 KB of shared pages, mapped once).
class ScBus
{
public:
    ScBus() { open(); }
    ~ScBus() { close(); }
    ScBus(const ScBus&) = delete;
    ScBus& operator=(const ScBus&) = delete;

    bool shared() const { return shared_; }                 // true when mapped from /dev/shm or /tmp
    ScBusShared* bus() const { return bus_; }
    uint32_t newId() { return bus_ ? bus_->nextId.fetch_add(1, std::memory_order_relaxed) + 1u : 1u; }

private:
    void open()
    {
#if DUALBANK_HAS_MMAP
        const char* paths[] = { "/dev/shm/dualbank2-scbus-v1", "/tmp/dualbank2-scbus-v1" };
        for (const char* p : paths)
        {
            int fd = ::open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0666);
            if (fd < 0) continue;
            (void)::fchmod(fd, 0666);
            // Size the file, then VERIFY the size before mapping: touching a mapping past the end of its file raises
            // SIGBUS and takes the whole MPC down (seen on a Key 61, 2026-11-19). Do not use fstat() for this: on the
            // 32-bit build it binds to glibc's old __fxstat with a struct layout that does not match the headers, so
            // st_size came back as garbage and the file stayed at 0 bytes. ftruncate to the same size is a no-op, and
            // lseek(SEEK_END) has no struct to get wrong.
            const int truncated = ::ftruncate(fd, (off_t)sizeof(ScBusShared));   // checked below via the real size
            (void)truncated;
            const off_t end = ::lseek(fd, 0, SEEK_END);
            if (end < 0 || (size_t)end < sizeof(ScBusShared)) { ::close(fd); continue; }
            void* m = ::mmap(nullptr, sizeof(ScBusShared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            ::close(fd);
            if (m == MAP_FAILED) continue;
            ScBusShared* b = static_cast<ScBusShared*>(m);
            // A fresh file is all zeros, which is a valid initial state for every atomic. Claim it, or accept it if
            // another instance already did. Anything else is an incompatible layout: do not touch it.
            uint32_t expect = 0;
            if (b->magic.compare_exchange_strong(expect, kScMagic) || expect == kScMagic)
            {
                uint32_t v = 0;
                if (b->version.compare_exchange_strong(v, kScVersion) || v == kScVersion)
                {
                    bus_ = b; mapped_ = m; shared_ = true;
                    return;
                }
            }
            ::munmap(m, sizeof(ScBusShared));
        }
#elif defined(_WIN32)
        // Desktop hosts: a named, zero-filled mapping that every DLL of this logon session can open.
        // It lives as long as one plugin holds it.
        HANDLE h = ::CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD)sizeof(ScBusShared),
                                        "Local\\dualbank2-scbus-v1");
        if (h)
        {
            void* m = ::MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(ScBusShared));
            if (m)
            {
                ScBusShared* b = static_cast<ScBusShared*>(m);
                uint32_t expect = 0;
                if (b->magic.compare_exchange_strong(expect, kScMagic) || expect == kScMagic)
                {
                    uint32_t v = 0;
                    if (b->version.compare_exchange_strong(v, kScVersion) || v == kScVersion)
                    {
                        bus_ = b; mapped_ = m; handle_ = h; shared_ = true;
                        return;
                    }
                }
                ::UnmapViewOfFile(m);
            }
            ::CloseHandle(h);
        }
#endif
        bus_ = &localBus();
        shared_ = false;
    }
    void close()
    {
#if DUALBANK_HAS_MMAP
        if (mapped_) ::munmap(mapped_, sizeof(ScBusShared));
#elif defined(_WIN32)
        if (mapped_) ::UnmapViewOfFile(mapped_);
        if (handle_) ::CloseHandle(handle_);
        handle_ = nullptr;
#endif
        mapped_ = nullptr; bus_ = nullptr;
    }
    static ScBusShared& localBus()
    {
        // Process-local fallback, created once and never destroyed (no static destructor at dlclose).
        static ScBusShared* b = [] {
            ScBusShared* p = new ScBusShared;
            std::memset((void*)p, 0, sizeof(ScBusShared));
            return p;
        }();
        return *b;
    }

    ScBusShared* bus_ = nullptr;
    void* mapped_ = nullptr;
#if defined(_WIN32)
    HANDLE handle_ = nullptr;
#endif
    bool shared_ = false;
};

// Writer side (DualBank SC Send). One writer per channel is expected; a second one is detected and reported.
struct ScWriter
{
    uint32_t id = 1;
    uint32_t lastSeenOther = 0;      // blocks since another writer id was seen on our channel
    void write(ScBusShared* b, int channel, const float* mono, int n)
    {
        if (!b || channel < 0 || channel >= kScChannels || n <= 0) return;
        ScChannel& c = b->ch[channel];
        const uint32_t prevId = c.writerId.exchange(id, std::memory_order_relaxed);
        lastSeenOther = (prevId != id && prevId != 0) ? 0u : (lastSeenOther < 100000u ? lastSeenOther + 1u : lastSeenOther);
        const uint64_t w = c.written.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i) c.ring[(uint32_t)(w + (uint64_t)i) & kScMask].store(mono[i], std::memory_order_relaxed);
        c.written.store(w + (uint64_t)n, std::memory_order_release);
        c.blocks.fetch_add(1, std::memory_order_relaxed);
    }
    bool collision() const { return lastSeenOther < 50; }
};

// Reader side (DualBank 2). Keeps its own read position per channel and resynchronises when the writer appears,
// disappears or drifts. Output is silence while nothing is being written.
struct ScReader
{
    uint64_t rp = 0;
    uint64_t lastW = 0;
    int idleBlocks = 1000;           // blocks in a row without new data
    bool synced = false;

    bool active() const { return idleBlocks < 64; }   // ~190 ms at 128 frames

    void read(ScBusShared* b, int channel, float* dst, int n)
    {
        if (!b || channel < 0 || channel >= kScChannels || n <= 0) { std::memset(dst, 0, sizeof(float) * (size_t)(n > 0 ? n : 0)); return; }
        ScChannel& c = b->ch[channel];
        const uint64_t w = c.written.load(std::memory_order_acquire);
        if (w != lastW) { idleBlocks = 0; lastW = w; }
        else if (idleBlocks < 1000000) ++idleBlocks;

        if (!synced || w < rp)
        {
            // (Re)start at the newest frame and wait for the next block: never replay what a sender left in the
            // ring before it stopped (a stale kick would fire a false trigger). Costs one silent block, once.
            std::memset(dst, 0, sizeof(float) * (size_t)n);
            if (idleBlocks == 0) { rp = w; synced = true; }
            return;
        }
        const uint64_t maxLag = (uint64_t)n * 5;                   // drifted this far behind: skip ahead
        if (w - rp > maxLag || w - rp > (uint64_t)(kScRing / 2))
            rp = w - (uint64_t)n;                                  // recent, valid data: keep one block
        // Steady state follows the writer at 0-1 blocks: a block that is not there yet reads as a short underrun,
        // after which the reader sits one block behind, which absorbs either processing order of the two tracks.
        const uint64_t avail = w - rp;
        const int take = avail >= (uint64_t)n ? n : (int)avail;
        for (int i = 0; i < take; ++i) dst[i] = c.ring[(uint32_t)(rp + (uint64_t)i) & kScMask].load(std::memory_order_relaxed);
        for (int i = take; i < n; ++i) dst[i] = 0.0f;
        rp += (uint64_t)take;
        if (idleBlocks > 8) synced = false;   // writer stopped: start fresh when it comes back
    }
};

} // namespace dualbank
