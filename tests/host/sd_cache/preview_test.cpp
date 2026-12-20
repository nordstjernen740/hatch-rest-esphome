#include "preview.h"
#include <cassert>
#include <fstream>
#include <iostream>

// The fixture directory contains a stereo WAV, a short mono WAV and an MP3 with a large cover.
int main(int argc, char **argv) {
  assert(argc == 2);
  const std::string root = argv[1];
  std::string data;
  bool more = false;
  unsigned rate = 0;
  auto read = [&](const std::string &name, unsigned offset = 0) {
    return esphome::sd_cache::preview::read(root, "hatch-library:///Sleep_Sounds/" + name, offset, data, rate, more);
  };
  assert(!read("../test.wav") && !read("bad.wav") && !read("empty.wav") && !read("missing.wav"));
  assert(!read("stereo.wav", 1) && !read("stereo.wav", 96000));
  unsigned n = 0;
  do {
    assert(read("stereo.wav", n) && rate == 11025 && data.size() <= 3000);
    for (unsigned char sample : data) assert(sample == 255);  // equal and opposite stereo samples
    n += data.size();
  } while (more);
  assert(n == 5 * rate);
  assert(read("mono.wav") && !more && rate == 16000 && data.size() == 1000);
  assert(uint8_t(data[0]) == 128 && uint8_t(data[1]) == 0);
  assert(read("music.mp3") && !rate && more && data == std::string(3000, 'a'));
  assert(read("music.mp3", 3000) && !more && data == "end");
  std::cout << "preview OK\n";
}
