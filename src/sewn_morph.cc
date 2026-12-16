// SPDX-License-Identifier: AGPL-3.0-only
// Pose-space relief on the sewn panels, independent of view and tessellation.
export module inbetween.sewn_morph;
import std;
export namespace ib::morph {
struct Guide {
  double row0, u0, row1, u1, bow, width, mm;
};
struct Chart {
  double side, row, cosine, sine;
};
struct Sample {
  double weight, displacement, valley;
};
double ramp(double a, double b, double x) {
  double u = std::clamp((x - a) / (b - a), 0., 1.);
  return u * u * (3 - 2 * u);
}
double bell(double x) {
  return std::exp(-.5 * x * x);
}
extern "C" int sewn_morph(int n, const Chart* chart, int count, const Guide* guides, const double* bend, double start,
                          double end, double strength, Sample* out) {
  if (n < 1 || count < 0 || !chart || !bend || !out || (count && !guides) ||
      !(0 <= start && start < end && end <= 180) || !(0 <= strength && strength <= 1) || !std::isfinite(bend[0]) ||
      !std::isfinite(bend[1]))
    return -1;
  for (int j = 0; j < count; ++j) {
    auto g = guides[j];
    if (!(g.width > 0) || std::hypot(g.row1 - g.row0, g.u1 - g.u0) < 1.e-6)
      return -2;
  }
  for (int i = 0; i < n; ++i) {
    auto [side, row, c, s] = chart[i];
    double u = std::atan2(s, c) * 8 / std::numbers::pi;
    double weight = strength * ramp(start, end, bend[side > 0]) * ramp(6., 10., row);
    double height = 0, valley = 0;
    for (int j = 0; j < count; ++j) {
      auto g = guides[j];
      // Distances in pattern rows. One eighth of a half-leg spans about 1.4 rows.
      double dx = g.row1 - g.row0, dy = (g.u1 - g.u0) * 1.4;
      double x = row - g.row0, y = 1.4 * std::remainder(u - .5 * (g.u0 + g.u1), 16.) + .5 * dy;
      double len = std::hypot(dx, dy);
      double t = (dx * x + dy * y) / (len * len);
      if (t <= 0 || t >= 1)
        continue;
      double fade = 4 * t * (1 - t);
      double d = ((dx * y - dy * x) / len - g.bow * fade) / (g.width * (.54 + .46 * fade));
      double h = fade * fade * g.mm;
      height += h * bell(d);
      if (g.mm < 0) {
        height -= .55 * h * bell((d - 1.68) / 1.07);
        valley = std::max(valley, -h * bell(d / .74));
      }
    }
    out[i] = {weight, weight * height * .001, weight * valley * .001};
  }
  return 0;
}
} // namespace ib::morph

export namespace ib::morph {
// Encode the same curves in the three tapered stroke slots of the Lines renderer.
extern "C" int sewn_morph_ink(int n, const Chart* chart, const Sample* effect, int count, const Guide* guides, int nf,
                              const int* tri, float* paint) {
  if (n < 1 || !chart || !effect || count < 0 || (count && !guides) || nf < 1 || !tri || !paint)
    return -1;
  struct Ink {
    double x, y, cut;
  };
  std::vector<Ink> uv(n);
  std::vector<int> slots(nf);
  for (int j = 0; j < count; ++j) {
    auto g = guides[j];
    if (g.mm >= 0)
      continue;
    double dx = g.row1 - g.row0, dy = 1.4 * (g.u1 - g.u0), len = std::hypot(dx, dy);
    if (!(len > 1.e-6 && g.width > 0))
      return -2;
    for (int i = 0; i < n; ++i) {
      auto [side, row, c, s] = chart[i];
      double u = std::atan2(s, c) * 8 / std::numbers::pi;
      double x = row - g.row0, y = 1.4 * std::remainder(u - .5 * (g.u0 + g.u1), 16.) + .5 * dy;
      double t = (dx * x + dy * y) / (len * len), fade = 4 * t * (1 - t);
      double d = ((dx * y - dy * x) / len - g.bow * fade) / g.width;
      double along = t * 1.68 - .68;
      double cut = 1.1 * (1 - effect[i].weight);
      uv[i] = {along, d * .89 - .11 + .18 * along * along, cut};
    }
    for (int f = 0; f < nf; ++f) {
      if (slots[f] == 3)
        continue;
      Ink a[3];
      for (int k = 0; k < 3; ++k) {
        int i = tri[3 * f + k];
        if (i < 0 || i >= n)
          return -3;
        a[k] = uv[i];
      }
      auto [lo, hi] = std::minmax({a[0].x, a[1].x, a[2].x});
      auto [bot, top] = std::minmax({a[0].y, a[1].y, a[2].y});
      if (hi < -.69 || lo > 1.01 || top < -.56 || bot > .63 || top - bot > 4 || hi - lo > 1)
        continue;
      float* dst = paint + 37 * f + 10 + 9 * slots[f]++;
      for (auto p : a) {
        *dst++ = float(p.x);
        *dst++ = float(p.y);
        *dst++ = float(p.cut);
      }
    }
  }
  return 0;
}
} // namespace ib::morph

export namespace ib::morph {
// Depth-tested fabric pass for the Lines preview. All lighting and ink
// coordinates belong to the deformed cloth, including on the rear panels.
struct Vertex {
  float x, y, z, light, rim, shade;
};
extern "C" void draw_trousers(int w, int h, unsigned char* rgb, float* depth, const Vertex* pos, const float* idx,
                              int count, unsigned char* tag) {
  for (int f = 0; f < count; ++f, idx += 37) {
    auto p = pos[int(idx[0])], q = pos[int(idx[1])], r = pos[int(idx[2])];
    float qx = q.x - p.x, qy = q.y - p.y, rx = r.x - p.x, ry = r.y - p.y, det = qx * ry - qy * rx;
    if (std::abs(det) < 1.e-7f)
      continue;
    int x0 = std::max(0, int(std::min({p.x, q.x, r.x}))), x1 = std::min(w - 1, int(std::max({p.x, q.x, r.x})));
    int y0 = std::max(0, int(std::min({p.y, q.y, r.y}))), y1 = std::min(h - 1, int(std::max({p.y, q.y, r.y})));
    for (int y = y0; y <= y1; ++y)
      for (int x = x0; x <= x1; ++x) {
        float dx = x + .5f - p.x, dy = y + .5f - p.y;
        float b = (dx * ry - dy * rx) / det, c = (dy * qx - dx * qy) / det, a = 1 - b - c;
        int k = y * w + x;
        float z = a * p.z + b * q.z + c * r.z;
        if (std::min({a, b, c}) < -.00001f || depth[k] >= z)
          continue;
        depth[k] = z;
        tag[k] = int(idx[3]);
        double light = p.light * a + q.light * b + r.light * c;
        double exposure = p.shade * a + q.shade * b + r.shade * c;
        double lit = ramp(.47, .52, light) * ramp(.42, .49, exposure);
        double base = ramp(-.25, -.16, light) * ramp(.09, .18, exposure);
        double crease = 0, pen = 0, glint = 0;
        double row = idx[4] * a + idx[6] * b + idx[8] * c;
        double side = idx[5] * a + idx[7] * b + idx[9] * c;
        bool relief = idx[10] == -2;
        if (relief) {
          double valley = idx[11] * a + idx[12] * b + idx[13] * c;
          double peak = idx[14] * a + idx[15] * b + idx[16] * c;
          double u = idx[17] * a + idx[18] * b + idx[19] * c;
          double v = idx[20] * a + idx[21] * b + idx[22] * c;
          double slope = std::sqrt(u*u + v*v);
          double narrow = 1 - ramp(.4, 2.45, slope);
          crease = .52 * ramp(1.7, 3.65, valley) * ramp(-3., 1., v);
          pen = .87 * ramp(2.6, 5.2, valley) * narrow;
          glint = .88 * ramp(2.55, 5.2, peak) * ramp(-.69, .50, light);
        }
        for (int j = 10; !relief && j < 37; j += 9) {
          auto t = idx + j;
          if (t[0] == 0 && t[1] == 0 && t[2] == 0 && t[3] == 0)
            break;
          double u = t[0] * a + t[3] * b + t[6] * c;
          double v = t[1] * a + t[4] * b + t[7] * c + .11 - .18 * u * u;
          double visibility = 1 - std::clamp((t[2] * a + t[5] * b + t[8] * c) / 1.1, 0., 1.);
          double extent = std::min(1 + u * 1.48, 1 - u);
          if (extent <= 0)
            continue;
          double edge = ramp(0, .22, extent) * visibility;
          double line = std::abs(v);
          glint = std::max(glint, edge * bell((v + .19) * 10) * ramp(.12, .64, extent));
          pen = std::max(pen, edge * (1 - ramp(.043, .112, line)));
          crease = std::max(crease, edge * ramp(-.05, .05, v) * (1 - ramp(.44 * extent, .44 * extent + .05, v)));
        }
        double t = (1 - .76 * crease) * (base * .31 + .69 * lit);
        double rim = (p.rim * a + q.rim * b + r.rim * c) * .04;
        // The tailored finish belongs to the staged pattern. Legacy face
        // records use (1,0) for all three corners.
        bool tailored = idx[4] != 1 || idx[6] != 1 || idx[8] != 1;
        if (tailored) {
          double roll = ramp(-.52, .78, light) * ramp(.08, .74, exposure);
          double seam = ramp(7, 11, row) * bell(side * 99);
          double hem = bell((row - 34.54) * 20);
          double shine = ramp(7, 11, row) * bell((side - .026) * 70);
          t = .61 * t + .28 * roll * (1 - .81 * crease) + .11 * ramp(.75, .91, light);
          t += (.25 * glint + .12 * shine + .15 * rim) * (.38 + .62 * roll);
          if (relief) {
            double fill = ramp(-.68, .68, light);
            t = .72 * t + .28 * fill * (.68 + .32 * exposure) * (1 - crease);
            t += glint * .095 - .085 * (1 - exposure);
          } else {
            t -= .15 * (1 - exposure);
          }
          t = std::clamp(t, 0., 1.);
          pen = std::max(pen, .74 * std::max(seam, hem));
        }
        for (int ch = 0; ch < 3; ++ch) {
          constexpr double ink[] = {10, 17, 29}, dark[] = {23, 39, 58}, blue[] = {60, 88, 113};
          double tone = std::lerp(dark[ch], blue[ch], t + rim);
          if (tailored) {
            constexpr double low[] = {13, 19, 34}, high[] = {52, 72, 96};
            tone = std::lerp(low[ch], high[ch], t + rim);
          }
          rgb[3 * k + ch] = static_cast<unsigned char>(std::lerp(tone, ink[ch], pen * .96));
        }
      }
  }
}
} // namespace ib::morph
