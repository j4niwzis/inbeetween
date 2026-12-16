// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.illustration_io;
import std;
export import inbetween.actor;

export namespace ib::illustration {
using namespace drape;
// The study uses little-endian IEEE arrays. Keep binary I/O at the boundary.
class Reader {
  std::istream& source;

 public:
  explicit Reader(std::istream& s) : source(s) {
    static_assert(std::endian::native == std::endian::little && sizeof(float) == 4 && sizeof(double) == 8 &&
                  sizeof(int) == 4);
  }
  template <class T> void read(T* dst, std::size_t count) {
    static_assert(std::is_trivially_copyable_v<T>);
    // basic_istream::read accepts only a character buffer.
    if (count && !source.read(reinterpret_cast<char*>(dst), std::streamsize(sizeof(T) * count)))
      throw std::runtime_error("Truncated input");
  }
  template <class T> T get() {
    T value;
    read(&value, 1);
    return value;
  }
  template <class T> void block(std::vector<T>& data, int n) {
    require(n >= 0 && std::size_t(n) <= 128 * 1024 * 1024 / sizeof(T), "Invalid array length");
    data.resize(n);
    read(data.data(), n);
  }
  template <class T> void table(std::vector<T>& data) { block(data, get<int>()); }
};
void check_index(float x, std::size_t size) {
  require(x >= 0 && x < size && x == std::floor(x), "Invalid triangle index");
}
void check_faces(const Faces& f, std::size_t n) {
  for (auto t : f)
    for (int i : t.id)
      require(i >= 0 && std::size_t(i) < n, "Invalid topology");
}
Take load_take(std::istream& stream) {
  static_assert(sizeof(Action) == (24 + 9 + 22 * 12 + 2 * 33) * sizeof(double));
  static_assert(sizeof(ink::Point) == 48 && sizeof(ink::Tri) == 40 && sizeof(ink::V) == 12);
  Reader r(stream);
  auto magic = r.get<std::array<char, 8>>();
  require(std::string_view(magic.data(), 8) == "IBSUIT01", "Unknown suit format");
  Take take;
  auto& m = take.model;
  r.table(m.bind);
  int n = int(m.bind.size());
  require(n > 0 && n <= 250000, "Invalid bind mesh");
  r.block(m.weights, n);
  m.bones = r.get<decltype(m.bones)>();
  r.table(m.body);
  r.table(m.suit);
  check_faces(m.body, n);
  check_faces(m.suit, n);
  for (int i = 0; i < 2; i++) {
    r.table(m.loops[i]);
    for (int j : m.loops[i])
      require(j >= 0 && j < n, "Invalid cuff");
    r.table(m.hands[i]);
    require(m.hands[i].size() >= 40, "Invalid palm");
  }
  for (auto& h : m.hands)
    n += int(h.size()) + 17 * 36;
  for (auto& layer : m.layers) {
    r.table(layer);
    for (auto pair : layer)
      for (int j : pair)
        require(j >= 0 && j < n, "Invalid midpoint");
    n += int(layer.size());
  }
  r.table(m.jacket);
  check_faces(m.jacket, n);
  r.table(m.rest);
  require(m.rest.size() == std::size_t(n), "Incorrect rest shape");
  r.block(m.flutes, n);
  r.block(m.tone, n);
  r.table(m.triangles);
  for (auto t : m.triangles) {
    for (float j : {t.i, t.j, t.k})
      check_index(j, n);
    check_index(t.m, 6);
    for (float u : t.U)
      require(std::isfinite(u), "Invalid texture coordinate");
  }
  r.table(m.lines);
  require(m.lines.size() % 2 == 0, "Unpaired stroke");
  for (auto p : m.lines) {
    for (float j : {p.i, p.j, p.k})
      check_index(j, n);
    for (float v : {p.a, p.b, p.c, p.r, p.l, p.col.x, p.col.y, p.col.z, p.weight})
      require(std::isfinite(v), "Invalid stroke");
  }
  r.block(m.texture, 4096 * 4096 * 3);
  take.first = r.get<int>();
  require(take.first >= 0 && take.first < 100000000, "Invalid take start");
  r.table(take.track);
  require(!take.track.empty(), "Empty motion");
  return take;
}
struct Sample {
  Surface body, cloth;
  std::vector<float> panels;
};
Sample read_sample(std::istream& stream) {
  Reader r(stream);
  Sample sample;
  for (auto s : {&sample.body, &sample.cloth}) {
    auto count = [&](int limit) {
      float v = r.get<float>();
      require(v > 0 && v < limit && v == std::floor(v), "Invalid stream count");
      return int(v);
    };
    int n = count(1000000), m = count(2000000);
    std::vector<ink::V> data;
    r.block(data, n);
    for (auto p : data)
      s->points.push_back({p.x, p.y, p.z});
    for (int j = 0; j < m; j++) {
      auto t = r.get<std::array<float, 4>>();
      for (int k = 0; k < 3; k++)
        check_index(t[k], n);
      s->faces.push_back({int(t[0]), int(t[1]), int(t[2])});
      if (s == &sample.cloth)
        sample.panels.push_back(5 + t[3]);
    }
    validate(*s);
  }
  return sample;
}
Patterns load_patterns(const std::filesystem::path& path) {
  Patterns result;
  int i = 0;
  for (auto name : {"standing.fold", "half.fold", "squat.fold"}) {
    std::ifstream in(path / name);
    for (std::string row; std::getline(in, row);) {
      std::istringstream s(row.substr(0, row.find('#')));
      s >> std::ws;
      if (s.eof())
        continue;
      Guide g;
      require(bool(s >> g.row0 >> g.u0 >> g.row1 >> g.u1 >> g.bow >> g.width >> g.mm), "Invalid fold");
      s >> std::ws;
      require(s.eof(), "Extra fold field");
      result[i].push_back(g);
    }
    require(!result[i++].empty(), "Missing fold file");
  }
  return result;
}
std::vector<Legs> load_legs(const std::filesystem::path& path, int first, int count) {
  require(count > 0 && count < 1000000, "Invalid leg track length");
  std::vector<Legs> result(count);
  for (int side = 0; side < 2; side++) {
    std::ifstream file(path / (side ? "Rleg.txt" : "Lleg.txt"));
    for (int k = 0; k < count; k++) {
      int frame;
      require(bool(file >> frame) && frame == first + k, "Unmatched joint track");
      auto& l = result[k][side];
      for (auto p : {&l.hip, &l.knee, &l.ankle})
        require(bool(file >> p->x >> p->y >> p->z), "Invalid leg track");
    }
  }
  return result;
}
} // namespace ib::illustration
