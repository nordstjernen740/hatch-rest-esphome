#pragma once

// One independently readable piece of the start of a sound. No audio task, decoder or open handle survives
// a request. Only library files, never a URL supplied by the browser. Offset counts preview bytes.
#include "local_library.h"
#include <cstdio>
#include <cstring>
#include <memory>

namespace esphome::sd_cache::preview {
constexpr unsigned PIECE = 3000;  // 4000 base64 characters, including the JSON wrapper still fits the HA action
constexpr unsigned MAX_BYTES = 96000;
constexpr unsigned SECONDS = 5;

// G.711 mu-law preserves quiet samples better than linear eight-bit PCM.
inline uint8_t encode(int sample) {
  unsigned magnitude = std::min(std::abs(sample), 32635) + 132;
  unsigned exponent = 0;
  for (unsigned n = magnitude >> 8; n; n >>= 1) ++exponent;
  return uint8_t((sample < 0 ? 0x7f : 0xff) ^ (exponent << 4) ^ ((magnitude >> (exponent + 3)) & 15));
}
inline uint16_t le16(const uint8_t *p) { return p[0] | unsigned(p[1]) << 8; }
inline uint32_t le32(const uint8_t *p) { return le16(p) | uint32_t(le16(p + 2)) << 16; }

inline bool read(const std::string &base, const std::string &uri, unsigned offset, std::string &data, unsigned &rate, bool &more) {
  const auto path = library::uri_path(uri);
  if (path.empty() || offset >= MAX_BYTES || offset % PIECE) return false;
  const auto type = audio_ext::kind_of(path);
  if (type != audio_ext::Kind::WAV && type != audio_ext::Kind::MP3) return false;
  const auto close_file = [](FILE *fp) { fclose(fp); };
  std::unique_ptr<FILE, decltype(close_file)> file(fopen((base + path).c_str(), "rb"), close_file);
  if (!file) return false;
  FILE *f = file.get();
  uint8_t h[24];
  if (fread(h, 1, 12, f) != 12) return false;
  if (type == audio_ext::Kind::MP3) {
    // Skip ID3v2, including embedded artwork. The browser decodes a bounded prefix of the MP3.
    unsigned skip = 0;
    if (!memcmp(h, "ID3", 3)) {
      for (int i = 6; i < 10; ++i) {
        if (h[i] & 128) return false;
        skip = (skip << 7) | h[i];
      }
      skip += 10;
    }
    if (fseek(f, skip + offset, SEEK_SET)) return false;
    data.resize(PIECE);
    data.resize(fread(data.data(), 1, PIECE, f));
    rate = 0;
    more = offset + data.size() < MAX_BYTES && data.size() == PIECE && fgetc(f) != EOF;
    return !data.empty() && !ferror(f);
  }

  if (memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return false;
  unsigned channels = 0, hz = 0, start = 12, size = 0;
  for (unsigned i = 0; i < 24 && start < 65536; ++i) {
    if (fseek(f, start, SEEK_SET) || fread(h, 1, 8, f) != 8) return false;
    start += 8;
    const auto bytes = le32(h + 4);
    if (!memcmp(h, "data", 4)) {
      size = bytes;
      break;
    }
    if (bytes > 65536) return false;
    if (!memcmp(h, "fmt ", 4)) {
      if (bytes < 16 || fread(h, 1, 16, f) != 16 || le16(h) != 1 || le16(h + 14) != 16) return false;
      channels = le16(h + 2);
      hz = le32(h + 4);
    }
    start += bytes + (bytes & 1);
  }
  if (!size || channels < 1 || channels > 2 || hz < 8000 || hz > 48000) return false;
  // Average complete groups of frames into one mono sample. Bound work and scratch space per main-loop pass.
  const unsigned step = std::max(1u, (hz + 6000) / 12000);
  const unsigned stride = step * channels * 2;
  rate = hz / step;
  const unsigned total = std::min(size / stride, SECONDS * rate);
  if (offset >= total || fseek(f, start + offset * stride, SEEK_SET)) return false;
  const unsigned count = std::min(PIECE, total - offset);
  more = offset + count < total;
  data.resize(count);
  std::unique_ptr<uint8_t[]> buf(new (std::nothrow) uint8_t[2048]);
  if (!buf) return false;
  for (unsigned at = 0; at < count;) {
    const unsigned n = std::min(2048u / stride, count - at);
    if (fread(buf.get(), stride, n, f) != n) return false;
    for (unsigned i = 0; i < n; ++i) {
      int sum = 0;
      for (unsigned j = 0; j < stride; j += 2) sum += int16_t(le16(buf.get() + i * stride + j));
      data[at++] = char(encode(sum / int(stride / 2)));
    }
  }
  return true;
}
}  // namespace esphome::sd_cache::preview
