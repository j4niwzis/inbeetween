// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.snapshot;

import std;

export namespace ib {
template <class State> class Publisher;

template <class State> class SnapshotHandle {
  friend class Publisher<State>;
  struct Version {
    std::uint64_t revision;
    State value;
  };
  std::shared_ptr<const Version> version_;
  explicit SnapshotHandle(std::shared_ptr<const Version> version) : version_(std::move(version)) {}

 public:
  const State& get() const& { return version_->value; }
  const State& get() const&& = delete;
  auto revision() const { return version_->revision; }
};

// A writer prepares a private draft without holding the readers' mutex.
// Only a successful callback can publish a complete revision.
template <class State> class Publisher {
  using Handle = SnapshotHandle<State>;
  using Version = typename Handle::Version;
  mutable std::mutex publication_;
  std::mutex writer_;
  std::shared_ptr<const Version> current_;

 public:
  explicit Publisher(State value, std::uint64_t revision = 0)
      : current_(std::make_shared<const Version>(revision, std::move(value))) {}
  Handle acquire() const {
    std::lock_guard lock(publication_);
    return Handle(current_);
  }
  Handle modify(auto&& edit) {
    std::lock_guard writer(writer_);
    auto old = acquire();
    State draft = old.get();
    edit(draft);
    auto next = std::make_shared<const Version>(old.revision() + 1, std::move(draft));
    {
      std::lock_guard lock(publication_);
      current_ = next;
    }
    return Handle(std::move(next));
  }
};

// Block identity also distinguishes diverging edits of the same revision.
template <class T, std::size_t Width>
  requires(Width > 0)
class Blocks {
  struct Page {
    std::uint64_t revision;
    std::vector<T> values;
  };

 public:
  class Block {
    friend class Blocks;
    std::shared_ptr<const Page> page_;
    explicit Block(std::shared_ptr<const Page> page) : page_(std::move(page)) {}

   public:
    Block() = default;
    const auto& values() const& {
      if (!page_)
        throw std::logic_error("Unbound block");
      return page_->values;
    }
    const auto& values() const&& = delete;
    auto revision() const { return page_ ? page_->revision : 0; }
    bool operator==(const Block&) const = default;
  };

 private:
  std::size_t size_{};
  std::vector<Block> blocks_;
  std::uint64_t revision_{};

 public:
  Blocks() = default;
  explicit Blocks(std::vector<T> values) : size_(values.size()) {
    const auto pages = size_ / Width + (size_ % Width != 0);
    blocks_.reserve(pages);
    for (auto page : std::views::iota(std::size_t{}, pages)) {
      const auto offset = page * Width;
      const auto n = std::min(size_ - offset, Width);
      std::vector<T> data;
      data.reserve(n);
      std::ranges::move(values.begin() + offset, values.begin() + offset + n, std::back_inserter(data));
      blocks_.push_back(Block(std::make_shared<const Page>(0, std::move(data))));
    }
  }
  std::size_t size() const { return size_; }
  std::size_t count() const { return blocks_.size(); }
  std::uint64_t revision() const { return revision_; }
  const Block& block(std::size_t i) const& { return blocks_.at(i); }
  const Block& block(std::size_t) const&& = delete;

  // The callback returns a value so no mutable view into a published page escapes.
  void modify(std::size_t first, std::size_t length, auto&& edit) {
    if (first > size_ || length > size_ - first)
      throw std::out_of_range("Edit outside resource");
    if (!length)
      return;
    const auto end = first + length, begin_page = first / Width, end_page = (end - 1) / Width + 1;
    std::vector<Block> staged;
    staged.reserve(end_page - begin_page);
    for (auto i : std::views::iota(begin_page, end_page)) {
      const auto& old = blocks_[i].values();
      auto data = old;
      const auto base = i * Width;
      for (auto j : std::views::iota(std::max(first, base) - base, std::min(end - base, old.size())))
        data[j] = edit(base + j, old[j]);
      staged.push_back(Block(std::make_shared<const Page>(revision_ + 1, std::move(data))));
    }
    std::ranges::move(staged, blocks_.begin() + begin_page);
    ++revision_;
  }
};
} // namespace ib
