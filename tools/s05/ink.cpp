#include <cmath>
#include <algorithm>
#include <cstdint>
using namespace std;
struct V {
  float x, y, z;
  V operator+(V b) const { return {x + b.x, y + b.y, z + b.z}; }
  V operator-(V b) const { return {x - b.x, y - b.y, z - b.z}; }
  V operator*(float f) const { return {x * f, y * f, z * f}; }
};
float dot(V a, V b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
float sat(float x) {
  return min(1.f, max(0.f, x));
}
float smooth(float l, float h, float x) {
  float v = sat((x - l) / (h - l));
  return v * v * (3 - 2 * v);
}
float sq(float x) {
  return x * x;
}
float bell(float x) {
  return expf(-x * x);
}
V mix(V a, V b, float t) {
  return a + (b - a) * t;
}
V unit(V a) {
  return a * (1 / sqrtf(1e-10f + dot(a, a)));
}
struct Vert {
  V p, n;
  float tone;
};
struct Tri {
  float i, j, k, m, U[6];
};
struct G {
  float z;
  int id;
  V n, r, c;
  float tag, u, v;
  int face;
};
static_assert(sizeof(G) == 60);
using byte_t = uint8_t;
V texel(const byte_t* base, int w, int h, float u, float v) {
  float x = sat(u) * (w - 1), y = sat(v) * (h - 1);
  int i = min((int)x, w - 2), j = min((int)y, h - 2);
  auto read = [&](int a) {
    auto p = base + a * 3;
    return V{float(p[0]), float(p[1]), float(p[2])};
  };
  int k = i + j * w;
  return mix(mix(read(k), read(k + 1), x - i), mix(read(k + w), read(k + w + 1), x - i), y - j);
}
extern "C" void raster(int w, int h, int nt, Vert* v, V* rest, Tri* tt, byte_t* tex, G* g) {
  for (int i = 0; i < nt; i++) {
    Tri t = tt[i];
    int ia = t.i, ib = t.j, ic = t.k, mat = t.m;
    auto a = v[ia], b = v[ib], c = v[ic];
    auto p = a.p, q = b.p, r = c.p;
    int L = max(0, (int)floorf(min({p.x, q.x, r.x}))), R = min(w - 1, (int)ceilf(max({p.x, q.x, r.x})));
    int T = max(0, (int)floorf(min({p.y, q.y, r.y}))), B = min(h - 1, (int)ceilf(max({p.y, q.y, r.y})));
    if (L > R || T > B)
      continue;
    auto e = q - p, f = r - p;
    float det = e.x * f.y - e.y * f.x;
    if (abs(det) < 1e-7f)
      continue;
    float inv = 1 / det;
    for (int y = T; y <= B; y++)
      for (int x = L; x <= R; x++) {
        float dx = x + .5f - p.x, dy = y + .5f - p.y;
        float s = (dx * f.y - dy * f.x) * inv, u = (dy * e.x - dx * e.y) * inv, a0 = 1 - s - u;
        if (min({a0, s, u}) < -.00001f)
          continue;
        G& o = g[y * w + x];
        float z = p.z * a0 + q.z * s + r.z * u;
        if (z < .02f || (o.z && o.z < z))
          continue;
        o.r = {};
        o.c = {};
        o.z = z;
        o.n = unit(a.n * a0 + b.n * s + c.n * u);
        o.tag = a.tone * a0 + b.tone * s + c.tone * u;
        o.face = i;
        o.u = t.U[0] * a0 + t.U[2] * s + t.U[4] * u;
        o.v = 1 - t.U[1] * a0 - t.U[3] * s - t.U[5] * u;
        if (mat == 5) {
          o.id = 11; // footwear, no skin UV or rest vertex required
          continue;
        }
        if (mat == 4) {
          o.id = o.tag >= 2.7 ? 8 : 7;
          continue;
        }
        o.r = rest[ia] * a0 + rest[ib] * s + rest[ic] * u;
        if (mat == 3) {
          o.id = 6;
          continue;
        }
        if (mat) {
          o.id = 4 + mat - 1;
          continue;
        }
        o.c = texel(tex, 4096, 4096, o.u, o.v);
        // Treat the eye opening as a region of the face itself, including
        // the corners and lash line. It writes the same depth as the cheek.
        float X = abs(o.r.x), Z = o.r.z;
        if (X > 7 && X < 43 && Z > 383 && Z < 414 && o.r.y > 13 &&
            abs(o.r.y - (39.65f - .0118f * X * X + .16f * (Z - 397))) < 6.4f) {
          o.id = 1;
          float u = (40.f - X) / 28.3f;
          if (u > 0 && u < 1) {
            float taper = powf(sinf(3.14159265f * u), .65f);
            float v = (4.55f + (399.7f - 4.9f * u - Z) / taper) / 11.9f;
            if (v >= 0 && v <= 1) {
              o.id = o.r.x > 0 ? 4 : 5;
              o.u = u;
              o.v = v;
            }
          }
          continue;
        }
        if (o.r.z > 310 && o.r.z < 355 && abs(o.r.x) < 26 && o.r.y > -30 && o.c.x < 56)
          o.id = 10;
        else if (o.r.z > 285 && o.c.x > o.c.y + 6 && o.c.x > 70)
          o.id = 1;
        else if (o.r.z > 321 && (o.c.z > o.c.y || o.r.z > 338))
          o.id = 2;
        else
          o.id = (o.c.y > 93 && o.c.z < o.c.y + 5 && o.c.x > 88) ? 9 : 3;
      }
  }
}
const V ink = {12, 10, 22};
// Keep the iris round in camera space. Eyelids and occlusion still
// come from the deforming three-dimensional mesh.
V eye(G p, int x, int y, const float* pupil, float close) {
  float u = p.u, v = p.v, ax = abs(u - .5f) * 2;
  float X = (x + .5f - pupil[0]) / pupil[2], Y = (y + .5f - pupil[1]) / pupil[3];
  float d = hypotf(X, Y);
  float lid = .153f + .115f * sq(ax) + .60f * close + .05f * (.5f - u);
  V sclera = mix({139, 128, 139}, {226, 222, 215}, smooth(lid, lid + .38f, v));
  V iris = mix({21, 19, 34}, {69, 80, 103}, smooth(-.62, .72, Y));
  iris = mix(iris, {9, 8, 18}, max(smooth(.80f, .99f, d), smooth(.26f, .155f, d)));
  iris = iris + V{10, 12, 16} * (smooth(.21, .5, Y) * bell((d - .59f) * 7));
  iris = mix(iris, {150, 157, 166}, .60f * smooth(.12, .025, hypotf(X + .36f, Y + .02f)));
  V c = mix(sclera, iris, smooth(1.03f, .94f, d));
  c = mix(c, {19, 12, 27}, .73f * smooth(lid + .30f, lid + .08f, v));
  c = mix(c, {73, 42, 51}, smooth(.85f, .995f, v) * .68f);
  return mix(c, {14, 8, 19}, smooth(lid + .048f, lid - .007f, v));
}
extern "C" void paint(int w, int h, G* g, byte_t* rgb, const float* pupils, float close) {
  float scale = w / 1280.f;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      int i = y * w + x;
      G p = g[i];
      int id = p.id;
      if (!id)
        continue;
      V n = p.n, q = p.r;
      float l = dot(n, {-.46, .69, .50}), rim = smooth(.52, .01, abs(n.z));
      float dark = 0, light = 0, line = 0, crease = 0, shadow = 0;
      bool hand = id == 7, face = id == 1, skin = hand || face;
      if (x >= 4 && y >= 4 && x < w - 4 && y < h - 4) {
        int ring[] = {-1, 1, w, -w, -w - 1, w + 1, w - 1, 1 - w};
        for (int j = 0; j < 8; j++) {
          int o = ring[j];
          auto& a = g[i + o];
          auto& b = g[i + o * 2];
          float weight = j < 4 ? 1.f : .62f;
          float dz = (a.z == 0 ? 1 : a.z - p.z);
          bool diff = !(a.id + id == 5 && (id == 2 || id == 3)) && a.id != id && !(a.id == 3 && id == 8) &&
                      !(a.id == 8 && id == 3);
          float edge = dz > .009f ? 1.f : diff ? .92f : 0;
          line = max(line, weight * edge);
          if (b.id != id || b.z > p.z + .014f)
            line = max(line, weight * (skin ? .28f : .63f));
          if (a.id == id && b.id == id) {
            float bend = 1 - dot(n, b.n);
            crease = max(crease, weight * smooth(.08, .62, bend));
          }
          if (x >= 14 && y >= 14 && x < w - 14 && y < h - 14) {
            auto& s = g[i + o * 8];
            if (s.id == id) {
              V delta = n - s.n;
              float u = j % 2 == 0 ? 1 : -1;
              float convex = (j < 2 ? delta.x * u : j < 4 ? delta.y * u : 0.f);
              dark += max(0.f, -convex) * .5f;
              light += max(0.f, convex) * .5f;
            }
          }
        }
        for (int m = 1; m <= 4; m++) {
          int yy = y - 4 * m;
          if (yy < 0 || x < 10)
            break;
          auto& a = g[yy * w + x - 2 * m];
          if (a.id && a.z < p.z - .008f && a.z > p.z - .25f)
            shadow = max(shadow, (1.f - .13f * m) * (a.id != id ? 1.f : .48f));
        }
      }
      V c;
      if (id == 10) {
        c = mix({14, 9, 19}, {50, 28, 40}, sat(.37f + l * .41f));
        line *= .28f;
      } else if (id == 11) {
        float b = 13 + 14 * smooth(.05, .13, l) + 14 * smooth(.50, .58, l)
                      + 17 * smooth(.82, .92, l) + 7 * rim;
        c = {b, b+7, b+20};
        line = max(line, .6f * crease);
      } else if (face) {
        float X = abs(q.x), Z = q.z;
        float socket = bell((X - 25) * .056f) * bell((Z - 396) * .076f) * smooth(8, 28, q.y);
        float blush = bell((X - 28) * .059f) * bell((Z - 381) * .090f) * smooth(2, 27, q.y);
        // Treat the face as two planes under a broad fringe shadow.
        float graphic = smooth(383, 396, Z) * smooth(423, 414, Z) * smooth(45, 34, X) * smooth(5, 20, q.y);
        float plane = smooth(-.23f, -.15f, l + .13f * n.z);
        plane += (.87f - plane) * graphic;

        float mask = smooth(.16f, .89f, shadow + .40f * socket);
        c = mix({173, 113, 120}, {246, 213, 196}, plane);
        c = mix(c, {116, 73, 91}, .24f * socket + .29f * mask);
        c = mix(c, {177, 85, 90}, .17f * blush);
        float cheek = smooth(7, 23, X) * smooth(43, 32, X) * smooth(5, 24, q.y);
        float hatchZ = Z - 386.f + .24f * (X - 26);
        c = mix(c, {112, 66, 79}, cheek * .26f * smooth(0, 2, hatchZ) * smooth(6, 4, hatchZ));
        c = mix(c, {255, 246, 214}, .74f * bell((Z - 378) * 1.25f) * bell((q.x - 3) * .65f) * smooth(42, 50, q.y));
        if (q.y > 14 && X > 8 && X < 44 && Z > 386 && Z < 418) {
          // Art-directed lid fold, shadow and tapered eyebrow.
          float u = sat((40 - X) / 28.3f);
          float xx = powf(sinf(3.1415926f * u), .65f);
          float top = 399.7f - 4.9f * u + 4.55f * xx;
          float root = Z - top;
          float brow = 409.55f + .298f * (X - 25) - .014f * sq(X - 30);
          float browband = smooth(9, 17, X) * smooth(42, 32, X);
          c = mix(c, {74, 36, 55}, .31f * bell((root - 1.6f) * .42f) * xx);
          c = mix(c, {74, 36, 55}, .70f * bell((root - 2.95f) * 2.34f) * xx);
          c = mix(c, {34, 17, 29}, smooth(1.19f, .32f, abs(Z - brow)) * browband);
          c = mix(c, {32, 18, 32}, .83f * bell(root * 1.41f) * smooth(.9f, .3f, u));
          if (root < -6 && u > .25f)
            line *= .28f;
          if (root > 1.3f && X < 41 && Z < 417)
            line *= .1f;
        }
        if (q.y > 24 && X < 20 && Z > 342 && Z < 369) {
          float fill = bell((Z - 356) * .098f) * smooth(20, 12, X);
          c = mix(c, {241, 207, 190}, .94f * fill);
          crease *= 1 - fill;
          line *= 1 - fill;
          float lip = 356.1f - .024f * X * X;
          float z = Z - lip;
          float width = smooth(14, 8, X);
          c = mix(c, {187, 106, 108}, .32f * width * bell(z / 3.3f));
          c = mix(c, {53, 25, 39}, .94f * smooth(1.0, .22, abs(z)) * width);
          c = c + V{33, 32, 31} * (bell((z + 2.35f) * 1.6f) * bell(X / 6.f));
        }
        c = c + V{8, 6, 6} * (rim * .6f);
        line = max(line, crease * .68f * (Z > 385 && Z < 417 && X < 43 ? .13f : 1.f));
      } else if (id == 2) {
        float b = sat(.29f + l * .33f + .19f * smooth(.24, .33, l) + .13f * rim - .39f * dark);
        c = mix({7, 7, 18}, {44, 64, 96}, b);
        c = c + V{10, 12, 17} * (smooth(.65, .82, l) + .55f * light);
        c = mix(c, {3, 3, 11}, sat(.54f * shadow + .6f * dark));
        line = max(line, crease * .94f);
      } else if (id == 4 || id == 5) {
        c = eye(p, x, y, pupils + 4 * (id - 4), close);
        line *= p.v > .62f ? .28f : .86f;
      } else if (id == 6) {
        c = mix({32, 8, 21}, {152, 41, 50}, smooth(-.4, .84, l));
        line *= .18f;
        c = c + V{96, 75, 58} * smooth(.74, .97, l);
      } else if (hand) {
        float flat = smooth(-.11f, .24f, l + .1f * n.z);
        c = mix({165, 105, 115}, {225, 188, 173}, flat);
        float side = abs(p.u), tip = 1 - p.v;
        float nail = powf(sq(sq(side / .72f)) + sq(sq((tip - 7.9f) / 5.68f)), .25f);
        if (tip < 15) {
          c = mix(c, {224, 173, 165}, smooth(1, .82, nail) * .43f);
          c = mix(c, {98, 46, 57}, bell((nail - .974f) * 9.1f) * .39f);
          c = mix(c, {255, 228, 201}, .53f * smooth(1.02f, .87f, nail) * smooth(4.2, 2.1, tip));
        }
        float joint = max(0.f, p.tag - 1.f);
        if (tip > 15 && tip < 85)
          c = mix(c, {108, 63, 73}, joint * .58f * smooth(1, .23, side));
        if (tip > 90)
          c = mix(c, {251, 226, 204}, smooth(.12, .48, joint) * .93f);
        c = mix(c, {78, 42, 52}, sat(.68f * dark + .46f * smooth(.28, .58, shadow)));
        line = max(line, crease * .55f);
      } else {
        float b = .16f + .24f * smooth(-.28, -.08, l) + .34f * smooth(.33, .55, l) + .10f * smooth(.81, .95, l);
        if (id == 9) {
          c = mix({70, 58, 65}, {211, 210, 175}, b);
        } else {
          c = mix({6, 6, 15}, {53, 72, 91}, b);
          c = c + V{19, 23, 26} * (.45f * rim + .37f * light + .17f * (p.c.z - 62) / 25);
          if (id == 8)
            c = c * .74f;
        }
        c = mix(c, ink, sat(.78f * dark + .52f * shadow));
        if (id != 9) {
          c = c * .88f;
          if (id == 3) {
            float x = abs(q.x);
            float seam = x - (91 + .19f * (q.z - 225) + .0015f * sq(q.z - 225));
            float focus = bell((q.z - 254) / 43) * bell((q.y + 1) / 31);
            c = mix(c, ink, focus * (.78f * bell(seam / 1.05f) + .23f * bell(seam / 4.7f)));
            c = c + V{18, 22, 25} * (focus * bell((seam - 4.3f) / 1.9f));
          }
        }
        line = max(line, .88f * crease);
      }
      float hatch = sin((x * .55f + y * .83f) * 1.55f / scale + .6f * sin(y * .14f));
      float level = sat(.65f * dark + .4f * shadow + .21f * (1 - l) - .28f);
      if (id == 3 || id == 9 || skin)
        c = mix(c, ink, level * smooth(.32, .86, hatch) * .65f);
      c = mix(c, skin ? V{31, 15, 23} : V{6, 5, 15}, line * .99f);
      auto tobyte = [](float v) { return byte_t(max(0.f, min(255.f, v))); };
      auto o = rgb + 3 * i;
      o[0] = tobyte(c.x);
      o[1] = tobyte(c.y);
      o[2] = tobyte(c.z);
    }
}
struct Point {
  float i, j, k, a, b, c, r, l;
  V col;
  float weight;
};
extern "C" void draw(int w, int h, Vert* v, G* g, byte_t* rgb, int n, Point* p) {
  auto pos = [&](Point a) { return v[(int)a.i].p * a.a + v[(int)a.j].p * a.b + v[(int)a.k].p * a.c; };
  for (int i = 0; i < n; ++i) {
    auto a = p[2 * i], b = p[2 * i + 1];
    auto j = pos(a), k = pos(b), d = k - j;
    float dd = d.x * d.x + d.y * d.y;
    if (dd > 90 || dd < .00001f)
      continue;
    float scale = w / 1280.f;
    float r = scale * max(a.r, b.r) + .6f;
    for (int y = max(0, int(min(j.y, k.y) - r)); y <= min(h - 1, int(max(j.y, k.y) + r)); ++y)
      for (int x = max(0, int(min(j.x, k.x) - r)); x <= min(w - 1, int(max(j.x, k.x) + r)); ++x) {
        int l = y * w + x;
        G& o = g[l];
        if (o.id != a.l)
          continue;
        float t = sat(((x + .5f - j.x) * d.x + (y + .5f - j.y) * d.y) / dd);
        V s = j + d * t;
        float vis = smooth(.005, .001, abs(o.z - s.z));
        float width = scale * (a.r * (1 - t) + b.r * t);
        float cover = sat(width + .53f - hypotf(x + .5f - s.x, y + .5f - s.y));
        float alpha = (a.col.x > 74 ? (a.l == 7 ? .28f : .46f) : 1.f) * vis * cover * a.weight *
                      min(1.f, .48f + .44f * sqrtf(dd));
        if (alpha == 0)
          continue;
        auto u = rgb + 3 * l;
        u[0] += (a.col.x - u[0]) * alpha;
        u[1] += (a.col.y - u[1]) * alpha;
        u[2] += (a.col.z - u[2]) * alpha;
      }
  }
}

// Orthographic visibility for the sewn garment, using the same actor as the beauty pass.
extern "C" void project_depth(int size, float* buffer, const V* v, const Tri* faces, int count) {
  for (int i = 0; i < count; ++i) {
    auto t = faces[i];
    V p = v[int(t.i)], q = v[int(t.j)], r = v[int(t.k)];
    V a = q - p, b = r - p;
    float d = a.x * b.y - a.y * b.x;
    if (abs(d) < 1.e-7f)
      continue;
    int x0 = max(0, int(min({p.x, q.x, r.x}))), x1 = min(size - 1, int(max({p.x, q.x, r.x})));
    int y0 = max(0, int(min({p.y, q.y, r.y}))), y1 = min(size - 1, int(max({p.y, q.y, r.y})));
    for (int y = y0; y <= y1; ++y)
      for (int x = x0; x <= x1; ++x) {
        float dx = x + .5f - p.x, dy = y + .5f - p.y;
        float u = (dx * b.y - dy * b.x) / d, z = (dy * a.x - dx * a.y) / d;
        if (min({u, z, 1-u-z}) >= -.00001f) {
          auto& depth = buffer[y * size + x];
          depth = max(depth, p.z + a.z * u + b.z * z);
        }
      }
  }
}
