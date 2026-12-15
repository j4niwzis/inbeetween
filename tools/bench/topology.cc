// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.binding;

namespace {
using namespace ib::geo;
struct Scratch : std::pmr::memory_resource {
  std::size_t active{}, peak{}, total{}, allocations{};
  void* do_allocate(std::size_t bytes, std::size_t alignment) override {
    auto* p = std::pmr::new_delete_resource()->allocate(bytes, alignment);
    active += bytes;
    peak = std::max(peak, active);
    total += bytes;
    ++allocations;
    return p;
  }
  void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
    active -= bytes;
    std::pmr::new_delete_resource()->deallocate(p, bytes, alignment);
  }
  bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override { return this == &other; }
};
std::string peak_rss() {
  std::ifstream status("/proc/self/status");
  for (std::string line; std::getline(status, line);)
    if (line.starts_with("VmHWM:"))
      return line;
  return "Peak RSS unavailable";
}
void measure(unsigned n) {
  using Host = Index<Cell<Body, 3>>;
  const auto vertices = (n + 1) * (n + 1), count = 2 * n * n;
  Scratch scratch;
  Geometry<Body> source;
  Geometry<Render> target;
  source.positions = Positions<Body>(vertices);
  target.positions = Positions<Render>(count);
  source.ids.reserve(vertices);
  source.triangles.reserve(count);
  target.ids.reserve(count);
  Attribute<Vertex<Render>, Host> hosts(count);
  for (auto i : source.positions.indices()) {
    source.ids.append({i.value});
    source.positions.set(i, {{double(i.value % (n + 1)) / n, double(i.value / (n + 1)) / n, 0}});
  }
  auto add = [&](unsigned a, unsigned b, unsigned c) {
    auto i = static_cast<unsigned>(source.triangles.size());
    source.triangles.append({{i}, {{{a}, {b}, {c}}}});
    target.ids.append({i});
    const auto& p = source.positions;
    target.positions.set({i}, {(p[{a}].xyz + p[{b}].xyz + p[{c}].xyz) * (1. / 3)});
    hosts[{i}] = {i};
  };
  for (auto y : std::views::iota(0u, n))
    for (auto x : std::views::iota(0u, n)) {
      auto a = y * (n + 1) + x;
      add(a, a + 1, a + n + 1);
      add(a + n + 2, a + n + 1, a + 1);
    }
  Rest<Body> body({1, 1}, std::move(source), &scratch);
  Rest<Render> render({2, 1}, std::move(target), &scratch);
  Binding<Body, Render, 3> binding(body, render, hosts);
  auto host_bytes = hosts.bytes();
  hosts = {};
  if (scratch.active)
    throw std::logic_error("Validation scratch escaped");
  Pose<Body> pose(body);
  Pose<Render> output(render);
  Attribute<Vertex<Body>, Vector> forces(vertices);
  auto resident = body.geometry().bytes() + render.geometry().bytes() + pose.positions().bytes() +
                  output.positions().bytes() + forces.bytes() + binding.bytes();
  for (auto i : pose.positions().indices()) {
    auto p = body.geometry().positions[i].xyz;
    pose.set(i, {{p.x, p.y, .3 * p.x + .2 * p.y}});
  }
  binding.update(pose, output);
  for (auto i : output.positions().indices()) {
    const auto p = output.positions()[i].xyz;
    if (std::abs(p.z - .3 * p.x - .2 * p.y) > 1.e-11)
      throw std::logic_error("Transfer failed");
    binding.scatter(pose, output, i, {0, 0, -1}, forces);
  }
  double total = 0;
  for (auto i : forces.indices())
    total += forces[i].z;
  if (std::abs(total + double(count)) > 1.e-7)
    throw std::logic_error("Load imbalance");
  std::cout << std::format(
      "{}x{} cells, {} source vertices, {} render vertices\n"
      "resident payload {} B, host scratch {} B, validation scratch {} allocations, {} B cumulative, {} B peak\n{}\n",
      n, n, vertices, count, resident, host_bytes, scratch.allocations, scratch.total, scratch.peak, peak_rss());
}
} // namespace
int main(int argc, char** argv) {
  if (argc != 2)
    return 2;
  unsigned n{};
  std::string_view input(argv[1]);
  auto [end, error] = std::from_chars(input.data(), input.data() + input.size(), n);
  if (error != std::errc{} || end != input.data() + input.size() || n < 1 || n > 1024)
    return 2;
  measure(n);
}
