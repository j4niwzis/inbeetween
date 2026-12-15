// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.archive;

import std;
export import inbetween.bake;
import inbetween.math;

export namespace ib::bake {
namespace archive {
namespace fs = std::filesystem;
inline constexpr std::size_t limit = 256u * 1024 * 1024;
inline constexpr std::uint32_t version = 1;

// Wire fields have a fixed width and little-endian order. Object padding
// and worker-dependent container capacities never enter the archive.
inline std::uint64_t checksum(std::string_view bytes) {
  std::uint64_t h = 14695981039346656037ull;
  for (unsigned char b : bytes)
    h = (h ^ b) * 1099511628211ull;
  return h;
}
struct Writer {
  std::string bytes;
  template <std::unsigned_integral T> void put(T v) {
    for (std::size_t i = 0; i < sizeof(T); ++i)
      bytes.push_back(std::bit_cast<char>(static_cast<unsigned char>(v >> (8 * i))));
  }
  void number(std::size_t n) {
    if (n > limit)
      throw std::length_error("Bake field too large");
    put(static_cast<std::uint32_t>(n));
  }
  void text(std::string_view s) {
    number(s.size());
    bytes.append(s);
  }
  void fraction(Rational x) {
    put(std::bit_cast<std::uint64_t>(x.numerator()));
    put(std::bit_cast<std::uint64_t>(x.denominator()));
  }
  void vector(Vec3 v) {
    for (auto x : {v.x, v.y, v.z})
      put(std::bit_cast<std::uint32_t>(x));
  }
};
struct Reader {
  std::string_view bytes;
  template <std::unsigned_integral T> T get() {
    if (bytes.size() < sizeof(T))
      throw std::invalid_argument("Truncated bake field");
    T x{};
    for (std::size_t i = 0; i < sizeof(T); ++i)
      x |= static_cast<T>(static_cast<unsigned char>(bytes[i])) << (8 * i);
    bytes.remove_prefix(sizeof(T));
    return x;
  }
  auto number() { return get<std::uint32_t>(); }
  Rational fraction() {
    auto n = std::bit_cast<std::int64_t>(get<std::uint64_t>());
    auto d = std::bit_cast<std::int64_t>(get<std::uint64_t>());
    Rational r(n, d);
    if (n != r.numerator() || d != r.denominator())
      throw std::invalid_argument("Noncanonical time");
    return r;
  }
  Vec3 vector() {
    return {std::bit_cast<float>(number()), std::bit_cast<float>(number()), std::bit_cast<float>(number())};
  }
};
inline Writer header(const Key& key) {
  key.validate();
  Writer out;
  out.text("Inbetween surface");
  out.put(version);
  out.text(key.build);
  out.text(key.platform);
  out.text(key.backend);
  out.text(key.floating_point);
  out.put(key.solver);
  out.put(key.topology);
  out.number(key.inputs.size());
  for (auto input : key.inputs) {
    out.put(input.id);
    out.put(input.revision);
  }
  out.put(std::to_underlying(key.length));
  out.text("seconds");
  out.text("binary32");
  out.put(std::to_underlying(key.quality));
  out.fraction(key.rate.hz());
  out.fraction(key.start.seconds);
  out.fraction(key.map.offset.seconds);
  out.fraction(key.map.scale);
  out.put(key.count);
  return out;
}

// Also bound decoded memory. A single shared face table can expand
// substantially when materialized in a mesh for every sample.
inline void dimensions(std::size_t frames, std::size_t vertices, std::size_t faces) {
  if (!vertices || !faces || vertices > limit / sizeof(Vertex) || faces > limit / sizeof(Quad) ||
      frames > limit / (sizeof(Surface) + vertices * sizeof(Vertex) + faces * sizeof(Quad)))
    throw std::length_error("Unsupported bake dimensions");
}
} // namespace archive

inline std::string encode(const Clip& clip) {
  auto out = archive::header(clip.key());
  const auto& base = clip[0].mesh;
  archive::dimensions(clip.key().count, base.vertices.size(), base.faces.size());
  out.number(base.vertices.size());
  out.number(base.faces.size());
  for (const auto& f : base.faces) {
    for (auto index : {f.a, f.b, f.c, f.d})
      out.number(index);
    out.put(f.material);
  }
  for (auto i : std::views::iota(0u, clip.key().count)) {
    const auto& frame = clip[i];
    for (const auto& v : frame.mesh.vertices) {
      out.vector(v.position);
      out.vector(v.normal);
    }
    out.number(frame.contacts.size());
    for (const auto& e : frame.contacts) {
      out.fraction(e.time.seconds);
      out.put(e.id);
      out.put(e.source);
      out.vector(e.point);
    }
    if (out.bytes.size() > archive::limit - 8)
      throw std::length_error("Bake size limit exceeded");
  }
  out.put(archive::checksum(out.bytes));
  return std::move(out.bytes);
}

inline Clip decode(std::string_view bytes, const Key& expected) {
  auto header = archive::header(expected);
  if (bytes.size() > archive::limit || bytes.size() < header.bytes.size() + 8 || !bytes.starts_with(header.bytes))
    throw std::invalid_argument("Incompatible bake manifest");
  auto footer = archive::Reader{bytes.substr(bytes.size() - 8)};
  bytes.remove_suffix(8);
  if (archive::checksum(bytes) != footer.get<std::uint64_t>())
    throw std::invalid_argument("Damaged bake");
  archive::Reader in{bytes.substr(header.bytes.size())};
  const auto n = in.number(), m = in.number();
  archive::dimensions(expected.count, n, m);
  const auto required = 17ull * m + (24ull * n + 4) * expected.count;
  if (in.bytes.size() < required)
    throw std::invalid_argument("Missing bake samples");
  std::vector<Quad> faces(m);
  for (auto& f : faces)
    f = {in.number(), in.number(), in.number(), in.number(), in.get<unsigned char>()};
  std::vector<Surface> frames(expected.count);
  for (auto& frame : frames) {
    frame.mesh.faces = faces;
    frame.mesh.vertices.resize(n);
    for (auto& v : frame.mesh.vertices)
      v = {in.vector(), in.vector()};
    auto count = in.number();
    if (count > in.bytes.size() / 44)
      throw std::invalid_argument("Truncated event table");
    frame.contacts.resize(count);
    for (auto& e : frame.contacts)
      e = {{in.fraction()}, in.get<std::uint64_t>(), in.get<std::uint64_t>(), in.vector()};
  }
  if (!in.bytes.empty())
    throw std::invalid_argument("Unexpected bake suffix");
  return Clip(expected, std::move(frames));
}

inline Clip load(const std::filesystem::path& path, const Key& expected) {
  auto size = std::filesystem::file_size(path);
  if (size > archive::limit)
    throw std::length_error("Bake size limit exceeded");
  std::string data(static_cast<std::size_t>(size), '\0');
  std::ifstream in(path, std::ios::binary);
  if (!in.read(data.data(), data.size()) || in.peek() != std::char_traits<char>::eof())
    throw std::runtime_error("Incomplete bake read");
  return decode(data, expected);
}

// Validate the actual file before publishing. Exclusive creation also
// keeps two writers from truncating each other's staged data.
inline void install(const std::filesystem::path& path, const Key& expected, std::string_view data) {
  if (data.size() > archive::limit)
    throw std::length_error("Bake size limit exceeded");
  auto temp = path;
  temp += ".pending";
  std::ofstream out(temp, std::ios::binary | std::ios::noreplace);
  if (!out)
    throw std::runtime_error("Cannot stage bake");
  try {
    out.write(data.data(), data.size());
    out.close();
    if (!out)
      throw std::runtime_error("Incomplete bake write");
    (void)load(temp, expected);
    std::filesystem::rename(temp, path);
  } catch (...) {
    out.close();
    std::error_code ec;
    std::filesystem::remove(temp, ec);
    throw;
  }
}
inline void save(const std::filesystem::path& path, const Clip& clip) {
  install(path, clip.key(), encode(clip));
}
} // namespace ib::bake
