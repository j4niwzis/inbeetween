// SPDX-License-Identifier: AGPL-3.0-only
#include <cstdio>
import std;
import inbetween.raster;
import inbetween.folds;
import inbetween.math;
import inbetween.trousers;

namespace {
using namespace ib;
using namespace ib::trousers;
Control load(const char* path, const char* footwear) {
  std::ifstream l("examples/wardrobe/Lleg.txt"), r("examples/wardrobe/Rleg.txt"), axes("examples/sewn/pose.txt"),
      paper(path);
  std::vector<Timed<Pose>> keys;
  auto vector = [](auto& f) {
    Vector v;
    if (!(f >> v.x >> v.y >> v.z))
      throw std::runtime_error("Missing joint");
    return v;
  };
  for (int k = 397; k <= 468; k++) {
    int a, b, c;
    if (!(l >> a) || !(r >> b) || !(axes >> c) || a != k || b != k || c != k)
      throw std::runtime_error("Missing frame");
    Pose p;
    p.up = vector(axes);
    for (int i = 0; i < 2; ++i) {
      auto& f = i ? r : l;
      p.legs[i] = {vector(f), vector(f), vector(f), vector(axes)};
    }
    keys.push_back({frame_time({k - 397}, Rate(22)), p});
  }
  auto design = read(paper);
  if (footwear) {
    if (!design.cut.anatomical)
      throw std::invalid_argument("Footwear requires a skin pattern");
    std::ifstream shoes(footwear);
    for (auto& shoe : design.shoes)
      shoe = read_shoe(shoes);
  }
  return {std::make_shared<Suit>(sew_panels(std::move(design), keys[0].value)), Recording<Pose>(std::move(keys))};
}
void preview(const Suit& suit, const cloth::State& s, double yaw, int smoothing, const Pose* fit = nullptr,
             bool ink = false) {
  auto target = std::make_unique<ib::Target>();
  target->clear();
  auto& x = s.x;
  auto& shape = suit.cloth;
  Points normals(x.size());
  for (auto [a, b, c] : shape.surface.faces) {
    auto n = cross(x[c] - x[a], x[b] - x[a]);
    for (auto i : {a, b, c})
      normals[i] = normals[i] + n;
  }
  for (auto& n : normals)
    n = axis(n);
  // Only lighting consumes this field. Projection uses the unfiltered surface.
  for (int j = 0; j < smoothing; j++) {
    Points next(x.size());
    for (auto [a, b, c] : shape.surface.faces) {
      for (auto [i, k] : {std::pair{a, b}, std::pair{b, c}, std::pair{c, a}}) {
        double w = std::max(0., dot(normals[i], normals[k]));
        next[i] = next[i] + normals[k] * w;
        next[k] = next[k] + normals[i] * w;
      }
    }
    for (unsigned i = 0; i < x.size(); i++)
      normals[i] = axis(next[i] + normals[i] * 3);
  }
  auto right = Vector{-std::sin(yaw), std::cos(yaw), 0};
  auto camera = axis(Vector{std::cos(yaw), std::sin(yaw), .21});
  auto up = cross(camera, right);
  auto light = axis(Vector{.42, .55, 1.});
  Vector center{};
  for (auto v : x)
    center = center + v * (1. / x.size());
  double extent = 0;
  for (auto v : x)
    extent =
        std::max(extent, std::max(std::abs(v.z - center.z) + .065, .76 * std::hypot(v.x - center.x, v.y - center.y)));
  double zoom = 276 / extent;
  if (fit) {
    // Match framing across patterns, independently of the draped surface.
    auto& [l, r] = fit->legs;
    center = (l.hip + l.knee + l.ankle + r.hip + r.knee + r.ankle) * (1. / 6);
    center.z = .25 * (l.hip.z + r.hip.z) + .086;
    zoom = std::min(935., 540 / (2 * center.z + .083));
    auto body = drive(suit, *fit);
    auto& mesh = body.skin;
    Points ns(mesh.x.size());
    for (auto [a, b, c] : mesh.faces) {
      auto n = cross(mesh.x[b] - mesh.x[a], mesh.x[c] - mesh.x[a]);
      for (auto k : {a, b, c})
        ns[k] = ns[k] + n;
    }
    auto vertex = [&](unsigned i) {
      auto r = mesh.x[i] - center;
      return Target::Point{
          {float(480 + zoom * dot(r, right)), float(320 - zoom * dot(r, up)), float(1000 * dot(r, camera))},
          float(dot(ns[i], light) / std::max(norm(ns[i]), 1.e-14))};
    };
    for (unsigned j = 0; j < mesh.faces.size(); ++j) {
      auto [a, b, c] = mesh.faces[j];
      target->tri(vertex(a), vertex(b), vertex(c), mesh.region[j] == 4 ? 4 : 5, 0);
    }
    // Draw the same analytical spheres used by the collision solver.
    // Orthographic depth in millimetres, including the front hemisphere.
    for (auto& ball : body.body) {
      auto offset = ball.center - center;
      double cx = 480 + zoom * dot(offset, right), cy = 320 - zoom * dot(offset, up);
      double radius = ball.radius * zoom;
      for (int j = std::max(0, int(cy - radius)); j < std::min(H, int(cy + radius + 1)); ++j)
        for (int i = std::max(0, int(cx - radius)); i < std::min(W, int(cx + radius + 1)); ++i) {
          double u = (i + .5 - cx) / radius, v = (cy - j - .5) / radius;
          if (u * u + v * v > 1)
            continue;
          double w = std::sqrt(1 - u * u - v * v);
          double depth = 1000 * (dot(offset, camera) + ball.radius * w);
          unsigned idx = j * W + i;
          if (depth <= target->depth[idx])
            continue;
          target->depth[idx] = float(depth);
          target->fabrics[idx] = 5;
          double value = dot(right * u + up * v + camera * w, light);
          target->px.put(idx, rgb(palette[5][(value > -.29) + (value > .16) + (value > .83)]));
        }
    }
  }
  for (unsigned i = 0; i < x.size(); ++i) {
    auto r = x[i] - center;
    target->projected.push_back(
        {{float(480 + zoom * dot(r, right)), float(320 - zoom * dot(r, up)), float(1000 * dot(r, camera))},
         float(dot(normals[i], light))});
  }
  std::vector<folds::Ridge> ridges;
  std::vector<folds::Sample> field;
  if (ink) {
    std::vector<folds::Vector> positions, directions;
    std::vector<std::vector<unsigned>> neighbours(x.size());
    for (auto [a, b, c] : shape.surface.faces)
      for (auto [i, j] : {std::pair{a, b}, std::pair{b, c}, std::pair{c, a}}) {
        neighbours[i].push_back(j);
        neighbours[j].push_back(i);
      }
    for (auto& row : neighbours) {
      std::ranges::sort(row);
      auto tail = std::ranges::unique(row);
      row.erase(tail.begin(), tail.end());
    }
    for (auto v : x)
      positions.push_back({float(v.x), float(v.y), float(v.z)});
    for (auto v : normals)
      directions.push_back({float(v.x), float(v.y), float(v.z)});
    ridges.resize(x.size());
    field.resize(x.size());
    folds::analyze(positions, directions, neighbours, ridges, field);
  }
  for (auto& t : shape.elements) {
    auto [a, b, c] = t.face;
    auto& p = target->projected;
    // Follow complete pattern rows so a sloping waist never cuts a trim triangle.
    auto row = (&t - shape.elements.data()) / (2 * suit.design.cut.divisions) % rows;
    int mat = (row == 0 || row == rows - 1) ? 1 : 0;
    if (ink) {
      auto paint = folds::triangle(ridges, field, a, b, c);
      target->shade_triangle(p[a], p[b], p[c], mat, 0, [paint](unsigned color, float w, float u, float v) {
        auto mark = paint(w, u, v);
        auto channel = [&](unsigned shift, float dark) {
          float value = float((color >> shift) & 255) + 10 * mark.light;
          return unsigned(std::lerp(std::lerp(value, dark, .48f * mark.shadow), dark, mark.ink)) << shift;
        };
        return channel(16, 10) | channel(8, 17) | channel(0, 34);
      });
    } else {
      target->tri(p[a], p[b], p[c], mat, 0);
    }
  }
  target->stroke();
  auto& px = target->px.rgba;
  for (unsigned i = 0; i < ib::W * ib::H; i++)
    if (target->fabrics[i] == 255)
      target->px.put(i, ib::rgb(0xf6f3ed));
  if (std::fwrite(px.data(), 1, px.size(), stdout) != px.size())
    throw std::runtime_error("RGBA write failed");
}
// Hand the current sample to a downstream renderer. Keep only the
// current simulation state, independently of camera sampling.
void display_surface(const Suit& suit, const cloth::State& state, const Pose& pose) {
  auto model = drive(suit, pose);
  std::vector<float> packet;
  auto send = [&](auto value) { packet.push_back(static_cast<float>(value)); };
  auto draw = [&](const auto& vertices, const auto& faces, auto surface) {
    send(vertices.size());
    send(faces.size());
    for (auto p : vertices) {
      send(p.x);
      send(p.y);
      send(p.z);
    }
    unsigned index = 0;
    for (auto [a, b, c] : faces) {
      send(a);
      send(b);
      send(c);
      send(surface(index++));
    }
  };
  draw(model.skin.x, model.skin.faces, [&](unsigned i) { return model.skin.region[i]; });
  draw(state.x, suit.cloth.surface.faces, [&](unsigned i) {
    auto j = i / (2 * suit.design.cut.divisions) % rows;
    return 5 + (j == 0 || j == rows - 1);
  });
  if (std::fwrite(packet.data(), sizeof(float), packet.size(), stdout) != packet.size() || std::fflush(stdout))
    throw std::runtime_error("Live renderer disconnected");
}
// The four panels are emitted back/front per leg in row-major order.
// Attribute each hinge to the first adjoining face in sewing order.
// This keeps boundaries deterministic and counts every hinge only once.
constexpr std::array zones{"seat",       "lap",  "thigh_back", "thigh_front", "knee_back",
                           "knee_front", "calf", "shin",       "cuff_back",   "cuff_front"};
std::vector<unsigned> fold_zones(const Suit& suit) {
  auto& cloth = suit.cloth;
  std::map<std::pair<unsigned, unsigned>, unsigned> location;
  for (unsigned i = 0; i < cloth.elements.size(); ++i) {
    auto band = i / (2 * suit.design.cut.divisions);
    auto row = band % rows;
    auto zone = row < crotch ? 0u : row < 19 ? 2u : row < 24 ? 4u : row < 31 ? 6u : 8u;
    auto f = cloth.elements[i].face;
    for (unsigned k = 0; k < 3; ++k)
      location.try_emplace(std::minmax(f[k], f[(k + 1) % 3]), zone + (band / rows) % 2);
  }
  std::vector<unsigned> result;
  for (auto& f : cloth.folds)
    result.push_back(location.at(std::minmax(f.id[0], f.id[1])));
  return result;
}
void audit(int tick, const Suit& suit, const cloth::State& s, const Pose& pose, std::span<const unsigned> zone) {
  auto d = drive(suit, pose);
  auto& a = suit.cloth;
  std::vector<double> strain;
  double high = 0, min_area = 1, skew = 0;
  unsigned face = 0;
  for (unsigned i = 0; i < a.elements.size(); ++i) {
    auto& t = a.elements[i];
    auto u = interpolate(s.x, t.face, t.u), v = interpolate(s.x, t.face, t.v);
    double maximum = std::max(norm(u), norm(v));
    strain.push_back(maximum);
    min_area = std::min(min_area, norm(cross(u, v)));
    skew = std::max(skew, std::abs(dot(u, v)) / (norm(u) * norm(v)));
    if (maximum > high) {
      high = maximum;
      face = i;
    }
  }
  std::ranges::sort(strain);
  double gap = min_gap(s.x, a, d, .01);
  auto& worst = a.elements[face];
  auto warp = norm(interpolate(s.x, worst.face, worst.v));
  auto weft = norm(interpolate(s.x, worst.face, worst.u));
  std::print(stderr, "{},{},{:.5f},{:.4f},{:.4f},{:.4f},{:.4f},{},{},{:.4f},{:.4f}", tick, 397 + tick / 6, gap * 1000,
             strain[95 * strain.size() / 100], high, min_area, skew, face, cloth::crossings(a.surface, s), warp, weft);
  for (unsigned side = 0; side < 2; ++side) {
    auto& leg = pose.legs[side];
    auto along = axis(leg.knee - leg.ankle);
    auto& hem = suit.hems[side];
    std::vector<double> heights;
    for (auto id : hem)
      heights.push_back(1000 * dot(s.x[id] - leg.ankle, along));
    auto [lo, hi] = std::ranges::minmax(heights);
    std::print(stderr, ",{:.2f},{:.2f},{:.2f}", lo,
               std::accumulate(heights.begin(), heights.end(), 0.) / heights.size(), hi);
  }
  double angle = 0;
  unsigned violations = 0;
  std::array<unsigned, zones.size()> severe{};
  std::array<double, zones.size()> curvature{};
  for (unsigned i = 0; i < a.folds.size(); ++i) {
    auto& edge = a.folds[i];
    double turn = std::abs(sew::dihedral(s.x, edge).radians);
    angle = std::max(angle, turn);
    violations += turn > sew::fold_limit;
    severe[zone[i]] += turn > sew::fold_limit;
    curvature[zone[i]] += turn * norm(s.x[edge.id[1]] - s.x[edge.id[0]]);
  }
  std::print(stderr, ",{:.4f},{}", angle * 180 / std::numbers::pi, violations);
  for (unsigned i = 0; i < zones.size(); ++i)
    std::print(stderr, ",{},{:.5f}", severe[i], curvature[i]);
  std::println(stderr, "");
}
} // namespace
int main(int argc, char** argv) {
  if (argc < 2 || argc > 4)
    throw std::invalid_argument("Expected pattern [--compare|--fit|--ink|--audit|--stream] [footwear]");
  auto mode = std::string_view(argc >= 3 ? argv[2] : "--audit");
  bool ink = mode == "--ink";
  bool fit = mode == "--fit" || ink, compare = mode == "--compare", stream = mode == "--stream";
  if (!fit && !compare && !stream && mode != "--audit")
    throw std::invalid_argument("Unknown mode");
  auto c = load(argv[1], argc == 4 ? argv[3] : nullptr);
  auto& suit = *c.suit;
  if (stream && !suit.design.cut.anatomical)
    throw std::invalid_argument("Live surface output requires skin");
  std::print(stderr, "tick,frame,gap_mm,p95,max_ratio,min_area,abs_cos,face,crossings,warp,weft,L_lo_mm,L_mean_mm,L_"
                     "hi_mm,R_lo_mm,R_mean_mm,R_hi_mm,max_fold_deg,over_limit");
  for (auto label : zones)
    std::print(stderr, ",{}_over,{}_turn_m", label, label);
  std::println(stderr, "");
  auto zone = fold_zones(suit);
  Simulation sim(track(c));
  for (int k = 0; k <= 426; k++) {
    auto t = step_time({k}, Rate(132));
    auto snap = sim.advance_to(t);
    auto& state = snap.get().get<Channel::trousers>();
    auto pose = c.motion.sample(t, Interpolate<between>{}, Outside::clamp);
    audit(k, suit, state, pose, zone);
    if (stream && k % 6 == 0)
      display_surface(suit, state, pose);
    auto display = [&](double angle) {
      if (compare)
        preview(suit, state, angle, 0);
      preview(suit, state, angle, 3, fit ? &pose : nullptr, ink);
    };
    if ((compare || fit) && k % 6 == 0)
      display(0);
    if ((compare || fit) && k == 228)
      for (int j = 1; j <= 88; j++)
        display(2 * std::numbers::pi * j / 88);
  }
}
