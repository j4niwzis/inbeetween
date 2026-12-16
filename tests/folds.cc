// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.folds;

namespace {
using namespace ib::folds;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Fold check failed at {}", at.line()));
}
void channel(float sign, Vector along, Vector across, Vector up) {
  constexpr unsigned size = 17;
  std::vector<Vector> points, normals;
  std::vector<std::vector<unsigned>> neighbours(size * size);
  std::vector<Ridge> ridges(size * size);
  std::vector<Sample> samples(size * size);
  for (int j = 0; j < int(size); j++) {
    for (int i = 0; i < int(size); i++) {
      int id = j * size + i;
      float x = .005f * (i - 8);
      float depth = sign * .004f * std::exp(-x * x / .0002f);
      points.push_back(across * x + along * (.005f * j) - up * depth);
      normals.push_back(unit(up - across * (10000 * x * depth)));
      for (int a : {-1, 0, 1})
        for (int b : {-1, 0, 1})
          if ((a || b) && unsigned(i + a) < size && unsigned(j + b) < size)
            neighbours[id].push_back(id + a + b * int(size));
    }
  }
  analyze(points, normals, neighbours, ridges, samples);
  constexpr unsigned center = (size * size) / 2;
  for (auto s : samples) {
    auto mark = style(s);
    check(std::isfinite(mark.ink) && std::isfinite(mark.shadow) && std::isfinite(mark.light));
    if (sign == 0)
      check(mark.ink == 0 && mark.shadow == 0 && mark.light == 0);
  }
  if (sign > 0) {
    check(style(samples[center]).ink > .95f);
    check(style(samples[center + 1]).ink < .05f);
    check(std::abs(dot(across, ridges[center].direction)) > .99f);
    auto before = triangle(ridges, samples, center, center + size, center - 1)(.4f, .4f, .2f);
    ridges[center + size].direction = ridges[center + size].direction * -1;
    samples[center + size].slope *= -1;
    auto after = triangle(ridges, samples, center, center + size, center - 1)(.4f, .4f, .2f);
    check(before.ink == after.ink);
  } else
    check(style(samples[center]).ink == 0);
}
} // namespace
int main() {
  check(style(Profile{}.solve()).ink == 0);
  check(Patch({0, 0, 1}).solve().curvature == 0);
  for (float sign : {-1.f, 0.f, 1.f}) {
    channel(sign, {0, 1, 0}, {1, 0, 0}, {0, 0, 1});
    channel(sign, {.6f, .8f, 0}, {-.8f, .6f, 0}, {0, 0, 1});
    channel(sign, {1, 0, 0}, {0, .8f, .6f}, {0, -.6f, .8f});
  }
}
