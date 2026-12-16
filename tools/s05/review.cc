// SPDX-License-Identifier: AGPL-3.0-only
#include <cstdio>
import std;
import inbetween.illustration;

int main(int argc, char** argv) try {
  using namespace ib::illustration;
  if (argc != 2 && argc != 3)
    throw std::invalid_argument("review SUIT [FRAME] < sewn-stream > rgb24");
  std::ifstream input(argv[1], std::ios::binary);
  auto take = load_take(input);
  auto first = take.first, count = int(take.track.size());
  auto legs = load_legs("examples/wardrobe", first, count);
  auto k = argc == 3 ? std::stoi(argv[2]) : first;
  require(k >= first && k < first + count, "Frame outside action");
  auto sample = read_sample(std::cin);
  Scene scene(std::move(take), sample, load_patterns("examples/sewn"));
  std::println(stderr, "frame,self,lower,upper");
  int last = argc == 3 ? k : first + count - 1;
  for (; k <= last; k++) {
    auto frame = scene.evaluate(scene.action(k), k, sample, legs[k - first], .10 + .10 * ramp(first, first + 26, k));
    auto& mesh = frame.garment;
    std::println(stderr, "{},{},{},{}", k, mesh.self, mesh.lower, mesh.upper);
    std::array views{scene.draw(frame, {47}), scene.draw(frame, {92})};
    for (int y = 0; y < 800; y++)
      for (auto& view : views)
        if (std::fwrite(view.data() + 3 * (760 * y + 28), 3, 704, stdout) != 704)
          throw std::runtime_error("Output closed");
    if (k < last)
      sample = read_sample(std::cin);
  }
  return std::fflush(stdout) == 0 ? 0 : 1;
} catch (const std::exception& e) {
  std::println(stderr, "{}", e.what());
  return 1;
}
