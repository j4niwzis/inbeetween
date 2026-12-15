// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.workers;
import std;

export namespace ib::graph {
template <class Owner> class Workers {
  Owner& owner_;
#ifndef IB_SINGLE_THREAD
  std::mutex mutex_;
  std::condition_variable ready_, finished_;
  std::size_t next_{}, total_{}, remaining_{};
  bool stopping_{};
  std::exception_ptr error_;
  std::vector<std::thread> threads_;

  void drain(std::unique_lock<std::mutex>& lock) {
    while (next_ < total_) {
      auto task = next_++;
      lock.unlock();
      try {
        owner_.run_task(task);
      } catch (...) {
        lock.lock();
        if (!error_)
          error_ = std::current_exception();
      }
      if (!lock.owns_lock())
        lock.lock();
      if (--remaining_ == 0)
        finished_.notify_one();
    }
  }
  void worker() {
    std::unique_lock lock(mutex_);
    for (;;) {
      ready_.wait(lock, [&] { return stopping_ || next_ < total_; });
      if (stopping_)
        return;
      drain(lock);
    }
  }
  void stop() {
    {
      std::lock_guard lock(mutex_);
      stopping_ = true;
    }
    ready_.notify_all();
    for (auto& thread : threads_)
      thread.join();
  }
#endif

 public:
  Workers(Owner& owner, std::size_t width) : owner_(owner) {
    if (!width)
      throw std::invalid_argument("A worker team includes its caller");
#ifdef IB_SINGLE_THREAD
    if (width != 1)
      throw std::invalid_argument("This build supports only one worker");
#else
    try {
      threads_.reserve(width - 1);
      for ([[maybe_unused]] auto i : std::views::iota(std::size_t{1}, width))
        threads_.emplace_back([this] { worker(); });
    } catch (...) {
      stop();
      throw;
    }
#endif
  }
  Workers(const Workers&) = delete;
  ~Workers() {
#ifndef IB_SINGLE_THREAD
    stop();
#endif
  }

  void run(std::size_t count) {
#ifndef IB_SINGLE_THREAD
    if (count > 1 && !threads_.empty()) {
      std::unique_lock lock(mutex_);
      error_ = nullptr;
      next_ = 0;
      total_ = remaining_ = count;
      ready_.notify_all();
      drain(lock);
      finished_.wait(lock, [&] { return remaining_ == 0; });
      if (error_)
        std::rethrow_exception(std::exchange(error_, nullptr));
      return;
    }
#endif
    for (auto i : std::views::iota(std::size_t{}, count))
      owner_.run_task(i);
  }
};
} // namespace ib::graph
