// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.collision;
import std;
export import inbetween.distance;

export namespace ib::collision {
using ProxyRest = geo::Rest<geo::Proxy>;
using ProxyPose = geo::Pose<geo::Proxy>;
using Face = geo::Cell<geo::Proxy, 3>;
using Corner = geo::Vertex<geo::Proxy>;
struct Feature {
  geo::Id<Face> face;
  std::array<geo::Id<Corner>, 3> vertices;
};
struct Nearest {
  Feature a, b;
  Distance separation;
};
struct Contact {
  Feature a;
  std::optional<Feature> b;
  Impact impact;
};
struct Batch {
  ProxyRest a;
  std::variant<ProxyRest, Plane> b;
  std::vector<Contact> contacts;
  double clearance{};
  std::size_t tested{};
};
} // namespace ib::collision
namespace ib::collision::detail {
struct Box {
  Vector low, high;
  void add(Vector p) {
    low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
    high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
  }
  bool near(const Box& b, double pad) const {
    return low.x <= b.high.x + pad && b.low.x <= high.x + pad && low.y <= b.high.y + pad && b.low.y <= high.y + pad &&
           low.z <= b.high.z + pad && b.low.z <= high.z + pad;
  }
  bool near(const Plane& p, double pad) const {
    auto n = p.normal;
    return dot(n, {n.x >= 0 ? low.x : high.x, n.y >= 0 ? low.y : high.y, n.z >= 0 ? low.z : high.z}) <= p.offset + pad;
  }
};
inline Box bounds(const Motion& m) {
  Box b{m.start[0], m.start[0]};
  for (auto p : m.start)
    b.add(p);
  for (auto p : m.end)
    b.add(p);
  return b;
}
inline unsigned common(const Feature& a, const Feature& b) {
  return std::ranges::count_if(a.vertices, [&](auto v) { return std::ranges::contains(b.vertices, v); });
}
inline auto order(const Contact& c) {
  return std::pair{c.a.face.value, c.b ? c.b->face.value : 0};
}
inline void sort(Batch& batch) {
  std::ranges::sort(batch.contacts, {}, order);
}
inline void test(Batch& batch, Feature a, const Motion& motion, std::optional<Feature> b, const auto& other,
                 Policy policy) {
  ++batch.tested;
  try {
    if (auto impact = sweep(motion, other, policy))
      batch.contacts.push_back({a, b, *impact});
  } catch (const Unresolved& e) {
    throw Unresolved(
        std::format("Face {} versus {}. {}", a.face.value, b ? std::to_string(b->face.value) : "plane", e.what()));
  }
}
} // namespace ib::collision::detail
export namespace ib::collision {
// One leaf per face. Keep the permutation independent of the mesh slots.
// Parents precede children so a refit needs one reverse pass.
class Surface {
  using Slot = geo::Index<Face>;
  struct Node {
    detail::Box box;
    std::size_t left{}, right{};
    Slot slot{};
  };
  ProxyRest rest_;
  geo::Attribute<Face, Motion> motion_;
  std::vector<Node> nodes_;
  std::size_t build(std::vector<Slot>& order, std::size_t begin, std::size_t end) {
    auto index = nodes_.size();
    nodes_.push_back({});
    if (end - begin == 1) {
      nodes_[index].slot = order[begin];
      return index;
    }
    auto centre = [&](Slot i) {
      const auto& t = motion_[i].start;
      return (t[0] + t[1] + t[2]) * (1. / 3);
    };
    auto p = centre(order[begin]);
    detail::Box extent{p, p};
    for (auto k : std::views::iota(begin + 1, end))
      extent.add(centre(order[k]));
    auto d = extent.high - extent.low;
    auto key = [&](Slot i) {
      auto c = centre(i);
      return std::pair{d.x >= d.y && d.x >= d.z ? c.x : (d.y >= d.z ? c.y : c.z), rest_.geometry().triangles[i].id};
    };
    auto mid = begin + (end - begin) / 2;
    std::ranges::nth_element(order.begin() + begin, order.begin() + mid, order.begin() + end, {}, key);
    auto l = build(order, begin, mid), r = build(order, mid, end);
    nodes_[index].left = l;
    nodes_[index].right = r;
    return index;
  }
  void fill(const ProxyPose& start, const ProxyPose& end) {
    const auto& triangles = rest_.geometry().triangles;
    for (auto i : triangles.indices()) {
      const auto& vs = triangles[i].vertices;
      for (auto k : std::views::iota(0, 3)) {
        motion_[i].start[k] = start.positions()[vs[k]].xyz;
        motion_[i].end[k] = end.positions()[vs[k]].xyz;
      }
    }
  }
  void refit_boxes() {
    for (auto& n : nodes_ | std::views::reverse) {
      if (!n.left)
        n.box = detail::bounds(motion_[n.slot]);
      else {
        n.box = nodes_[n.left].box;
        const auto& r = nodes_[n.right].box;
        n.box.add(r.low);
        n.box.add(r.high);
      }
    }
  }
  void visit(std::size_t i, const auto& object, const double& padding, const auto& fn) const {
    const auto& node = nodes_[i];
    if (!node.box.near(object, padding))
      return;
    if (!node.left)
      fn(node.slot);
    else {
      visit(node.left, object, padding, fn);
      visit(node.right, object, padding, fn);
    }
  }

  void pairs(const Surface& other, const double& padding, const auto& fn) const {
    const bool self = this == &other;
    if (!self && rest_.key().asset == other.rest_.key().asset)
      throw std::invalid_argument("Distinct collision surfaces require distinct asset IDs");
    for (auto i : motion_.indices()) {
      auto a = feature(i);
      other.visit(0, detail::bounds(motion_[i]), padding, [&](Slot j) {
        auto b = other.feature(j);
        if (!self || (a.face < b.face && !detail::common(a, b)))
          fn(a, motion_[i], b, other.motion_[j]);
      });
    }
  }

 public:
  Surface(const ProxyPose& start, const ProxyPose& end)
      : rest_(start.rest()), motion_(rest_.geometry().triangles.size()) {
    if (start.rest() != end.rest() || !motion_.size())
      throw std::invalid_argument("Expected one triangle topology per step");
    fill(start, end);
    std::vector<Slot> slots;
    slots.reserve(motion_.size());
    for (auto i : motion_.indices())
      slots.push_back(i);
    nodes_.reserve(motion_.size() * 2 - 1);
    build(slots, 0, slots.size());
    refit_boxes();
  }
  void refit(const ProxyPose& start, const ProxyPose& end) {
    if (start.rest() != end.rest())
      throw std::invalid_argument("Topology changed inside collision step");
    if (start.rest() != rest_) {
      *this = Surface(start, end);
      return;
    }
    fill(start, end);
    refit_boxes();
  }
  const ProxyRest& rest() const& { return rest_; }
  const Motion& motion(Slot i) const& { return motion_[i]; }
  Feature feature(Slot i) const {
    const auto& g = rest_.geometry();
    const auto& [id, v] = g.triangles[i];
    return {id, {g.ids[v[0]], g.ids[v[1]], g.ids[v[2]]}};
  }
  // Swept node bounds also enclose every intermediate sample. Tighten
  // the traversal radius whenever a nearer pair is found.
  std::optional<Nearest> closest(const Surface& other, double time, double clearance = 0) const {
    Policy{clearance}.validate();
    if (!(time >= 0 && time <= 1))
      throw std::invalid_argument("Invalid sample fraction");
    std::optional<Nearest> best;
    double padding = std::numeric_limits<double>::infinity();
    pairs(other, padding, [&](Feature a, const Motion& x, Feature b, const Motion& y) {
      auto d = distance(x.at(time), y.at(time));
      if (!best || std::tie(d.gap, a.face, b.face) < std::tie(best->separation.gap, best->a.face, best->b.face)) {
        best = Nearest{a, b, d};
        padding = std::nextafter(d.gap, std::numeric_limits<double>::infinity());
      }
    });
    if (best)
      best->separation.gap -= clearance;
    return best;
  }
  Batch against(const Surface& other, Policy policy = {}) const {
    policy.validate();
    Batch out{rest_, other.rest_, {}, policy.clearance};
    pairs(other, policy.clearance + policy.tolerance,
          [&](Feature a, const Motion& x, Feature b, const Motion& y) { detail::test(out, a, x, b, y, policy); });
    detail::sort(out);
    return out;
  }
  Batch against(const Plane& plane, Policy policy = {}) const {
    policy.validate();
    plane.validate();
    Batch out{rest_, plane, {}, policy.clearance};
    visit(0, plane, policy.clearance + policy.tolerance,
          [&](Slot i) { detail::test(out, feature(i), motion_[i], {}, plane, policy); });
    detail::sort(out);
    return out;
  }
};

struct Tracked {
  std::uint64_t id;
  Contact contact;
  double normal_impulse{};
};
// Keep one history per ordered surface pair. Only contacts at the end of
// the step can carry an impulse into the next step.
class History {
  std::optional<ProxyRest> a_;
  std::optional<std::variant<ProxyRest, Plane>> b_;
  double clearance_{};
  std::uint64_t next_ = 1;
  std::vector<Tracked> active_;

 public:
  const std::vector<Tracked>& active() const& { return active_; }
  void impulse(std::uint64_t id, double value) {
    auto it = std::ranges::find(active_, id, &Tracked::id);
    if (it == active_.end() || !std::isfinite(value) || value < 0)
      throw std::invalid_argument("Invalid contact impulse");
    it->normal_impulse = value;
  }
  void update(const Batch& batch, double radius, double min_cosine = .95, double release = 1.e-8) {
    if (!std::isfinite(radius) || radius < 0 || !std::isfinite(min_cosine) || min_cosine < 0 || min_cosine > 1 ||
        !std::isfinite(release) || release < 0)
      throw std::invalid_argument("Invalid contact persistence threshold");
    auto next = next_;
    std::vector<Tracked> result;
    std::vector<bool> used(active_.size());
    const bool same = a_ == batch.a && b_ == batch.b && clearance_ == batch.clearance;
    // Candidates share at least one vertex on the first surface. Index the
    // old patch locally instead of scanning the entire contact set per face.
    std::map<geo::Id<Corner>, std::vector<std::size_t>> incident;
    if (same)
      for (auto [i, record] : std::views::zip(std::views::iota(std::size_t{}), active_))
        for (auto v : record.contact.a.vertices)
          incident[v].push_back(i);
    std::vector<std::size_t> seen(active_.size());
    auto supports = [](const Feature& a, const Feature& b) { return a.face == b.face || detail::common(a, b) >= 2; };
    // Prefer exact supports over adjacent ones, then the closest pair of witnesses.
    struct Match {
      int changes;
      double delta;
      std::size_t old_index, new_index;
      auto operator<=>(const Match&) const = default;
    };
    std::vector<Match> matches;
    for (const auto& c : batch.contacts) {
      const auto& end = c.impact.end;
      if (end.gap > release)
        continue;
      result.push_back({0, c});
      if (!same)
        continue;
      for (auto v : c.a.vertices) {
        auto it = incident.find(v);
        if (it == incident.end())
          continue;
        for (auto i : it->second) {
          if (seen[i] == result.size())
            continue;
          seen[i] = result.size();
          const auto& previous = active_[i].contact;
          if (!supports(c.a, previous.a) || c.b.has_value() != previous.b.has_value() ||
              (c.b && !supports(*c.b, *previous.b)))
            continue;
          const auto& last = previous.impact.end;
          if (dot(last.normal, end.normal) < min_cosine)
            continue;
          double delta = std::max(norm(last.a.point - end.a.point), norm(last.b.point - end.b.point));
          if (delta > radius)
            continue;
          int changes = (c.a.face != previous.a.face) + (c.b && c.b->face != previous.b->face);
          matches.push_back({changes, delta, i, result.size() - 1});
        }
      }
    }
    std::ranges::sort(matches);
    for (auto m : matches) {
      auto& current = result[m.new_index];
      if (current.id || used[m.old_index])
        continue;
      used[m.old_index] = true;
      const auto& old = active_[m.old_index];
      current.id = old.id;
      current.normal_impulse = old.normal_impulse;
    }
    for (auto& entry : result)
      if (!entry.id) {
        if (!next)
          throw std::overflow_error("Contact IDs exhausted");
        entry.id = next++;
      }
    clearance_ = batch.clearance;
    a_ = batch.a;
    b_ = batch.b;
    active_ = std::move(result);
    next_ = next;
  }
};
} // namespace ib::collision
