// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.lifetime;

import std;
export import inbetween.graph;

export namespace ib {
enum class Lifetime { automatic, retain, prefer_cache, prefer_recompute, transient };
template <class Op, Lifetime Policy = Lifetime::automatic, bool Exclusive = false> struct Store : Op {
  static constexpr auto policy = Policy;
  static constexpr bool exclusive = Exclusive;
};

namespace graph {
template <std::size_t N> struct Placement {
  std::array<std::size_t, N> level{}, last_read{}, storage{};
  std::array<bool, N> retained{};
  std::size_t waves{}, slots{};
};

// The scheduler joins a whole wave before starting the next one. Independent
// operations in one wave must never overlap in storage, even with one worker.
template <class Sources, class... Ops> struct FramePlan : Plan<Sources, Ops...> {
  using Base = Plan<Sources, Ops...>;
  static_assert(Base::layout.status == Error::none, "Invalid dependency graph");
  static constexpr auto n = Base::count;
  template <class Op> static consteval auto policy() {
    if constexpr (requires { Op::policy; })
      return Op::policy;
    return Lifetime::automatic;
  }
  template <class Op> static consteval bool exclusive() {
    if constexpr (requires { Op::exclusive; })
      return Op::exclusive;
    return false;
  }
  template <class Op> static consteval auto compatible() {
    return std::array<bool, n>{std::same_as<typename Op::Output::Value, typename Ops::Output::Value>...};
  }
  static consteval auto place() {
    Placement<n> result;
    constexpr auto indices = std::views::iota(std::size_t{}, n);
    constexpr std::array<Lifetime, n> policies{policy<Ops>()...};
    constexpr std::array<bool, n> separate{exclusive<Ops>()...};
    constexpr std::array<std::array<bool, n>, n> matches{compatible<Ops>()...};
    std::array<std::size_t, n> readers{}, free_after{};
    for (auto i : Base::layout.order) {
      auto& level = result.level[i];
      for (auto j : indices)
        if (Base::layout.edges[i][Base::sources + j])
          level = std::max(level, result.level[j] + 1);
      result.last_read[i] = level;
      result.waves = std::max(result.waves, level + 1);
      for (auto j : indices)
        if (Base::layout.edges[i][Base::sources + j]) {
          ++readers[j];
          result.last_read[j] = std::max(result.last_read[j], level);
        }
    }
    for (auto i : indices) {
      if (!readers[i] && policies[i] == Lifetime::transient)
        throw "A terminal output must outlive its wave";
      result.retained[i] = !readers[i] || policies[i] == Lifetime::retain || policies[i] == Lifetime::prefer_cache ||
                           (policies[i] == Lifetime::automatic && readers[i] > 1);
    }
    // First fit in wave order. Reuse an existing C++ object of the exact
    // output type, preserving vector capacity and the type's alignment.
    for (auto wave : std::views::iota(std::size_t{}, result.waves))
      for (auto i : indices) {
        if (result.level[i] != wave)
          continue;
        auto slot = i;
        if (!result.retained[i] && !separate[i])
          for (auto j : indices)
            if (result.level[j] < wave && result.storage[j] == j && !separate[j] && !result.retained[j] &&
                matches[i][j] && free_after[j] < wave) {
              slot = j;
              break;
            }
        result.storage[i] = slot;
        free_after[slot] = result.last_read[i];
        result.slots += slot == i;
      }
    return result;
  }
  static constexpr auto placement = place();
};
} // namespace graph
} // namespace ib
