// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.history;

namespace {
using namespace ib;
namespace fs = std::filesystem;
enum class Id { anchor, spring };
using enum Id;
constexpr SceneTime at(int tenth) {
  return {Rational(tenth, 10)};
}
void check(bool valid, std::source_location loc = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("History check failed at line {}", loc.line()));
}
struct State {
  double x{}, velocity{}, multiplier{};
  std::uint64_t cursor{}, random{7};
  bool operator==(const State&) const = default;
};
struct Curve {
  double peak;
  static constexpr std::array keys{at(0), at(5), at(8), at(10)};
  static constexpr Rational horizon{1, 10};
};

double drive(Step step, Previous<anchor, double>, const Curve& curve) {
  const auto t = step.time.seconds + Curve::horizon;
  if (t < Curve::keys[1].seconds)
    return 0.;
  const auto u = (t - Curve::keys[1].seconds) / (Curve::keys[2].seconds - Curve::keys[1].seconds);
  return curve.peak * std::clamp(u.value(), 0., 1.);
}

State move(Step step, Previous<spring, State> prior, Held<anchor, double> point) {
  auto s = prior.value;
  auto dt = step.seconds_per_step.value();
  s.random = s.random * 6364136223846793005ull + 1;
  if (step.index.value % 17 == 0)
    ++s.cursor;
  s.multiplier = .4 * s.multiplier + point.value - s.x;
  s.velocity += dt * (s.multiplier + .001 * double(s.random % 31) + .002 * double(s.cursor));
  s.x += dt * s.velocity;
  return s;
}

using Values = std::tuple<double, State>;
struct Codec {
  static constexpr std::uint64_t schema = 1;
  static void write(CheckpointWriter& out, const Values& values) {
    const auto& [x, s] = values;
    out.real(x);
    out.real(s.x);
    out.real(s.velocity);
    out.real(s.multiplier);
    out.word(s.cursor);
    out.word(s.random);
  }
  static Values read(CheckpointReader& in) {
    const auto x = in.real();
    return {x, State{in.real(), in.real(), in.real(), in.word(), in.word()}};
  }
};
auto setup(HistoryBudget budget, double peak = 1.) {
  return make_history<Codec>(std::move(budget), Driver<anchor, drive>{Rate(120), 0., {peak}, Curve::horizon},
                             Group<spring, move>{Rate(240), {}});
}
auto cold(SceneTime t, double peak = 1.) {
  return setup({0, 0, 24, {}}, peak).seek(t);
}
void equal(const auto& a, const auto& b) {
  check(a.snapshot.revision() == b.snapshot.revision());
  const auto& x = a.snapshot.get();
  const auto& y = b.snapshot.get();
  check(x.time == y.time && x.values == y.values);
  for (auto i : std::views::iota(0u, x.clocks.size())) {
    check(x.clocks[i].time == y.clocks[i].time && x.clocks[i].step.value == y.clocks[i].step.value);
  }
}
void edits() {
  auto base = setup({8192, 0, 24, {}});
  const auto end = base.seek(at(10));
  check(end.source == RestoreSource::initial && end.replayed == 240);
  auto back = base.seek(at(6));
  check(back.source == RestoreSource::memory && back.replayed == 0);
  equal(back, cold(at(6)));
  auto between = base.seek({Rational(67, 100)});
  check(between.replayed == 16 && between.from == at(6));
  equal(between, cold({Rational(67, 100)}));
  auto camera_edit = base;
  check(camera_edit.seek(at(10)).replayed == 0);
  auto edited = base.fork<anchor>(InputChange::key(Curve::keys, 2), Curve{3.});
  // The key at .8 changes the segment from .5. The driver reads .1 ahead.
  auto changed = edited.seek(at(10));
  check(changed.from == at(3) && changed.replayed == 168);
  equal(changed, cold(at(10), 3.));
  check(changed.snapshot.get().get<spring>() != end.snapshot.get().get<spring>());
  auto undo = base.seek(at(10));
  check(undo.replayed == 0);
  equal(undo, end);
  auto sibling = base.fork<anchor>(InputChange::key(Curve::keys, 2), Curve{-1.});
  equal(sibling.seek(at(7)), cold(at(7), -1.));
  check(edited.seek(at(7)).replayed == 0);
  auto nested = edited.fork<anchor>({at(1)}, Curve{4.});
  auto start = nested.seek(at(8));
  check(start.from == at(0));
  equal(start, cold(at(8), 4.));
  equal(edited.seek(at(8)), cold(at(8), 3.));
  equal(base.seek(at(8)), cold(at(8)));
}

void eviction(const fs::path& dir) {
  const auto size = [] {
    auto trial = setup({1024, 0, 24, {}});
    trial.seek(at(1));
    return trial.usage().ram_bytes;
  }();
  check(size > 0);
  auto run = setup({size, 2 * size, 24, dir});
  auto pinned = run.seek(at(1));
  auto end = run.seek(at(10));
  const auto usage = run.usage();
  check(usage.ram_bytes == size && usage.disk_bytes == 2 * size && usage.entries == 3);
  check(usage.write_failures == 0);
  auto warm = run.seek(at(9));
  check(warm.source == RestoreSource::disk && warm.replayed == 0);
  equal(warm, cold(at(9)));
  // Replace the newest disk entry with a valid checkpoint from a different instant.
  fs::copy_file(dir / "8.ibc", dir / "9.ibc", fs::copy_options::overwrite_existing);
  auto recovered = run.seek(at(9));
  check(recovered.from == at(8) && recovered.replayed == 24);
  check(run.usage().rejected == 1);
  equal(recovered, warm);
  for (const auto& file : fs::directory_iterator(dir))
    fs::resize_file(file.path(), 3);
  auto restart = run.seek(at(8));
  check(restart.source == RestoreSource::initial && run.usage().rejected >= 2);
  equal(restart, cold(at(8)));
  equal(pinned, cold(at(1)));
  equal(end, cold(at(10)));
  check(run.usage().ram_bytes <= size && run.usage().disk_bytes <= 2 * size);
}

void interleaved(const fs::path& dir) {
  auto original = setup({0, 1024, 17, dir});
  auto changed = original.fork<anchor>(InputChange::key(Curve::keys, 2), Curve{-2.});
  // The checkpoint period and the presentation clock are deliberately coprime.
  auto pinned = original.seek(at(10));
  auto warm = original.seek(at(10));
  check(warm.source == RestoreSource::disk && warm.replayed == 2);
  for (int i : std::views::iota(0, 100)) {
    const auto t = frame_time({(i * 37) % 101}, Rate(100));
    const auto& branch = i % 2 ? original : changed;
    equal(branch.seek(t), cold(t, i % 2 ? 1. : -2.));
    const auto usage = branch.usage();
    check(usage.ram_bytes == 0 && usage.disk_bytes <= 1024 && usage.write_failures == 0);
  }
  equal(pinned, cold(at(10)));
}

struct RejectLate : Codec {
  static Values read(CheckpointReader& in) {
    auto values = Codec::read(in);
    if (std::get<1>(values).cursor >= 12)
      throw std::invalid_argument("Obsolete event encoding");
    return values;
  }
};
void incompatible() {
  auto run = make_history<RejectLate>({8192, 0, 24, {}}, Driver<anchor, drive>{Rate(120), 0., {1.}, Curve::horizon},
                                      Group<spring, move>{Rate(240), {}});
  auto end = run.seek(at(10));
  auto from_older = run.seek(at(10));
  check(from_older.from == at(8) && run.usage().rejected == 2);
  equal(end, from_older);
}
void no_room() {
  auto small = setup({1, 0, 1, {}});
  equal(small.seek(at(10)), cold(at(10)));
  check(small.usage().entries == 0);
  try {
    (void)small.seek(at(-1));
    check(false);
  } catch (const std::out_of_range&) {
  }
  try {
    (void)setup({0, 0, 0, {}});
    check(false);
  } catch (const std::invalid_argument&) {
  }
}
} // namespace
int main() {
  edits();
  incompatible();
  no_room();
  auto dir = fs::temp_directory_path() /
             std::format("ib-test-{}", std::chrono::steady_clock::now().time_since_epoch().count());
  interleaved(dir);
  check(!fs::exists(dir));
  eviction(dir);
  check(!fs::exists(dir));
  std::puts("Cold and warm replay, key edits, forks, undo, bounded spill, corruption and pinned snapshots OK");
}
