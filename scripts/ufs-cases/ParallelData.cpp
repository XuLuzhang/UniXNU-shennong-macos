// SPDX-License-Identifier: BSD-2-Clause-Patent
// The Data disk over the slots: the production ParallelDisk.h, DirectDisk.h, PersistOverlay.h and DataExtension.h on the production slot
// engine and the model of the controller. Locks as in NativeRamBlock.cpp's directReadWrite. Threads read and write any byte range that
// disks see (512-byte units) while another one changes the mode; the medium is copied at random moments, as a power cut leaves it.
#include "tests/UfsSlotsModel.h"
#include "ParallelDisk.h"

constexpr uint64_t kSeedPages = 1500, kExtra = 1300, kDiskPages = kSeedPages + kExtra;
constexpr uint64_t kStoreFirst = kWindow, kExtFirst = kWindow + 3000;
static const uint8_t kSeedHash[32] = {42};

struct Seed {                                  // every third page has content
  uint64_t bytes = kDiskPages * 4096;
  std::vector<uint8_t> data = std::vector<uint8_t> (kSeedPages * 4096);
  Seed () { for (size_t k = 0; k < data.size (); k += 512) if (k / 4096 % 3 == 0) memset (&data[k], int (1 + k / 4096 % 200), 512); }
  const uint8_t *find (uint64_t page) const { return page < kSeedPages && page % 3 == 0 ? &data[page * 4096] : nullptr; }
};

// A medium that is only bytes: what is left after the power was cut.
struct Dead {
  std::vector<uint8_t> &medium; uint64_t first;
  bool read (uint64_t b, uint32_t n, void *d) { memcpy (d, &medium[(first + b) * 4096], n * 4096ULL); return true; }
  bool write (uint64_t b, uint32_t n, const void *s) { memcpy (&medium[(first + b) * 4096], s, n * 4096ULL); return true; }
  bool sync () { return true; }
};

struct Disk {
  Bench b;
  Seed seed;
  persist::Overlay overlay;
  std::vector<uint8_t> bits = std::vector<uint8_t> (persist::bitmapBlocks (kDiskPages) * 4096);
  std::atomic<unsigned> mode {3};
  std::atomic<uint64_t> newWay {0}, oldWay {0};
  std::shared_mutex flushRw;
  std::mutex bitLock, rangeLock;
  std::condition_variable rangeEvent;
  std::vector<std::pair<uint64_t, uint64_t>> ranges;

  struct Plain {
    uint8_t *p;
    uint64_t segment (uint64_t, uint64_t *) { return 0; }
    uint64_t read (uint64_t o, void *to, uint64_t n) { memcpy (to, p + o, n); return n; }
    uint64_t write (uint64_t o, const void *from, uint64_t n) { memcpy (p + o, from, n); return n; }
    bool same (uint64_t o, const void *d, uint64_t n) { return !memcmp (p + o, d, n); }
  };
  Options options (bool write, bool direct) const { const unsigned m = mode; return {write, write, write && m == 2, write && m < 2, direct, 8}; }
  bool single (uint64_t lba, uint32_t blocks, uint8_t *p, bool write)     // native_ufs_store_read and _write
  {
    for (; blocks; ) {
      const uint32_t n = blocks > 32 ? 32 : blocks;
      Plain memory = {p};
      const UfsPiece piece = {lba, 0, n};
      if (b.u.transfer (memory, 0, &piece, 1, options (write, false)) != kIOReturnSuccess) return false;
      lba += n; p += n * 4096ULL; blocks -= n;
    }
    return true;
  }
  struct Part {
    Disk &d; uint64_t first;
    bool read (uint64_t b, uint32_t n, void *p) { return d.single (first + b, n, static_cast<uint8_t *> (p), false); }
    bool write (uint64_t b, uint32_t n, const void *p) { return d.single (first + b, n, static_cast<uint8_t *> (const_cast<void *> (p)), true); }
    bool sync () { return d.b.u.flush () == kIOReturnSuccess; }
  };
  Disk ()
  {
    std::fill (b.m.medium.begin () + kStoreFirst * 4096, b.m.medium.begin () + (kStoreFirst + kWindowBlocks) * 4096, 0);
    Part old = {*this, kStoreFirst}, ext = {*this, kExtFirst};
    persist::SplitStore<Part, Part> store = {old, ext, kSeedPages, kExtra};
    CHECK (persist::windowBlocks (kSeedPages) <= 3000 && persist::extensionBlocks (kSeedPages, kExtra) <= 3000);
    CHECK (overlay.open (store, kDiskPages, kSeedHash, false, bits.data (), true) == persist::Open::Fresh);
  }
  void takeRange (uint64_t first, uint64_t last)
  {
    std::unique_lock<std::mutex> g (rangeLock);
    rangeEvent.wait (g, [&] { for (auto &r : ranges) if (r.first <= last && first <= r.second) return false; return true; });
    ranges.push_back ({first, last});
  }
  void giveRange (uint64_t first, uint64_t last)
  {
    std::lock_guard<std::mutex> g (rangeLock);
    for (size_t k = 0; k < ranges.size (); ++k) if (ranges[k].first == first && ranges[k].second == last) { ranges.erase (ranges.begin () + long (k)); break; }
    rangeEvent.notify_all ();
  }
  bool io (Memory &mem, uint64_t offset, uint64_t bytes, bool write)
  {
    struct Buf { Memory &m; uint64_t read (uint64_t at, void *p, uint64_t n) { return m.read (at, p, n); } uint64_t copy (uint64_t at, const void *p, uint64_t n) { return m.write (at, p, n); } } buf = {mem};
    Part old = {*this, kStoreFirst}, ext = {*this, kExtFirst};
    persist::SplitStore<Part, Part> store = {old, ext, kSeedPages, kExtra};
    auto commit = [&] (uint64_t index, uint32_t count) { std::lock_guard<std::mutex> g (bitLock); return overlay.commitRun (store, index, count); };
    auto move = [&] (const ParallelPiece *p, uint32_t count, bool out) {
      if (mode < (out ? 2U : 1U)) return -1;
      CHECK (count <= 16);
      UfsPiece piece[16];
      for (uint32_t k = 0; k < count; ++k) piece[k] = {(p[k].extra ? kExtFirst : kStoreFirst) + p[k].block, p[k].at, p[k].blocks};
      return b.u.transfer (mem, 0, piece, count, options (out, true)) == kIOReturnSuccess ? 1 : 0;
    };
    const uint64_t first = offset / 4096, last = (offset + bytes - 1) / 4096;
    std::vector<uint8_t> stage (32 * 4096);
    if (write) { takeRange (first, last); flushRw.lock_shared (); }
    bool error = false, again = mode < (write ? 2U : 1U);
    uint64_t done = 0;
    if (!again) {
      const bool whole = !((offset | bytes) & 4095);
      done = parallelDiskIO (seed, overlay, store, whole ? nullptr : stage.data (), 32, write, offset, bytes, buf, &error, commit, ParallelPlace {kDiskPages, kExtra}, move, &again);
      if (!again) ++newWay;
    }
    if (again) { ++oldWay; done = directDiskIO (seed, overlay, store, stage.data (), 32, write, offset, bytes, buf, &error, commit); }
    if (write) { flushRw.unlock_shared (); giveRange (first, last); }
    return !error && done == bytes;
  }
};

// The disk as the next boot finds it on `medium`.
static std::vector<uint8_t> boot (std::vector<uint8_t> medium, const Seed &seed)
{
  Dead old = {medium, kStoreFirst}, ext = {medium, kExtFirst};
  persist::SplitStore<Dead, Dead> store = {old, ext, kSeedPages, kExtra};
  persist::Overlay overlay;
  std::vector<uint8_t> bits (persist::bitmapBlocks (kDiskPages) * 4096), out (kDiskPages * 4096), page (4096);
  CHECK (overlay.open (store, kDiskPages, kSeedHash, false, bits.data ()) == persist::Open::Resumed);
  for (uint64_t k = 0; k < kDiskPages; ++k) {
    if (overlay.has (k)) { CHECK (store.read (persist::pageBlock (kDiskPages, k), 1, page.data ())); memcpy (&out[k * 4096], page.data (), 4096); }
    else if (const uint8_t *p = seed.find (k)) memcpy (&out[k * 4096], p, 4096);
  }
  return out;
}

static void random (unsigned threads, unsigned rounds)
{
  Disk d;
  const uint64_t lane = kDiskPages / threads * 4096;
  std::vector<uint8_t> before = boot (d.b.m.medium, d.seed);
  std::vector<std::vector<uint8_t>> reference (threads);
  std::vector<std::vector<Memory>> memory (threads);
  for (unsigned t = 0; t < threads; ++t) {
    reference[t].assign (before.begin () + long (t * lane), before.begin () + long ((t + 1) * lane));
    memory[t].push_back (d.b.memory (130)); memory[t].push_back (d.b.memory (130, 512));
  }
  std::atomic<bool> end {false};
  std::thread switcher ([&] { std::mt19937 rng (9); while (!end) { d.mode = rng () % 4; std::this_thread::sleep_for (std::chrono::milliseconds (3)); } });
  std::vector<std::thread> all;
  for (unsigned t = 0; t < threads; ++t) all.emplace_back ([&, t] {
    std::mt19937_64 rng (t + 50);
    for (unsigned r = 0; r < rounds; ++r) {
      Memory &mem = memory[t][rng () % 2];
      uint64_t bytes, offset;
      if (rng () % 2) { bytes = (1 + rng () % 128) * 4096; offset = rng () % (lane - bytes) & ~4095ULL; }
      else { bytes = (1 + rng () % (rng () % 2 ? 24 : 1000)) * 512; offset = rng () % (lane - bytes) & ~511ULL; }
      if (rng () % 2) {
        for (uint64_t o = 0; o < bytes; o += 8) { const uint64_t v = rng (); mem.write (o, &v, 8); }
        CHECK (d.io (mem, t * lane + offset, bytes, true));
        mem.read (0, &reference[t][offset], bytes);
      } else {
        for (uint64_t o = 0; o < bytes; o += 8) { const uint64_t v = ~0ULL; mem.write (o, &v, 8); }
        CHECK (d.io (mem, t * lane + offset, bytes, false));
        CHECK (mem.same (0, &reference[t][offset], bytes));
      }
    }
  });
  for (std::thread &t : all) t.join ();
  end = true;
  switcher.join ();
  const std::vector<uint8_t> after = boot (d.b.m.medium, d.seed);
  for (unsigned t = 0; t < threads; ++t) CHECK (!memcmp (&after[t * lane], reference[t].data (), lane));
  CHECK (d.newWay > 0 && d.oldWay > 0 && d.b.u.port.failures == 0);
}

// Power cuts. Every page holds its number and a version. A copy of the medium taken at any moment must hold, for every page, at least the
// version whose write had been reported done before, and at most the newest one begun.
static void cuts (unsigned threads, unsigned cutCount)
{
  Disk d;
  std::vector<std::atomic<uint64_t>> begun (kDiskPages), done (kDiskPages);
  std::vector<Memory> memory;
  for (unsigned t = 0; t < threads; ++t) memory.push_back (d.b.memory (100));
  std::atomic<bool> end {false};
  std::vector<std::thread> all;
  const uint64_t lane = kDiskPages / threads;
  for (unsigned t = 0; t < threads; ++t) all.emplace_back ([&, t] {
    std::mt19937_64 rng (t);
    for (uint64_t version = 1; !end; ++version) {
      const uint64_t n = 1 + rng () % 100, first = t * lane + rng () % (lane - n);
      for (uint64_t k = 0; k < n; ++k) for (uint64_t o = 0; o < 4096; o += 16) { const uint64_t v[2] = {first + k + 1, version}; memory[t].write (k * 4096 + o, v, 16); }
      for (uint64_t k = 0; k < n; ++k) begun[first + k] = version;
      CHECK (d.io (memory[t], first * 4096, n * 4096, true));
      for (uint64_t k = 0; k < n; ++k) done[first + k] = version;
    }
  });
  std::mt19937 rng (77);
  uint64_t held = 0;
  for (unsigned c = 0; c < cutCount; ++c) {
    d.mode = 2 + c % 2;
    std::this_thread::sleep_for (std::chrono::microseconds (500 + rng () % 9000));
    std::vector<uint64_t> least (kDiskPages), most (kDiskPages);
    std::vector<uint8_t> medium;
    for (uint64_t k = 0; k < kDiskPages; ++k) least[k] = done[k];
    { std::lock_guard<std::mutex> g (d.b.m.lock); medium = d.b.m.medium; }
    for (uint64_t k = 0; k < kDiskPages; ++k) most[k] = begun[k];
    const std::vector<uint8_t> found = boot (medium, d.seed);
    for (uint64_t k = 0; k < kDiskPages; ++k) {
      uint64_t v[2];
      memcpy (v, &found[k * 4096], 16);
      const uint8_t *seed = d.seed.find (k);
      const bool untouched = seed ? !memcmp (&found[k * 4096], seed, 4096) : !v[0] && !v[1];
      if (untouched) { CHECK (least[k] == 0); continue; }
      CHECK (v[0] == k + 1 && v[1] >= least[k] && v[1] <= most[k] && !memcmp (&found[k * 4096], &found[k * 4096 + 16], 4080));
      ++held;
    }
  }
  end = true;
  for (std::thread &t : all) t.join ();
  CHECK (held > 1000);
}

int main (int argc, char **argv)
{
  setvbuf (stdout, nullptr, _IOLBF, 0);
  const int part = argc > 1 ? atoi (argv[1]) : -1;
  if (part < 0 || part == 0) {
    random (10, 120);
    puts ("PASS: parallel Data: random byte ranges of 10 threads equal the reference while the mode changes, and after a restart");
  }
  if (part < 0 || part == 1) {
    cuts (6, 60);
    puts ("PASS: parallel Data: 60 power cuts amid parallel writes; every page reported written is there, none is torn or foreign");
  }
}
