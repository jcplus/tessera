// A few threads kept ready between one piece of work and the next.
#include "tessera/kernel/crew.hpp"

#include <algorithm>

#ifndef __EMSCRIPTEN__
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>
#endif

namespace tessera {

#ifdef __EMSCRIPTEN__

void share_out(int count, int, const std::function<void(int, int)>& part) {
  if (count > 0) part(0, count);
}

#else

namespace {

class Crew {
 public:
  Crew() {
    const int all = std::clamp(int(std::thread::hardware_concurrency()) / 2, 1, 4);
    for (int i = 1; i < all; ++i) hands_.emplace_back([this] { serve(); });
  }
  ~Crew() {
    {
      std::lock_guard<std::mutex> hold(lock_);
      over_ = true, ++calls_;
    }
    wake_.notify_all();
    for (auto& t : hands_) t.join();
  }

  void run(int count, int least, const std::function<void(int, int)>& part) {
    // One piece of work at a time; whoever finds the others busy does it alone.
    std::unique_lock<std::mutex> turn(turn_, std::try_to_lock);
    const int most = int(hands_.size()) + 1;
    if (!turn || most < 2 || count <= least) return part(0, count);
    Work w{&part, count, std::max(std::max(least, 1), (count + most * 2 - 1) / (most * 2))};
    {
      std::lock_guard<std::mutex> hold(lock_);
      work_ = &w, ++calls_;
    }
    wake_.notify_all();
    w.go();
    {
      std::lock_guard<std::mutex> hold(lock_);
      work_ = nullptr;  // who has not come yet need not
    }
    while (inside_.load(std::memory_order_acquire)) std::this_thread::yield();
    if (w.wrong) std::rethrow_exception(w.wrong);
  }

 private:
  struct Work {
    const std::function<void(int, int)>* part;
    int count, step;
    std::atomic<int> next{0};
    std::mutex lock{};
    std::exception_ptr wrong{};
    void go() {
      for (int from; (from = next.fetch_add(step)) < count;) try {
          (*part)(from, std::min(count, from + step));
        } catch (...) {
          std::lock_guard<std::mutex> hold(lock);
          if (!wrong) wrong = std::current_exception();
        }
    }
  };

  void serve() {
    uint64_t seen = 0;
    while (true) {
      // Pieces follow one another closely: look out for the next before going to sleep.
      const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(60);
      while (calls_.load(std::memory_order_acquire) == seen && std::chrono::steady_clock::now() < until) std::this_thread::yield();
      Work* w = nullptr;
      {
        std::unique_lock<std::mutex> hold(lock_);
        wake_.wait(hold, [&] { return calls_.load(std::memory_order_relaxed) != seen; });
        if (over_) return;
        seen = calls_.load(std::memory_order_relaxed), w = work_;
        if (w) inside_.fetch_add(1);
      }
      if (!w) continue;
      w->go();
      inside_.fetch_sub(1, std::memory_order_release);
    }
  }

  std::mutex turn_, lock_;
  std::condition_variable wake_;
  std::atomic<uint64_t> calls_{0};
  std::atomic<int> inside_{0};
  Work* work_ = nullptr;
  bool over_ = false;
  std::vector<std::thread> hands_;
};

}  // namespace

void share_out(int count, int least, const std::function<void(int, int)>& part) {
  if (count <= 0) return;
  if (count <= least) return part(0, count);
  static Crew crew;
  crew.run(count, least, part);
}

#endif

}  // namespace tessera
