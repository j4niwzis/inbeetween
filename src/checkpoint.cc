// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.checkpoint;
import std;
export import inbetween.timeline;

export namespace ib {
// Codecs write fields explicitly. Object padding, pointers and container
// internals cannot be persisted as part of a solver state.
class CheckpointWriter {
  std::string bytes_;

 public:
  void word(std::uint64_t x) {
    for (int i = 0; i < 8; ++i) {
      bytes_.push_back(std::bit_cast<char>(static_cast<unsigned char>(x)));
      x >>= 8;
    }
  }
  void integer(std::int64_t x) { word(std::bit_cast<std::uint64_t>(x)); }
  void real(double x) { word(std::bit_cast<std::uint64_t>(x)); }
  void fraction(Rational x) {
    integer(x.numerator());
    integer(x.denominator());
  }
  std::string finish() && { return std::move(bytes_); }
};
class CheckpointReader {
  std::string_view bytes_;

 public:
  explicit CheckpointReader(std::string_view bytes) : bytes_(bytes) {}
  std::uint64_t word() {
    if (bytes_.size() < 8)
      throw std::invalid_argument("Truncated checkpoint");
    std::uint64_t x{};
    for (int i = 0; i < 8; ++i)
      x |= std::uint64_t(static_cast<unsigned char>(bytes_[i])) << (8 * i);
    bytes_.remove_prefix(8);
    return x;
  }
  std::int64_t integer() { return std::bit_cast<std::int64_t>(word()); }
  double real() { return std::bit_cast<double>(word()); }
  Rational fraction() {
    const auto n = integer();
    return Rational(n, integer());
  }
  bool empty() const { return bytes_.empty(); }
};

struct HistoryBudget {
  std::size_t ram_bytes, disk_bytes;
  std::uint64_t every;
  std::filesystem::path directory;
};
struct HistoryUsage {
  std::size_t ram_bytes{}, disk_bytes{}, entries{}, rejected{}, write_failures{};
};
enum class RestoreSource { initial, memory, disk };

namespace history {
struct Key {
  SceneTime time;
  std::uint64_t branch;
  auto operator<=>(const Key&) const = default;
};

// The in-memory index belongs to a single history family. A file from
// another family is never discovered by scanning a shared directory.
class Cache {
  using Queue = std::list<Key>;
  struct Entry {
    std::size_t size;
    std::uint64_t digest;
    std::string bytes;
    std::filesystem::path file;
    Queue::iterator position;
  };
  using Index = std::map<Key, Entry>;
  HistoryBudget limit_;
  HistoryUsage usage_;
  Index entries_;
  Queue ram_, disk_;
  mutable std::mutex lock_;
  std::uint64_t serial_{}, branch_{};

  // Detect accidental damage and swapped files against a trusted index.
  static std::uint64_t checksum(std::string_view bytes) {
    std::uint64_t x = 14695981039346656037ull;
    for (unsigned char c : bytes)
      x = (x ^ c) * 1099511628211ull;
    return x;
  }
  void discard(Index::iterator i) {
    auto& e = i->second;
    if (e.file.empty()) {
      ram_.erase(e.position);
      usage_.ram_bytes -= e.size;
    } else {
      std::error_code ec;
      std::filesystem::remove(e.file, ec);
      if (ec)
        throw std::filesystem::filesystem_error("Cannot evict checkpoint", e.file, ec);
      disk_.erase(e.position);
      usage_.disk_bytes -= e.size;
    }
    entries_.erase(i);
  }
  void spill(Index::iterator i) {
    auto& e = i->second;
    if (e.size > limit_.disk_bytes)
      return discard(i);
    while (usage_.disk_bytes > limit_.disk_bytes - e.size)
      discard(entries_.find(disk_.front()));
    auto path = limit_.directory / (std::to_string(++serial_) + ".ibc");
    // Install the path only after the private file is complete.
    std::ofstream out(path, std::ios::binary | std::ios::noreplace);
    if (!out) {
      ++usage_.write_failures;
      return discard(i);
    }
    out.write(e.bytes.data(), e.size);
    out.close();
    if (!out) {
      std::error_code ec;
      std::filesystem::remove(path, ec);
      ++usage_.write_failures;
      return discard(i);
    }
    disk_.splice(disk_.end(), ram_, e.position);
    e.file = std::move(path);
    std::string{}.swap(e.bytes);
    usage_.ram_bytes -= e.size;
    usage_.disk_bytes += e.size;
  }

 public:
  explicit Cache(HistoryBudget budget) : limit_(std::move(budget)) {
    if (!limit_.every)
      throw std::invalid_argument("Zero checkpoint period");
    if (limit_.disk_bytes && !std::filesystem::create_directory(limit_.directory))
      throw std::invalid_argument("Checkpoint directory must be new");
  }
  ~Cache() {
    std::error_code ec;
    for (const auto& [key, e] : entries_)
      if (!e.file.empty())
        std::filesystem::remove(e.file, ec);
    if (limit_.disk_bytes)
      std::filesystem::remove(limit_.directory, ec);
  }
  std::uint64_t new_id() {
    std::lock_guard guard(lock_);
    return ++branch_;
  }
  bool due(std::uint64_t revision) const {
    return (limit_.ram_bytes || limit_.disk_bytes) && revision % limit_.every == 0;
  }
  HistoryUsage usage() const {
    std::lock_guard guard(lock_);
    auto copy = usage_;
    copy.entries = entries_.size();
    return copy;
  }
  void save(Key key, std::string bytes) {
    const auto size = bytes.size();
    if (size > limit_.ram_bytes && size > limit_.disk_bytes)
      return;
    std::lock_guard guard(lock_);
    if (entries_.contains(key))
      return;
    while (!ram_.empty() && (size > limit_.ram_bytes || usage_.ram_bytes > limit_.ram_bytes - size))
      spill(entries_.find(ram_.front()));
    Queue pending{key};
    auto i = entries_.emplace(key, Entry{size, checksum(bytes), std::move(bytes), {}, pending.begin()}).first;
    ram_.splice(ram_.end(), pending);
    usage_.ram_bytes += size;
    if (size > limit_.ram_bytes)
      spill(i);
  }
  void reject(Key key) {
    std::lock_guard guard(lock_);
    if (auto i = entries_.find(key); i != entries_.end()) {
      ++usage_.rejected;
      discard(i);
    }
  }
  // The consumer gets a private copy. Cache eviction cannot invalidate
  // a state already handed to a reader or a solver.
  struct Hit {
    Key key;
    RestoreSource source;
    std::string bytes;
  };
  std::optional<Hit> find(SceneTime target, const auto& lineage) {
    std::lock_guard guard(lock_);
    auto it = entries_.upper_bound(Key{target, std::numeric_limits<std::uint64_t>::max()});
    while (it != entries_.begin()) {
      --it;
      const auto& [key, e] = *it;
      if (key.branch != lineage(key.time))
        continue;
      if (e.file.empty())
        return Hit{key, RestoreSource::memory, e.bytes};
      std::ifstream in(e.file, std::ios::binary);
      std::string bytes(e.size, '\0');
      if (in.read(bytes.data(), e.size) && in.peek() == std::char_traits<char>::eof() && checksum(bytes) == e.digest)
        return Hit{key, RestoreSource::disk, std::move(bytes)};
      ++usage_.rejected;
      auto bad = it++;
      discard(bad);
    }
    return {};
  }
};
} // namespace history
} // namespace ib
