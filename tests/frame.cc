// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.frame;
namespace {
using namespace ib;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Frame check failed at line {}", at.line()));
}
template <class Error> void rejects(auto test) {
  try {
    test();
  } catch (const Error&) {
    return;
  }
  check(false);
}
using Data = Blocks<int, 4>;
struct Scene {
  Data points;
  int camera{};
};
void snapshots() {
  Publisher<Scene> scene({Data({1, 2, 3, 4, 5, 6, 7, 8, 9}), 2});
  auto old = scene.acquire();
  auto now = scene.modify([](Scene& draft) {
    draft.points.modify(3, 2, [](auto, int x) { return x * 10; });
    draft.camera = 3;
  });
  const auto& a = old.get().points;
  const auto& b = now.get().points;
  check(a.block(0).values()[3] == 4 && b.block(0).values()[3] == 40);
  check(a.block(1).values()[0] == 5 && b.block(1).values()[0] == 50);
  check(a.block(2) == b.block(2) && a.block(0) != b.block(0));
  check(old.get().camera == 2 && now.get().camera == 3 && now.revision() == 1);
  check(b.revision() == 1 && b.block(0).revision() == 1 && b.block(2).revision() == 0);
  auto copy = b;
  copy.modify(9, 0, [](auto, int x) { return x; });
  check(copy.revision() == 1);
  rejects<std::out_of_range>(
      [&] { copy.modify(1, std::numeric_limits<std::size_t>::max(), [](auto, int x) { return x; }); });
  rejects<int>([&] {
    copy.modify(2, 7, [](auto i, int x) {
      if (i == 8)
        throw 42;
      return x + 9;
    });
  });
  check(copy.revision() == 1 && copy.block(0) == b.block(0));
  rejects<int>([&] {
    scene.modify([](Scene& draft) {
      draft.camera = 99;
      throw 1;
    });
  });
  check(scene.acquire().revision() == 1);
}
enum class Port { data, camera, a, b, c, d, shared, left, right };
using enum Port;
int load(From<data, Data::Block> points) {
  return std::accumulate(points.value.values().begin(), points.value.values().end(), 0);
}
template <Port P> int step(From<P, int> prev) {
  return prev.value + 1;
}
int combine(From<c, int> prev, From<camera, int> view) {
  return prev.value + view.value;
}
int result(From<shared, int> base, From<camera, int> view) {
  return base.value - view.value;
}
using Sources = Inputs<From<data, Data::Block>, From<camera, int>>;
using A = Node<a, load>;
using B = Node<b, step<a>>;
using C = Node<c, step<b>>;
using D = Node<d, combine>;
using Chain = FrameGraph<Sources, D, A, B, C>;
static_assert(Chain::layout.slots == 3 && Chain::layout.waves == 4);
static_assert(Chain::layout.storage[1] == Chain::layout.storage[3]);
static_assert(Chain::layout.storage[1] != Chain::layout.storage[2]);
using Dedicated = FrameGraph<Sources, Store<A, Lifetime::transient, true>, B, C, D>;
static_assert(Dedicated::layout.slots == 4);
using Cached = FrameGraph<Sources, A, B, Store<C, Lifetime::prefer_cache>, D>;
static_assert(Cached::layout.retained[2]);
using Branches = FrameGraph<Sources, Node<left, step<shared>>, Node<right, result>, Node<shared, load>>;
static_assert(Branches::layout.retained[2] && Branches::layout.level[0] == Branches::layout.level[1]);
void evaluate(auto& graph, SnapshotHandle<Scene> scene) {
  graph.evaluate(
      scene, [](const Scene& s) { return s.points.count(); },
      [](const Scene& s, auto i) { return std::tuple{s.points.block(i), s.camera}; });
}
void incremental(int width) {
  Publisher<Scene> scene({Data({1, 2, 3, 4, 5, 6, 7, 8, 9}), 2});
  auto old = scene.acquire();
  Chain chain(width);
  Cached cached(width);
  Branches branches(width);
  rejects<std::logic_error>([&] { chain.get<d>(); });
  evaluate(chain, old);
  evaluate(cached, old);
  evaluate(branches, old);
  check(chain.get<d>() == 14 && chain.get<d>(2) == 13);
  check(branches.get<left>() == 11 && branches.get<right>() == 8);
  evaluate(chain, old);
  check(chain.revision<d>() == 1);
  auto next = scene.modify([](Scene& s) { s.camera = 7; });
  evaluate(chain, next);
  evaluate(cached, next);
  evaluate(branches, next);
  check(chain.get<d>() == 19 && cached.get<d>() == 19);
  check(chain.revision<a>() == 2 && cached.revision<a>() == 1);
  check(branches.revision<left>() == 1 && branches.revision<right>() == 2 && branches.revision<shared>() == 1);
  auto edited = scene.modify([](Scene& s) { s.points.modify(4, 1, [](auto, int) { return 21; }); });
  evaluate(chain, edited);
  check(chain.get<d>(1) == 51 && chain.revision<d>(1) == 3);
  check(chain.revision<d>(0) == 2 && chain.revision<d>(2) == 2);
  evaluate(chain, old);
  check(chain.get<d>(1) == 30);
  auto empty = scene.modify([](Scene& s) { s.points = Data{}; });
  evaluate(chain, empty);
  rejects<std::out_of_range>([&] { chain.get<d>(); });
  evaluate(chain, edited);
  check(chain.get<d>(1) == 51);
}
int fail(From<data, Data::Block> points) {
  if (points.value.values()[0] < 0)
    throw std::domain_error("Negative input");
  return load(points);
}
void retry(int width) {
  FrameGraph<Sources, Node<d, fail>> graph(width);
  Publisher<Scene> scene({Data({1, 2, 3, 4, -1, 2, 3, 4, 2}), 1});
  rejects<std::domain_error>([&] { evaluate(graph, scene.acquire()); });
  rejects<std::logic_error>([&] { graph.get<d>(); });
  evaluate(graph, scene.modify([](Scene& s) { s.points.modify(4, 1, [](auto, int) { return 1; }); }));
  check(graph.get<d>() == 10 && graph.get<d>(1) == 10 && graph.get<d>(2) == 2);
}
#ifndef IB_SINGLE_THREAD
std::binary_semaphore entered{0}, resume{0};
int pause_read(From<data, Data::Block> points, From<camera, int> view) {
  if (points.value.values().front() == 1) {
    entered.release();
    resume.acquire();
  }
  return load(points) + view.value;
}
void concurrent() {
  Publisher<Scene> scene({Data({1, 2, 3, 4, 5, 6, 7, 8}), 2});
  FrameGraph<Sources, Node<d, pause_read>> graph(2);
  std::thread render([&] { evaluate(graph, scene.acquire()); });
  entered.acquire();
  auto latest = scene.modify([](Scene& draft) {
    draft.points.modify(0, 8, [](auto, int x) { return 2 * x; });
    draft.camera = 10;
  });
  resume.release();
  render.join();
  check(graph.get<d>() == 12 && graph.get<d>(1) == 28);
  evaluate(graph, latest);
  check(graph.get<d>() == 30 && graph.get<d>(1) == 62);
}

// No task may see the scratch slot of a sibling in the same wave.
std::barrier rendezvous{2};
int paired(From<camera, int> view) {
  rendezvous.arrive_and_wait();
  return view.value;
}
int add(From<a, int> x, From<b, int> y) {
  return x.value + y.value;
}
void parallel() {
  using Pair = FrameGraph<Inputs<From<camera, int>>, Node<a, paired>, Node<b, paired>, Node<d, add>>;
  static_assert(Pair::layout.slots == 3);
  Pair original(2);
  Pair graph(std::move(original));
  for (auto i : std::views::iota(1, 301)) {
    graph.evaluate({i});
    check(graph.get<d>() == 2 * i);
  }
}
#endif
} // namespace
int main() {
#ifndef IB_SINGLE_THREAD
  parallel();
  concurrent();
  incremental(3);
  retry(3);
#endif
  snapshots();
  incremental(1);
  retry(1);
  std::puts("Snapshots, storage reuse and incremental evaluation OK");
}
