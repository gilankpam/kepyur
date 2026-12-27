// kp_mp4_tests: the recordings' file (dvr/mp4.h): what is in it, and that a killed one is finished with all there was.
// ctest: mp4.CASE.
#include <fcntl.h>
#include <unistd.h>

#include <cstring>
#include <string>

#include "cases.h"
#include "decoder_tests.h"
#include "mp4.h"
#include "temp_file.h"

namespace {

uint64_t be(const uint8_t *p, int n) {
  uint64_t v = 0;
  for (int i = 0; i < n; i++) v = v << 8 | p[i];
  return v;
}

// A finished file as a player reads it.
struct Movie {
  bool ok = false;
  std::vector<uint64_t> at, dur;
  std::vector<uint32_t> size, keys;
  int width = 0, height = 0, par_w = 0, par_h = 0, scale = 0;
  double shown_w = 0;
  uint64_t duration = 0;
  Bytes avcc;
};

void boxes(const uint8_t *p, size_t n, const std::function<void(const std::string &, const uint8_t *, size_t)> &each) {
  while (n >= 8) {
    const size_t size = be(p, 4);
    if (size < 8 || size > n) { each("broken", p, 0); return; }
    each(std::string(reinterpret_cast<const char *>(p + 4), 4), p + 8, size - 8);
    p += size, n -= size;
  }
  if (n) each("broken", p, 0);
}

Movie parse(const TempFile &f) {
  Movie m;
  const uint64_t all = f.size();
  bool broken = false, moov = false;
  uint64_t media_from = 0, media_to = 0, delta_n = 0;
  for (uint64_t at = 0; at < all;) {
    const Bytes h = f.read(at, 16);
    if (h.size() < 8) return m;
    uint64_t size = be(h.data(), 4), head = 8;
    if (size == 1) size = be(h.data() + 8, 8), head = 16;
    if (size < head || at + size > all) return m;
    const std::string type(reinterpret_cast<const char *>(h.data() + 4), 4);
    if (at == 0 && type != "ftyp") return m;
    if (type == "mdat") media_from = at + head, media_to = at + size;
    if (type == "moov") {
      moov = true;
      const Bytes b = f.read(at + 8, size - 8);
      std::function<void(const std::string &, const uint8_t *, size_t)> each = [&](const std::string &t, const uint8_t *p, size_t n) {
        if (t == "broken") broken = true;
        if (t == "trak" || t == "mdia" || t == "minf" || t == "stbl") boxes(p, n, each);
        if (t == "mdhd") m.scale = static_cast<int>(be(p + 20, 4)), m.duration = be(p + 24, 8);
        if (t == "tkhd") m.shown_w = static_cast<double>(be(p + n - 8, 4)) / 65536;
        if (t == "stsd") boxes(p + 8, n - 8, each);
        if (t == "avc1") m.width = static_cast<int>(be(p + 24, 2)), m.height = static_cast<int>(be(p + 26, 2)), boxes(p + 78, n - 78, each);
        if (t == "avcC") m.avcc.assign(p, p + n);
        if (t == "pasp") m.par_w = static_cast<int>(be(p, 4)), m.par_h = static_cast<int>(be(p + 4, 4));
        if (t == "stts") for (size_t i = 0; i < be(p + 4, 4); i++) { const uint64_t k = be(p + 8 + 8 * i, 4); m.dur.insert(m.dur.end(), k, be(p + 12 + 8 * i, 4)), delta_n += k; }
        if (t == "stss") for (size_t i = 0; i < be(p + 4, 4); i++) m.keys.push_back(static_cast<uint32_t>(be(p + 8 + 4 * i, 4)));
        if (t == "stsz") for (size_t i = 0; i < be(p + 8, 4); i++) m.size.push_back(static_cast<uint32_t>(be(p + 12 + 4 * i, 4)));
        if (t == "co64") for (size_t i = 0; i < be(p + 4, 4); i++) m.at.push_back(be(p + 8 + 8 * i, 8));
        if (t == "stsc") broken |= be(p + 4, 4) != 1 || be(p + 8, 4) != 1 || be(p + 12, 4) != 1;  // (a chunk a sample)
      };
      boxes(b.data(), b.size(), each);
    }
    at += size;
  }
  m.ok = moov && !broken && m.at.size() == m.size.size() && delta_n == m.size.size();
  for (size_t i = 0; i < m.at.size() && m.ok; i++) m.ok = m.at[i] >= media_from && m.at[i] + m.size[i] <= media_to;
  return m;
}

const Bytes kSps = {0x67, 0x64, 0x00, 0x1e, 0xac, 0xd9}, kPps = {0x68, 0xeb, 0xe3, 0xcb};

// One picture as an encoder gives it: two units behind start codes, one of three and one of four bytes; its bytes tell k.
Bytes unit(int k, size_t n) {
  Bytes b = {0, 0, 0, 1, 0x65};
  for (size_t i = 0; i < n; i++) b.push_back(static_cast<uint8_t>(1 + (k * 7 + i) % 250));
  b.insert(b.end(), {0, 0, 1, 0x41, static_cast<uint8_t>(1 + k % 250), 0x80});
  return b;
}
Bytes stored(int k, size_t n) {
  Bytes b = unit(k, n), out;
  const uint32_t first = static_cast<uint32_t>(n + 1);
  for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<uint8_t>(first >> s));
  out.insert(out.end(), b.begin() + 4, b.begin() + 4 + first);
  out.insert(out.end(), {0, 0, 0, 3, 0x41, static_cast<uint8_t>(1 + k % 250), 0x80});
  return out;
}
size_t length(int k) { return 50 + static_cast<size_t>(k * 37 % 400); }

void record(TempFile &mp4, TempFile &index, int n, bool finish, uint64_t step = 1800) {
  Mp4Writer w(mp4.fd, index.fd, shape_of(720, 576, false));
  CHECK(w.begin(kSps, kPps));
  for (int k = 0; k < n; k++) CHECK(w.add(unit(k, length(k)), 5000 + static_cast<uint64_t>(k) * step, k % 50 == 0));
  if (finish) CHECK(finish_mp4(mp4.fd, index.fd).ok);
}

void a_finished_file_has_every_sample() {
  TempFile mp4, index;
  record(mp4, index, 120, true);
  const Movie m = parse(mp4);
  CHECK(m.ok && m.size.size() == 120);
  CHECK((m.keys == std::vector<uint32_t>{1, 51, 101}));
  CHECK(m.width == 720 && m.height == 576 && m.par_w == 16 && m.par_h == 15 && std::fabs(m.shown_w - 768) < 1);
  CHECK(m.scale == 90000 && m.duration == 120 * 1800);
  // avcC: version 1, the profile's three bytes, lengths of four bytes, one SPS, one PPS
  Bytes avcc = {1, 0x64, 0x00, 0x1e, 0xff, 0xe1, 0, 6};
  avcc.insert(avcc.end(), kSps.begin(), kSps.end());
  avcc.insert(avcc.end(), {1, 0, 4});
  avcc.insert(avcc.end(), kPps.begin(), kPps.end());
  CHECK(m.avcc.size() >= avcc.size() && std::equal(avcc.begin(), avcc.end(), m.avcc.begin()));
  for (int k = 0; k < 120 && m.ok; k++) CHECK(m.dur[k] == 1800 && mp4.read(m.at[k], m.size[k]) == stored(k, length(k)));
}

void the_shapes() {
  const VideoShape a = shape_of(720, 576, false), b = shape_of(720, 576, true), c = shape_of(720, 484, false), d = shape_of(720, 484, true);
  CHECK(a.par_w == 16 && a.par_h == 15 && b.par_w == 64 && b.par_h == 45);
  CHECK(c.par_w == 121 && c.par_h == 135 && d.par_w == 484 && d.par_h == 405);
}

// What finish_mp4() would end the video at is refused at once, and what came before is kept.
void a_picture_that_is_not_later_is_refused() {
  for (const uint64_t t : {uint64_t{3600}, uint64_t{1800}}) {
    TempFile mp4, index;
    Mp4Writer w(mp4.fd, index.fd, shape_of(720, 576, false));
    CHECK(w.begin(kSps, kPps));
    for (const uint64_t at : {0, 1800, 3600}) CHECK(w.add(unit(1, 60), at, at == 0));
    CHECK(!w.add(unit(1, 60), t, false) && w.error().find("order") != std::string::npos && !w.full());
    CHECK(!w.add(unit(1, 60), 9000, false));
    CHECK(finish_mp4(mp4.fd, index.fd).samples == 3);
  }
}
void a_picture_before_the_parameters_is_refused() {
  TempFile mp4, index;
  Mp4Writer w(mp4.fd, index.fd, shape_of(720, 576, false));
  CHECK(!w.add(unit(1, 60), 0, true) && w.error().find("parameters") != std::string::npos && mp4.size() == 0 && index.size() == 0);
}

void a_gap_is_kept() {
  TempFile mp4, index;
  Mp4Writer w(mp4.fd, index.fd, shape_of(720, 576, false));
  CHECK(w.begin(kSps, kPps));
  for (const uint64_t t : {0, 1800, 902700}) CHECK(w.add(unit(1, 60), t, true));
  CHECK(finish_mp4(mp4.fd, index.fd).ok);
  CHECK((parse(mp4).dur == std::vector<uint64_t>{1800, 900900, 900900}));
}

void killed_at_any_byte() {
  TempFile mp4, index;
  record(mp4, index, 60, false);
  const Bytes video = mp4.read(0, mp4.size()), idx = index.read(0, index.size());
  size_t head = idx.size() - 60 * 12, media = video.size();
  for (int k = 0; k < 60; k++) media -= stored(k, length(k)).size();
  // at 200 places by chance, and at each byte of the last picture
  const int last = static_cast<int>(stored(59, length(59)).size());
  Noise r{4242};
  for (int i = 0; i < 200 + last; i++) {
    const size_t cut_v = i >= 200 ? video.size() - static_cast<size_t>(i - 199) : static_cast<size_t>(r.uniform() * static_cast<double>(video.size() + 1)), cut_i = i >= 200 ? idx.size() : static_cast<size_t>(r.uniform() * static_cast<double>(idx.size() + 1));
    TempFile v, x;
    v.put(Bytes(video.begin(), video.begin() + static_cast<long>(cut_v)));
    x.put(Bytes(idx.begin(), idx.begin() + static_cast<long>(cut_i)));
    size_t whole = 0, end = media;
    while (whole < 60 && head + 12 * (whole + 1) <= cut_i && end + stored(static_cast<int>(whole), length(static_cast<int>(whole))).size() <= cut_v)
      end += stored(static_cast<int>(whole), length(static_cast<int>(whole))).size(), whole++;
    const Finished f = finish_mp4(v.fd, x.fd);
    const Movie m = parse(v);
    CHECK(f.samples == static_cast<int>(whole) && f.ok == (whole > 0));
    if (whole) CHECK(m.ok && m.size.size() == whole && std::fabs(f.seconds - static_cast<double>(whole) * 0.02) < (whole == 1 ? 1 : 1e-6));
    for (size_t k = 0; whole && m.ok && k < whole; k += 7) CHECK(v.read(m.at[k], m.size[k]) == stored(static_cast<int>(k), length(static_cast<int>(k))));
  }
}

// The battery went: the index says there were samples whose bytes never got to the disk, which reads as zeros there.
void samples_that_never_got_to_the_disk() {
  TempFile mp4, index;
  record(mp4, index, 60, false);
  Bytes video = mp4.read(0, mp4.size());
  size_t last = 0;
  for (int k = 50; k < 60; k++) last += stored(k, length(k)).size();
  std::fill(video.end() - static_cast<long>(last), video.end(), uint8_t{0});
  mp4.put(video);
  CHECK(finish_mp4(mp4.fd, index.fd).samples == 50 && parse(mp4).size.size() == 50);
}

// What was written long before the end is on the disk (the recorder syncs it every 2 s) and is not read again: finishing an
// hour must not take many seconds. So a fault there costs that picture, not all after it.
void only_the_end_is_looked_at() {
  TempFile mp4, index;
  record(mp4, index, 3000, false);  // a minute
  Bytes video = mp4.read(0, mp4.size());
  size_t from = video.size();
  for (int k = 100; k < 3000; k++) from -= stored(k, length(k)).size();
  std::fill_n(video.begin() + static_cast<long>(from), stored(100, length(100)).size(), uint8_t{0});
  mp4.put(video);
  CHECK(finish_mp4(mp4.fd, index.fd).samples == 3000);
}

// (0: remove it, -1: leave it for another time)
void a_video_without_its_index_is_not_nothing() {
  TempFile mp4, index, none;
  record(mp4, index, 60, true);
  CHECK(finish_killed(mp4.fd, -1) == -1);
  CHECK(finish_killed(none.fd, -1) == 0);
  CHECK(std::fabs(finish_killed(mp4.fd, index.fd) - 1.2) < 1e-6);
}

void finished_twice_is_the_same() {
  TempFile mp4, index;
  record(mp4, index, 60, true);
  const Bytes once = mp4.read(0, mp4.size());
  CHECK(finish_mp4(mp4.fd, index.fd).samples == 60);
  CHECK(mp4.read(0, mp4.size()) == once && mp4.size() == once.size());
}

// 80 pictures of 64 MB, their insides left as holes in the file, and a small one: over 5 GB, and nothing of it on the disk.
void past_4_GB() {
  TempFile mp4, index;
  record(mp4, index, 1, false);
  uint64_t end = mp4.size();
  constexpr uint32_t kBig = 64 << 20;
  const auto add = [&](const Bytes &b, uint32_t size, uint64_t pts) {
    CHECK(pwrite(mp4.fd, b.data(), b.size(), static_cast<off_t>(end)) == static_cast<ssize_t>(b.size()));
    end += size;
    uint8_t r[12];  // (as Mp4Writer writes the index)
    const uint32_t s = size | 0x80000000u;
    std::memcpy(r, &s, 4), std::memcpy(r + 4, &pts, 8);
    CHECK(write(index.fd, r, 12) == 12);
  };
  const uint32_t inside = kBig - 4;
  for (int k = 1; k <= 80; k++)
    add({static_cast<uint8_t>(inside >> 24), static_cast<uint8_t>(inside >> 16), static_cast<uint8_t>(inside >> 8), static_cast<uint8_t>(inside)}, kBig, 5000 + static_cast<uint64_t>(k) * 1800);
  add(stored(3, 60), static_cast<uint32_t>(stored(3, 60).size()), 5000 + 81 * 1800);
  CHECK(finish_mp4(mp4.fd, index.fd).samples == 82);
  const Movie m = parse(mp4);
  CHECK(m.ok && m.size.size() == 82 && m.at.back() > (uint64_t{1} << 32) && mp4.read(m.at.back(), m.size.back()) == stored(3, 60));
}

void a_full_disk_says_so() {
  const int full = open("/dev/full", O_RDWR);
  TempFile index;
  Mp4Writer w(full, index.fd, shape_of(720, 576, false));
  CHECK(!w.begin(kSps, kPps));
  CHECK(w.error().find("space") != std::string::npos && w.full());
  CHECK(!w.add(unit(0, 50), 0, true));
  close(full);
}

void it_goes_on_where_it_was() {
  TempFile mp4, index, whole, whole_index;
  record(whole, whole_index, 90, true);
  uint64_t video = 0, list = 0;
  {
    Mp4Writer w(mp4.fd, index.fd, shape_of(720, 576, false));
    CHECK(w.begin(kSps, kPps));
    for (int k = 0; k < 60; k++) {
      if (k == 40) video = w.bytes(), list = w.index_bytes();
      CHECK(w.add(unit(k, length(k)), 5000 + static_cast<uint64_t>(k) * 1800, k % 50 == 0));
    }
  }
  lseek(mp4.fd, 0, SEEK_SET), lseek(index.fd, 0, SEEK_SET);  // (as when they are opened again)
  Mp4Writer w(mp4.fd, index.fd, shape_of(720, 576, false));
  CHECK(w.resume(video, list) && w.bytes() == video && w.index_bytes() == list);
  for (int k = 40; k < 90; k++) CHECK(w.add(unit(k, length(k)), 5000 + static_cast<uint64_t>(k) * 1800, k % 50 == 0));
  CHECK(finish_mp4(mp4.fd, index.fd).samples == 90);
  CHECK(mp4.size() == whole.size() && mp4.read(0, mp4.size()) == whole.read(0, whole.size()));
  // more than there is
  CHECK(!w.resume(mp4.size() + 1, list) && !w.error().empty());
}

void its_parameters_are_compared() {
  TempFile mp4, index;
  record(mp4, index, 3, false);
  Bytes other = kSps;
  other[3]++;
  const Mp4Writer w(mp4.fd, index.fd, shape_of(720, 576, false)), wide(mp4.fd, index.fd, shape_of(720, 576, true));
  CHECK(w.begins_with(kSps, kPps) && !w.begins_with(other, kPps) && !w.begins_with(kSps, kSps) && !wide.begins_with(kSps, kPps));
}

constexpr TestCase kCases[] = {
    KP_CASE(a_finished_file_has_every_sample), KP_CASE(the_shapes), KP_CASE(a_gap_is_kept), KP_CASE(a_picture_that_is_not_later_is_refused), KP_CASE(a_picture_before_the_parameters_is_refused), KP_CASE(killed_at_any_byte),
    KP_CASE(samples_that_never_got_to_the_disk), KP_CASE(only_the_end_is_looked_at), KP_CASE(a_video_without_its_index_is_not_nothing), KP_CASE(finished_twice_is_the_same), KP_CASE(past_4_GB), KP_CASE(a_full_disk_says_so),
    KP_CASE(it_goes_on_where_it_was), KP_CASE(its_parameters_are_compared),
};
}  // namespace

int main(int argc, char **argv) {
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
