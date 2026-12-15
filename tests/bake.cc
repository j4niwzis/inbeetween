// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.arm;
import inbetween.bake_study;
import inbetween.history;
import inbetween.math;

namespace {
using namespace ib;
using namespace ib::bake;
namespace fs = std::filesystem;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Bake check failed at line {}", at.line()));
}
void rejects(auto f, std::source_location at = std::source_location::current()) {
  try {
    f();
  } catch (const std::invalid_argument&) {
    return;
  }
  check(false, at);
}
#ifdef IB_SINGLE_THREAD
constexpr int workers = 1;
#else
constexpr int workers = 4;
#endif

struct Fixture {
  study::History history;
  mutable std::atomic<std::uint64_t> steps{};
  bool flip;
};

Surface evaluate(const Fixture& s, Request request) {
  auto result = s.history.seek(request.source);
  s.steps.fetch_add(result.replayed, std::memory_order_relaxed);
  const auto& spring = result.snapshot.get().get<study::Id::elbow>();
  const float a = static_cast<float>(spring.angle);
  Surface frame;
  frame.mesh.vertices = {
      {{0, 0, 0}, {0, 0, 1}}, {{1, 0, 0}, {0, 0, 1}}, {{0, 1, a}, {0, 0, 1}}, {{1, 1, a}, {0, 0, 1}}};
  frame.mesh.faces = {{0, 1, 2, 3, 1}};
  frame.contacts = {{request.time, 2, 71, {a, 0, 1}}, {request.time, 1, 52, {0, 0, 0}}};
  if (s.flip)
    std::ranges::reverse(frame.contacts);
  return frame;
}

void replay() {
  auto key = study::key_of("fixture");
  key.rate = Rate(24000, 1001);
  key.map = {{Rational(1, 8)}, Rational(3, 4)};
  const Fixture cold{study::history_of(0), {}, false};
  const auto reference = capture<evaluate>(key, cold);
  const auto bytes = encode(reference);
  const Fixture warm{study::history_of(65536), {}, true};
  (void)warm.history.seek(key.map(key.at(key.count - 1)));
  const auto replayed = capture<evaluate>(key, warm, workers, Order::reverse);
  check(cold.steps > 0 && warm.steps < cold.steps);
  check(encode(replayed) == bytes);
  const Fixture mixed{study::history_of(512), {}, false};
  check(encode(capture<evaluate>(key, mixed, workers)) == bytes);
  check(encode(decode(bytes, key)) == bytes);
  check(reference[0].contacts[0].id == 1);
  auto reverse = key;
  reverse.map = {{Rational(4)}, Rational(-1, 2)};
  const auto reversed = capture<evaluate>(reverse, warm, workers);
  check(reversed[0].mesh.vertices[2].position.z != reference[0].mesh.vertices[2].position.z);
  std::cout << "Strict replay matched for " << workers << " worker(s), cold steps " << cold.steps.load()
            << ", warm steps " << warm.steps.load() << '\n';
}

struct Scratch {
  fs::path path;
  ~Scratch() {
    std::error_code ec;
    fs::remove(path, ec);
  }
};
void archive_checks() {
  auto key = study::key_of("fixture");
  key.count = 3;
  const Fixture fixture{study::history_of(0), {}, false};
  const auto clip = capture<evaluate>(key, fixture);
  auto bytes = encode(clip);
  const Scratch good{fs::temp_directory_path() /
                     std::format("ib-{}.ibb", std::chrono::steady_clock::now().time_since_epoch().count())};
  save(good.path, clip);
  auto intact = [&] { check(encode(load(good.path, key)) == bytes); };
  intact();
  for (auto size : {std::size_t{}, bytes.size() / 2, bytes.size() - 1}) {
    rejects([&] { install(good.path, key, std::string_view(bytes).substr(0, size)); });
    intact();
  }
  std::string damaged = bytes;
  damaged[damaged.size() - 10] ^= 1;
  rejects([&] { install(good.path, key, damaged); });
  intact();
  auto mismatch = [&](auto change) {
    auto wrong = key;
    change(wrong);
    rejects([&] { (void)decode(bytes, wrong); });
  };
  mismatch([](auto& k) { k.build += "X"; });
  mismatch([](auto& k) { k.platform += "X"; });
  mismatch([](auto& k) { k.backend += "X"; });
  mismatch([](auto& k) { k.floating_point += "X"; });
  mismatch([](auto& k) { ++k.solver; });
  mismatch([](auto& k) { ++k.inputs[0].revision; });
  mismatch([](auto& k) { ++k.topology; });
  mismatch([](auto& k) { k.length = Length::metre; });
  mismatch([](auto& k) { k.rate = Rate(22); });
  mismatch([](auto& k) { k.map.scale = Rational(1, 2); });
  mismatch([](auto& k) { k.start.seconds = Rational(1); });
  mismatch([](auto& k) { ++k.count; });
  mismatch([](auto& k) { k.quality = Quality::preview; });
  auto preview = key;
  preview.quality = Quality::preview;
  auto other = capture<evaluate>(preview, fixture);
  rejects([&] { install(good.path, key, encode(other)); });
  intact();
  save(good.path, other);
  rejects([&] { (void)load(good.path, key); });
  check(load(good.path, preview).key() == preview);
  auto invalid = clip[0];
  invalid.mesh.faces[0].d = 4;
  key.count = 1;
  rejects([&] { Clip bad(key, {invalid}); });
  invalid = clip[0];
  invalid.mesh.vertices[0].position.x = std::numeric_limits<float>::quiet_NaN();
  rejects([&] { Clip bad(key, {invalid}); });
  invalid = clip[0];
  invalid.contacts.push_back(invalid.contacts.front());
  rejects([&] { Clip bad(key, {invalid}); });
  auto adjusted = clip[0];
  adjusted.mesh.vertices.front().normal.y = .25f;
  adjusted.contacts.front().point.z = .5f;
  preview.count = 1;
  const auto errors = preview_errors(Clip(key, {clip[0]}), Clip(preview, {adjusted}));
  check(errors.position == 0 && errors.normal == .25 && errors.contact == .5 && !errors.within({0, .25, .49}));
}

void sleeve() {
  auto key = study::key_of("sleeve");
  key.start = {Rational(1)};
  key.count = 6;
  std::string bytes;
  {
    auto history = study::history_of(0);
    bytes = encode(capture<study::evaluate>(key, history));
  }
  const auto clip = decode(bytes, key);
  const auto warm = study::history_of(65536);
  (void)warm.seek({Rational(2)});
  check(encode(capture<study::evaluate>(key, warm, workers, Order::reverse)) == bytes);
  key.quality = Quality::preview;
  auto preview = capture<study::evaluate>(key, warm, workers);
  auto errors = preview_errors(clip, preview);
  check(errors.position > 0 && errors.within({1. / 32, 0, 0}));
  std::cout << "Preview absolute component errors in mm and unit normals: " << errors.position << " " << errors.normal
            << " " << errors.contact << '\n';
  auto target = std::make_unique<Target>();
  study::paint(*target, clip[0], {0, 6});
  auto profile = target->px.rgba | std::ranges::to<std::vector>();
  study::paint(*target, clip[0], {65, 12});
  check(!std::ranges::equal(target->px.rgba, profile));
  study::paint(*target, clip[0], {0, 6});
  check(std::ranges::equal(target->px.rgba, profile));
}
} // namespace
int main() {
  replay();
  archive_checks();
  sleeve();
  std::puts("Bake round trip, manifest, atomic replacement and independent cameras OK");
}
