// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.bake;

import std;
export import inbetween.timeline;
export import inbetween.geometry;
import inbetween.math;
import inbetween.workers;

export namespace ib::bake {
enum class Quality : std::uint8_t { strict, preview };
enum class Length : std::uint8_t { metre, millimetre };
enum class Order { forward, reverse };
struct Input {
  std::uint64_t id, revision;
  bool operator==(const Input&) const = default;
};
struct Key {
  std::string build, platform, backend, floating_point;
  std::uint64_t solver, topology;
  std::vector<Input> inputs;
  Length length;
  Quality quality;
  Rate rate;
  SceneTime start;
  TimeMap map;
  std::uint32_t count;
  bool operator==(const Key&) const = default;
  SceneTime at(std::size_t i) const {
    if (i >= count)
      throw std::out_of_range("Unknown bake sample");
    return {start.seconds + frame_time({static_cast<std::int64_t>(i)}, rate).seconds};
  }
  void validate() const {
    if (build.empty() || platform.empty() || backend.empty() || floating_point.empty() || inputs.empty() || !count ||
        !std::ranges::is_sorted(inputs, {}, &Input::id) ||
        std::ranges::adjacent_find(inputs, std::equal_to{}, &Input::id) != inputs.end() ||
        length > Length::millimetre || quality > Quality::preview)
      throw std::invalid_argument("Incomplete bake key or unordered input IDs");
    (void)map(at(count - 1));
  }
};
struct Contact {
  SceneTime time;
  std::uint64_t id, source;
  Vec3 point;
};
struct Surface {
  Mesh mesh;
  std::vector<Contact> contacts;
};

namespace detail {
inline auto event_key(const Contact& event) {
  return std::pair(event.time, event.id);
}
inline bool same_face(const Quad& a, const Quad& b) {
  return a.a == b.a && a.b == b.b && a.c == b.c && a.d == b.d && a.material == b.material;
}
inline bool finite(Vec3 v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
inline bool compatible(const Mesh& a, const Mesh& b) {
  return a.vertices.size() == b.vertices.size() && std::ranges::equal(a.faces, b.faces, same_face);
}
} // namespace detail

// A clip owns only sampled outputs. There is no solver state or camera in it.
class Clip {
  Key key_;
  std::vector<Surface> samples_;

 public:
  Clip(Key key, std::vector<Surface> samples) : key_(std::move(key)), samples_(std::move(samples)) {
    key_.validate();
    if (samples_.size() != key_.count)
      throw std::invalid_argument("Incomplete bake");
    const auto& base = samples_.front().mesh;
    auto n = base.vertices.size();
    if (!n || base.faces.empty() ||
        std::ranges::any_of(base.faces, [=](const auto& f) { return std::max({f.a, f.b, f.c, f.d}) >= n; }))
      throw std::invalid_argument("Invalid surface topology");
    for (auto& frame : samples_) {
      if (!detail::compatible(base, frame.mesh))
        throw std::invalid_argument("Changing bake topology");
      for (const auto& v : frame.mesh.vertices)
        if (!detail::finite(v.position) || !detail::finite(v.normal))
          throw std::invalid_argument("Non-finite vertex");
      for (const auto& e : frame.contacts)
        if (!detail::finite(e.point))
          throw std::invalid_argument("Non-finite contact");
      std::ranges::sort(frame.contacts, {}, detail::event_key);
      if (std::ranges::adjacent_find(frame.contacts, std::equal_to{}, detail::event_key) != frame.contacts.end())
        throw std::invalid_argument("Duplicate contact identity");
    }
  }
  const Key& key() const& { return key_; }
  const Surface& operator[](std::size_t index) const& { return samples_.at(index); }
};

struct Request {
  std::size_t index;
  SceneTime time, source;
  Quality quality;
};

namespace detail {
// Worker scheduling may change completion order. Each task owns exactly one
// destination, and the archive traverses those destinations in time order.
template <auto& Evaluate, class Scene> struct Batch {
  const Scene& scene;
  const Key& key;
  Order order;
  std::vector<Surface> samples;
  void run_task(std::size_t task) {
    auto i = order == Order::forward ? task : samples.size() - 1 - task;
    const auto time = key.at(i);
    samples[i] = Evaluate(scene, Request{i, time, key.map(time), key.quality});
  }
};
} // namespace detail
template <auto& Evaluate, class Scene>
Clip capture(Key key, const Scene& scene, std::size_t workers = 1, Order order = Order::forward) {
  key.validate();
  detail::Batch<Evaluate, Scene> batch{scene, key, order, std::vector<Surface>(key.count)};
  graph::Workers team(batch, workers);
  team.run(key.count);
  return Clip(std::move(key), std::move(batch.samples));
}

struct Errors {
  double position{}, normal{}, contact{};
  bool within(Errors limit) const {
    return position <= limit.position && normal <= limit.normal && contact <= limit.contact;
  }
};

// Discrete fields and timestamps must agree even in a preview. Numeric
// limits apply to the largest absolute component difference of each field.
inline Errors preview_errors(const Clip& reference, const Clip& preview) {
  auto key = reference.key();
  if (key.quality != Quality::strict)
    throw std::invalid_argument("Expected a strict reference");
  key.quality = Quality::preview;
  if (key != preview.key())
    throw std::invalid_argument("Incompatible preview");
  auto error = [](Vec3 a, Vec3 b) {
    return std::max({std::abs(double(a.x) - b.x), std::abs(double(a.y) - b.y), std::abs(double(a.z) - b.z)});
  };
  Errors result;
  for (auto i : std::views::iota(0u, key.count)) {
    const auto& a = reference[i];
    const auto& b = preview[i];
    if (!detail::compatible(a.mesh, b.mesh) || a.contacts.size() != b.contacts.size())
      throw std::invalid_argument("Mismatched preview geometry or events");
    for (auto [v, w] : std::views::zip(a.mesh.vertices, b.mesh.vertices)) {
      result.position = std::max(result.position, error(v.position, w.position));
      result.normal = std::max(result.normal, error(v.normal, w.normal));
    }
    for (auto [v, w] : std::views::zip(a.contacts, b.contacts)) {
      if (detail::event_key(v) != detail::event_key(w) || v.source != w.source)
        throw std::invalid_argument("Mismatched preview event");
      result.contact = std::max(result.contact, error(v.point, w.point));
    }
  }
  return result;
}
} // namespace ib::bake
