// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.illustration;
import std;
export import inbetween.illustration_io;
export namespace ib::illustration {
using namespace drape;
using Pixels = std::vector<unsigned char>;
struct Camera {
  double azimuth = 47;
  bool portrait = false;
  bool operator==(const Camera&) const = default;
};
struct Frame {
  Character actor;
  Surface lower;
  Drawing garment;
  Scalars light;
  Points upper_normals, lower_normals;
  double lid;
};
ink::V pixel(V p) {
  return {float(p.x), float(p.y), float(p.z)};
}
std::vector<ink::Tri> triangles(const Faces& f) {
  std::vector<ink::Tri> result;
  result.reserve(f.size());
  for (auto t : f) {
    auto [a, b, c] = t.id;
    result.push_back({float(a), float(b), float(c), 5, {}});
  }
  return result;
}
Scalars exposure(const Drape& drape, const Character& actor, const Surface& lower, const Drawing& garment) {
  constexpr int size = 1536;
  auto& x = garment.cloth.points;
  auto low = x.front(), high = low;
  for (auto p : x) {
    auto box = combine({low, high}, {p, p});
    low = box.l;
    high = box.h;
  }
  auto center = (low + high) * .5, ambient = unit({.56, .18, .96});
  Scalars light(x.size(), 1.);
  std::vector<float> depth(size * size);
  std::array layers{&actor.mesh, &lower, &garment.cloth};
  std::array faces{triangles(layers[0]->faces), triangles(layers[1]->faces), triangles(layers[2]->faces)};
  std::vector<ink::V> pts;
  for (int k = 0; k < 7; k++) {
    double az = k * 2.39996323;
    auto axis = unit(ambient + V{std::sin(az), std::cos(az), -.55 * std::sin(az)} * (.46 * std::sqrt(k / 6.)));
    auto u = unit(cross(axis, {0, 0, 1})), v = cross(axis, u);
    std::ranges::fill(depth, -10.f);
    for (int j = 0; j < 3; j++) {
      pts.clear();
      for (auto p : layers[j]->points) {
        p = p - center;
        pts.push_back(pixel({dot(p, u) * 860 + size * .5, dot(p, v) * 860 + size * .5, dot(p, axis)}));
      }
      ink::project_depth(size, depth.data(), pts.data(), faces[j].data(), int(faces[j].size()));
    }
    for (std::size_t i = 0; i < pts.size(); i++) {
      auto [a, b, z] = pts[i];
      auto dep = depth[std::clamp(int(b), 0, size - 1) * size + std::clamp(int(a), 0, size - 1)];
      light[i] -= std::clamp((dep - z - .003f) * 110, 0.f, 1.f) / 7;
    }
  }
  return drape.diffuse(std::move(light), 33);
}
Scalars exposure(const Drape& drape, const Frame& frame) {
  return exposure(drape, frame.actor, frame.lower, frame.garment);
}
struct Layers {
  const Character& actor;
  const Surface& lower;
  const Drawing& garment;
  const Scalars& light;
  const Points& upper_normals;
  const Points& lower_normals;
  double lid;
};
V anchor(int side, double u, double v) {
  double x = 40 - 28.3 * u, z = 399.7 - 4.9 * u + (4.55 - 11.9 * v) * std::pow(std::sin(std::numbers::pi * u), .65);
  double dz = z - (397.2 + .16 * (x - 26));
  auto bell = [](double t) { return std::exp(-t * t); };
  double y =
      39.65 - .0118 * x * x + .16 * (z - 397) +
      bell((x - 25.5) / 14) * (1.85 * bell(dz / 5) + 1.42 * bell((dz - 6.4) / 2.8) + .72 * bell((dz + 5.9) / 2.6));
  return {side * x, y, z};
}
constexpr int width = 1520, height = 1600;
// Two separable Lanczos-3 passes. Match the reference's byte rounding at each pass.
Pixels resolve(const Pixels& src) {
  require(src.size() == width * height * 3, "Incorrect image size");
  auto pass = [](const Pixels& pixels, int w, int h) {
    Pixels out(w * h * 3 / 2);
    std::array<double, 12> weights;
    for (int j = 0; j < 12; j++) {
      double a = (j - 5.5) * std::numbers::pi / 2;
      weights[j] = std::sin(a) / a * std::sin(a / 3) / (a / 3);
    }
    for (int i = 0; i < w / 2; i++) {
      int start = std::max(0, 5 - 2 * i), end = std::min(12, w - 2 * i + 5);
      double s = std::accumulate(weights.begin() + start, weights.begin() + end, 0.);
      int coeff[12]{};
      for (int j = start; j < end; j++)
        coeff[j] = int(std::round(weights[j] / s * (1 << 22)));
      for (int y = 0; y < h; y++)
        for (int c = 0; c < 3; c++) {
          int sum = 1 << 21;
          for (int j = start; j < end; j++)
            sum += coeff[j] * pixels[(y * w + i * 2 + j - 5) * 3 + c];
          out[(i * h + y) * 3 + c] = static_cast<unsigned char>(std::clamp(sum >> 22, 0, 255));
        }
    }
    return out;
  };
  return pass(pass(src, width, height), height, width / 2);
}
class Scene {
  Take take;
  Drape drape;
  std::vector<float> panels;

 public:
  Patterns patterns;
  Style style;
  Scene(Take model, const Sample& first, Patterns guides)
      : take(std::move(model)), drape(first.cloth, first.panels), panels(first.panels), patterns(std::move(guides)) {}
  const Action& action(int k) const { return take.at(k); }
  Frame evaluate(const Action& pose, int k, const Sample& sample, const Legs& legs, double lid) const {
    require(sample.panels == panels, "Panel tags changed");
    require(lid >= 0 && lid <= 1, "Invalid eyelid");
    Frame frame{};
    frame.actor = pose_actor(take.model, pose, k, sample.cloth.points);
    frame.lower = sample.body;
    frame.garment = drape.evaluate(sample.cloth, frame.lower, frame.actor.mesh, legs, patterns, style);
    frame.light = exposure(drape, frame);
    frame.upper_normals = normals(frame.actor.mesh.points, frame.actor.mesh.faces);
    frame.lower_normals = normals(frame.lower.points, frame.lower.faces);
    frame.lid = lid;
    return frame;
  }
  Pixels draw(const Frame& frame, Camera view = {}) const {
    return render(
        take.model,
        {frame.actor, frame.lower, frame.garment, frame.light, frame.upper_normals, frame.lower_normals, frame.lid},
        view);
  }
  static Pixels render(const Model& m, Layers frame, Camera view) {
    auto& actor = frame.actor;
    auto& garment = frame.garment;
    require(std::isfinite(view.azimuth), "Invalid camera");
    double yaw = view.azimuth * std::numbers::pi / 180;
    V eye = unit({std::cos(yaw), std::sin(yaw), .13}), right = unit({-eye.y, eye.x, 0}), up = cross(eye, right);
    double top = std::ranges::max_element(actor.mesh.points, {}, &V::z)->z;
    V center = view.portrait ? actor.head.point({0, 5, 344}) : V{0, .075, top * .49};
    double scale = view.portrait ? 3150 : 1350 / (top + .089);
    auto project = [&](V p) {
      p = p - center;
      return V{width * .5 + scale * dot(p, right), height * .5 - scale * dot(p, up), dot(p, eye)};
    };
    Pixels rgb(width * height * 3);
    std::vector<V> soles;
    if (!view.portrait)
      for (int side : {-1, 1}) {
        V sum{};
        int n = 0;
        for (auto p : frame.lower.points)
          if (p.x * side > 0 && p.z < .052) {
            sum = sum + p;
            n++;
          }
        if (n) {
          sum.z = 0;
          soles.push_back(project(sum / n));
        }
      }
    auto sq = [](double a) { return a * a; };
    for (int y = 0; y < height; y++)
      for (int x = 0; x < width; x++) {
        double t = double(y) / height, wash = 5 * sq((x - 760) / 760.) + 8 * t - 6 * std::exp(-sq((t - .74) / .17));
        auto b = rgb.data() + 3 * (y * width + x);
        b[0] = static_cast<unsigned char>(247 - wash);
        b[1] = static_cast<unsigned char>(246 - wash);
        b[2] = static_cast<unsigned char>(242 - wash);
        for (auto s : soles) {
          double d = sq((x - s.x) / (scale * .12)) + sq((y - s.y) / (scale * .021));
          if (d < 700) {
            double f = 1 - .28 * std::exp(-d);
            for (int c = 0; c < 3; c++)
              b[c] = static_cast<unsigned char>(b[c] * f);
          }
        }
      }
    std::vector<ink::G> g(width * height);
    std::vector<ink::Vert> vertices;
    auto raster = [&](const Points& pts, const Points& n, const std::vector<ink::Tri>& faces, bool upper) {
      vertices.clear();
      for (std::size_t i = 0; i < pts.size(); i++) {
        auto p = project(pts[i]);
        p.z = 3 - p.z;
        vertices.push_back(
            {pixel(p), pixel({dot(n[i], right), dot(n[i], up), dot(n[i], eye)}), upper ? m.tone[i] : 0.f});
      }
      ink::raster(width, height, int(faces.size()), vertices.data(), m.rest.data(), faces.data(), m.texture.data(),
                  g.data());
    };
    raster(frame.lower.points, frame.lower_normals, triangles(frame.lower.faces), false);
    raster(actor.mesh.points, frame.upper_normals, m.triangles, true);
    auto locate = [&](int side, double u, double v) { return project(actor.head.point(anchor(side, u, v))); };
    auto d = locate(1, .5, .5) - locate(-1, .5, .5);
    float radius = float(std::max(.8, .122 * std::hypot(d.x, d.y)));
    float pupils[8];
    for (int i = 0; i < 2; i++) {
      auto p = locate(i ? -1 : 1, .53, .55 + frame.lid * .18);
      pupils[4 * i] = float(p.x);
      pupils[4 * i + 1] = float(p.y);
      pupils[4 * i + 2] = pupils[4 * i + 3] = radius;
    }
    ink::paint(width, height, g.data(), rgb.data(), pupils, float(frame.lid));
    ink::draw(width, height, vertices.data(), g.data(), rgb.data(), int(m.lines.size() / 2), m.lines.data());
    std::vector<float> depth;
    depth.reserve(g.size());
    for (auto& p : g)
      depth.push_back(p.z > 0 ? 3 - p.z : -100.f);
    std::vector<unsigned char> tag(g.size(), 255);
    std::vector<morph::Vertex> fabric;
    auto key = unit({1, .25, .8});
    for (std::size_t i = 0; i < garment.normals.size(); i++) {
      auto p = pixel(project(garment.cloth.points[i]));
      auto n = garment.normals[i];
      fabric.push_back({p.x, p.y, p.z, float(dot(n, key)), float(std::max(0., 1 - std::abs(dot(n, eye)) * 2.5)),
                        float(frame.light[i])});
    }
    morph::draw_trousers(width, height, rgb.data(), depth.data(), fabric.data(), garment.material.data(),
                         int(garment.cloth.faces.size()), tag.data());
    for (int y = 1; y < height - 1; y++)
      for (int x = 1; x < width - 1; x++) {
        int i = y * width + x;
        if (tag[i] != 255 &&
            std::min({depth[i - 1], depth[i + 1], depth[i - width], depth[i + width]}) < depth[i] - .014f) {
          rgb[3 * i] = 9;
          rgb[3 * i + 1] = 11;
          rgb[3 * i + 2] = 22;
        }
      }
    return resolve(rgb);
  }
};
} // namespace ib::illustration
