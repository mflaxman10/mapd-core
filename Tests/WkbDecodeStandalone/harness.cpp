// Standalone harness — validates WkbDecoder against shapely ground
// truth, then benchmarks decode throughput. Compiled directly against
// the in-tree decoder; no heavydb build needed.
#include "DataMgr/ForeignStorage/WkbDecoder.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <vector>

using foreign_storage::decodeWkb;
using foreign_storage::WkbDecodeResult;

static std::vector<uint8_t> slurp(const char* path) {
  std::ifstream f(path, std::ios::binary);
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

struct Reader {
  const uint8_t* cur;
  uint32_t u32() { uint32_t v; std::memcpy(&v, cur, 4); cur += 4; return v; }
  int32_t i32() { int32_t v; std::memcpy(&v, cur, 4); cur += 4; return v; }
  double f64() { double v; std::memcpy(&v, cur, 8); cur += 8; return v; }
};

int run_cases(const char* path) {
  auto blob = slurp(path);
  Reader r{blob.data()};
  uint32_t ncases = r.u32();
  int fails = 0;
  for (uint32_t c = 0; c < ncases; ++c) {
    uint32_t wlen = r.u32();
    const uint8_t* wkb = r.cur; r.cur += wlen;
    uint32_t ncoords = r.u32();
    std::vector<double> ecoords(ncoords);
    for (auto& v : ecoords) v = r.f64();
    uint32_t has_bounds = r.u32();
    double eb[4] = {0,0,0,0};
    if (has_bounds) for (int i = 0; i < 4; ++i) eb[i] = r.f64();
    uint32_t nrs = r.u32();
    std::vector<int32_t> ers(nrs);
    for (auto& v : ers) v = r.i32();
    uint32_t nprc = r.u32();
    std::vector<int32_t> eprc(nprc);
    for (auto& v : eprc) v = r.i32();

    WkbDecodeResult res;
    std::vector<double> coords;
    std::vector<int32_t> ring_sizes, prc;
    try {
      decodeWkb(wkb, wlen, res, coords, ring_sizes, prc);
    } catch (const std::exception& e) {
      printf("case %u: THREW %s\n", c, e.what());
      ++fails; continue;
    }
    auto close = [](double a, double b) {
      return std::abs(a - b) < 1e-9 || (a == b);  // exact bits expected actually
    };
    bool ok = coords.size() == ecoords.size();
    if (ok) for (size_t i = 0; i < coords.size(); ++i)
      if (!close(coords[i], ecoords[i])) { ok = false; break; }
    if (ring_sizes != ers) ok = false;
    if (prc != eprc) ok = false;
    if (has_bounds) {
      if (!res.has_bounds) ok = false;
      else for (int i = 0; i < 4; ++i) if (!close(res.bounds[i], eb[i])) { ok = false; break; }
    } else if (res.has_bounds) ok = false;
    if (!ok) {
      printf("case %u: MISMATCH coords %zu/%zu rings %zu/%zu prc %zu/%zu\n",
             c, coords.size(), ecoords.size(),
             ring_sizes.size(), ers.size(), prc.size(), eprc.size());
      ++fails;
    }
  }
  printf("%s: %u cases, %d failures\n", path, ncases, fails);
  return fails;
}

int main() {
  int fails = 0;
  fails += run_cases((std::string(std::getenv("WORK") ? std::getenv("WORK") : "/tmp/wkbtest") + "/cases.bin").c_str());
  fails += run_cases((std::string(std::getenv("WORK") ? std::getenv("WORK") : "/tmp/wkbtest") + "/cases_be.bin").c_str());
  if (fails) return 1;

  // benchmark: length-prefixed LE polygons, repeated passes
  auto blob = slurp((std::string(std::getenv("WORK") ? std::getenv("WORK") : "/tmp/wkbtest") + "/bench.bin").c_str());
  const int passes = 50;
  double best = 1e30;
  size_t total_rows = 0;
  for (int p = 0; p < passes; ++p) {
    auto t0 = std::chrono::steady_clock::now();
    Reader r{blob.data()};
    size_t rows = 0;
    while (r.cur < blob.data() + blob.size()) {
      uint32_t wlen = r.u32();
      WkbDecodeResult res;
      std::vector<double> coords;
      std::vector<int32_t> rs, prc;
      decodeWkb(r.cur, wlen, res, coords, rs, prc);
      r.cur += wlen;
      ++rows;
    }
    auto t1 = std::chrono::steady_clock::now();
    double dt = std::chrono::duration<double>(t1 - t0).count();
    if (dt < best) { best = dt; total_rows = rows; }
  }
  double mb = blob.size() / 1e6;
  printf("bench: %.1f MB x %zu rows in %.3fs => %.0f MB/s, %.0f rows/s (best of %d)\n",
         mb, total_rows, best, mb / best, total_rows / best, passes);
  return 0;
}
