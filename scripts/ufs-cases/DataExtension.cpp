// SPDX-License-Identifier: GPL-2.0-or-later
// The grown Data disk (RamBlock's DataExtension.h) on two model media: the old store is taken over with every page, a power loss after any
// write of the take-over loses nothing, the old driver refuses the store afterwards, and random I/O over the seam reads back what was written.
#include <cassert>
#include <cstdio>
#include <map>
#include <random>
#include <vector>
#include "DataExtension.h"
#include "DirectDisk.h"
using namespace persist;

struct Medium {
  std::vector<uint8_t> data;
  unsigned writes = 0, dieAt = ~0u;
  explicit Medium (uint64_t blocks) : data (blocks * kBlock, 0xA5) {}
  bool read (uint64_t b, uint32_t n, void *d)
  {
    if ((b + n) * kBlock > data.size ()) return false;
    memcpy (d, &data[b * kBlock], (size_t) n * kBlock);
    return true;
  }
  bool write (uint64_t b, uint32_t n, const void *s)
  {
    if ((b + n) * kBlock > data.size () || writes++ >= dieAt) return false;
    memcpy (&data[b * kBlock], s, (size_t) n * kBlock);
    return true;
  }
  bool sync () { return true; }
};
struct Seed {
  uint64_t bytes;
  const uint8_t *find (uint64_t) const { return nullptr; }
};
struct Buffer {
  std::vector<uint8_t> bytes;
  uint64_t read (uint64_t at, void *p, uint64_t n) { memcpy (p, &bytes[at], n); return n; }
  uint64_t copy (uint64_t at, const void *p, uint64_t n) { memcpy (&bytes[at], p, n); return n; }
};

int main ()
{
  const uint64_t pages = 32768 + 9, extra = 40000, all = pages + extra;
  uint8_t seed[32], other[32];
  memset (seed, 1, 32); memset (other, 2, 32);
  std::mt19937 random (5);
  std::vector<uint8_t> bits (bitmapBlocks (all) * kBlock), page (kBlock);
  Medium old (windowBlocks (pages));
  std::map<uint64_t, uint8_t> want;
  {
    std::vector<uint8_t> small (bitmapBlocks (pages) * kBlock);
    Overlay o;
    assert (o.open (old, pages, seed, false, small.data (), true) == Open::Fresh);
    for (unsigned i = 0; i < 3000; ++i) {
      const uint64_t at = i == 0 ? 0 : i == 1 ? pages - 1 : random () % pages;
      memset (page.data (), want[at] = uint8_t (random ()), kBlock);
      assert (o.writePage (old, at, page.data ()));
    }
  }
  old.writes = 0;
  // Every page of the old disk, through the grown one, and nothing in the new room.
  auto check = [&] (Medium &a, Medium &b) {
    SplitStore<Medium, Medium> store {a, b, pages, extra};
    Overlay o;
    assert (o.open (store, all, seed, false, bits.data ()) == Open::Resumed && o.present == want.size ());
    for (auto &[at, value] : want) {
      assert (o.has (at) && store.read (pageBlock (all, at), 1, page.data ()) && page[0] == value && page[4095] == value);
    }
  };
  {
    Medium a = old, b (extensionBlocks (pages, extra));
    assert (adopt (a, b, pages, extra, seed, bits.data ()) == Adopt::Done);
    check (a, b);
    // A driver without the extension finds no store in the old window: it stops instead of using a stale bitmap.
    std::vector<uint8_t> small (bitmapBlocks (pages) * kBlock);
    Overlay o;
    assert (o.open (a, pages, seed, false, small.data ()) == Open::Kept);
    assert (adopt (a, b, pages, extra, seed, bits.data ()) == Adopt::None);
    check (a, b);
  }
  // The power goes after any write, on either medium: the next start still finds everything.
  unsigned cuts = 0;
  for (unsigned cut = 0; cut < 8; ++cut) {
    for (int which = 0; which < 2; ++which) {
      Medium a = old, b (extensionBlocks (pages, extra));
      (which ? a : b).dieAt = cut;
      const bool failed = adopt (a, b, pages, extra, seed, bits.data ()) == Adopt::Failed;
      cuts += failed;
      a.dieAt = b.dieAt = ~0u;
      assert (adopt (a, b, pages, extra, seed, bits.data ()) != Adopt::Failed);
      check (a, b);
    }
  }
  assert (cuts == 3);   // the bitmap, the new header, the retired header
  {
    // Another seed, or no store at all: nothing is written.
    Medium a = old, b (extensionBlocks (pages, extra)), none (windowBlocks (pages));
    assert (adopt (a, b, pages, extra, other, bits.data ()) == Adopt::None && !a.writes && !b.writes);
    assert (adopt (none, b, pages, extra, seed, bits.data ()) == Adopt::None && !none.writes && !b.writes);
  }
  // Random reads and writes of any length and alignment, most of them around the seam, against a plain copy of the disk.
  Medium a = old, b (extensionBlocks (pages, extra));
  assert (adopt (a, b, pages, extra, seed, bits.data ()) == Adopt::Done);
  std::vector<uint8_t> model (all * kBlock);
  for (auto &[at, value] : want) memset (&model[at * kBlock], value, kBlock);
  SplitStore<Medium, Medium> store {a, b, pages, extra};
  Seed disk {all * kBlock};
  std::vector<uint8_t> stage (32 * kBlock);
  for (unsigned boot = 0; boot < 3; ++boot) {
    Overlay o;
    assert (o.open (store, all, seed, false, bits.data ()) == Open::Resumed);
    for (unsigned i = 0; i < 4000; ++i) {
      const uint64_t middle = i % 4 ? pages : i % 8 ? all - 64 : random () % (all - 64);
      uint64_t offset = (middle - (i % 4 ? 48 : 0)) * kBlock + random () % (96 * 8) * 512, length = (1 + random () % 512) * 512;
      if (offset >= all * kBlock) continue;
      if (length > all * kBlock - offset) length = all * kBlock - offset;
      Buffer buffer {std::vector<uint8_t> (length)};
      const bool write = random () & 1;
      bool bad = false;
      if (write) for (uint8_t &v : buffer.bytes) v = uint8_t (random ());
      assert (directDiskIO (disk, o, store, stage.data (), 32, write, offset, length, buffer, &bad) == length && !bad);
      if (write) memcpy (&model[offset], buffer.bytes.data (), length);
      else assert (!memcmp (&model[offset], buffer.bytes.data (), length));
    }
  }
  bool inOld; uint64_t at; uint32_t run;
  assert (!store.place (1 + bitmapBlocks (all) + all, 1, &inOld, &at, &run));
  assert (!store.place (bitmapBlocks (all) + all, 2, &inOld, &at, &run));
  // The disk this is made for: 80 GiB grown into the 11525888 blocks freed from userdata.
  assert (extensionBlocks (20971520, kDataExtraPages) <= 11525888);
  puts ("PASS: Data extension: taken over with every page, safe at each of 3 cuts, refused by the old driver, 12000 random transfers");
}
