// SPDX-License-Identifier: AGPL-3.0-only
#include <cstdio>
import std;
import inbetween.sewn_action;

namespace {
using namespace ib::direction;
struct Sayeon {};
struct Trousers {};
struct ThreeQuarter {};
struct Front {};

consteval auto squat() {
  return scene(character<Sayeon>(animation(397, 468, 22), eyelids(397, 423, .10, .20),
                                 garment<Trousers>(simulation(132), folds({.cuff_radius = .079, .cuff_lift = .010}))),
               camera<ThreeQuarter>(Degrees{47}), camera<Front>(Degrees{92}));
}
inline constexpr auto shot = squat();
inline constexpr auto plan = compile<shot>();

struct Stream {
  std::istream& input;
  int next;
  std::vector<ib::drape::Legs> legs;
  Fit read(int k) {
    if (k != next)
      throw std::invalid_argument("Expected the next solver sample");
    auto sample = ib::illustration::read_sample(input);
    ++next;
    return {std::move(sample), legs.at(k - shot.subject.clip.first)};
  }
};
void output(const auto& player) {
  auto& left = player.template pixels<ThreeQuarter>();
  auto& right = player.template pixels<Front>();
  for (int y = 0; y < 800; y++)
    for (auto view : {&left, &right})
      if (std::fwrite(view->data() + 3 * (760 * y + 28), 3, 704, stdout) != 704)
        throw std::runtime_error("Output closed");
}
void play(ib::illustration::Take take, auto feed, int first, int last) {
  auto player = plan.bind(std::move(take), std::move(feed), ib::illustration::load_patterns("examples/sewn"));
  std::println(stderr, "frame,self,lower,upper");
  for (int k = first; k <= last; ++k) {
    player.evaluate(k);
    auto& mesh = player.garment();
    std::println(stderr, "{},{},{},{}", k, mesh.self, mesh.lower, mesh.upper);
    output(player);
  }
}
} // namespace
int main(int argc, char** argv) try {
  bool live = (argc == 5 || argc == 6) && std::string_view(argv[2]) == "--live";
  if (!live && argc != 2 && argc != 3)
    throw std::invalid_argument("review SUIT [--live CUT FOOTWEAR] [FRAME]");
  std::ifstream input(argv[1], std::ios::binary);
  auto take = ib::illustration::load_take(input);
  constexpr auto clip = shot.subject.clip;
  bool single = argc == (live ? 6 : 3);
  int first = single ? std::stoi(argv[argc - 1]) : clip.first;
  if (first < clip.first || first > clip.last)
    throw std::invalid_argument("Frame outside clip");
  if (live) {
    std::ifstream left("examples/wardrobe/Lleg.txt"), right("examples/wardrobe/Rleg.txt"),
        axes("examples/sewn/pose.txt"), cut(argv[3]), boots(argv[4]);
    play(std::move(take), SewnAction(shot, left, right, axes, cut, &boots), first, single ? first : clip.last);
  } else {
    auto legs = ib::illustration::load_legs("examples/wardrobe", clip.first, clip.last - clip.first + 1);
    play(std::move(take), Stream{std::cin, first, std::move(legs)}, first, single ? first : clip.last);
  }
  return std::fflush(stdout) == 0 ? 0 : 1;
} catch (const std::exception& e) {
  std::println(stderr, "{}", e.what());
  return 1;
}
