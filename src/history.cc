// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.history;
import std;
export import inbetween.checkpoint;
export import inbetween.simulation;

export namespace ib {
// A stateful edit invalidates the entire suffix, even if the driver
// returns to its former trajectory at the next key.
struct InputChange {
  SceneTime first_sample;
  template <std::ranges::random_access_range Times>
    requires std::ranges::sized_range<const Times>
  static InputChange key(const Times& times, std::size_t index) {
    if (index >= std::ranges::size(times))
      throw std::out_of_range("Unknown source key");
    // A clamped first key also changes the prefix before its timestamp.
    if (!index)
      return {SceneTime{}};
    return {*(std::ranges::begin(times) + (index - 1))};
  }
};

template <class Codec, class... Groups> class History {
  using Engine = Simulation<Groups...>;
  using Plan = graph::Plan<Inputs<>, Groups...>;
  using State = typename Engine::State;
  using Pin = SnapshotHandle<State>;
  using Resume = typename Engine::Resume;
  struct Branch {
    std::uint64_t id;
    SceneTime first;
    std::shared_ptr<const Branch> parent;
  };
  std::shared_ptr<history::Cache> cache_;
  std::shared_ptr<const Branch> branch_;
  std::tuple<Groups...> groups_;

  std::uint64_t owner(SceneTime t) const {
    auto* b = branch_.get();
    while (b->parent && t < b->first)
      b = b->parent.get();
    return b->id;
  }
  static constexpr std::uint64_t format = 0x4942430000000001ull;
  std::string encode(history::Key key, const Pin& pin) const {
    CheckpointWriter out;
    out.word(format);
    out.word(Codec::schema);
    out.word(key.branch);
    out.fraction(key.time.seconds);
    out.word(pin.revision());
    std::apply([&](const auto&... g) { (out.fraction(g.rate.hz()), ...); }, groups_);
    for (const auto& clock : pin.get().clocks)
      out.integer(clock.step.value);
    Codec::write(out, pin.get().values);
    return std::move(out).finish();
  }
  Resume decode(const history::Cache::Hit& hit) const {
    CheckpointReader in(hit.bytes);
    if (in.word() != format || in.word() != Codec::schema || in.word() != hit.key.branch ||
        in.fraction() != hit.key.time.seconds)
      throw std::invalid_argument("Incompatible checkpoint");
    const auto revision = in.word();
    std::apply(
        [&](const auto&... g) {
          if (((in.fraction() != g.rate.hz()) || ...))
            throw std::invalid_argument("Changed group rates");
        },
        groups_);
    decltype(State::clocks) clocks{};
    std::size_t i = 0;
    auto read_clock = [&](Rate rate) {
      StepIndex step{in.integer()};
      clocks[i++] = {step, step_time(step, rate)};
    };
    std::apply([&](const auto&... g) { (read_clock(g.rate), ...); }, groups_);
    auto values = Codec::read(in);
    if (!in.empty())
      throw std::invalid_argument("Unexpected checkpoint fields");
    return {State{std::move(values), clocks, hit.key.time}, revision};
  }

 public:
  struct Result {
    Pin snapshot;
    RestoreSource source;
    SceneTime from;
    std::uint64_t replayed;
  };
  explicit History(HistoryBudget budget, Groups... groups)
      : cache_(std::make_shared<history::Cache>(std::move(budget))),
        branch_(std::make_shared<const Branch>(cache_->new_id(), SceneTime{}, nullptr)), groups_(std::move(groups)...) {
  }
  HistoryUsage usage() const { return cache_->usage(); }

  template <auto Id> History fork(InputChange change, auto replacement) const {
    constexpr auto slot = Plan::template index<Key<Id>>();
    auto child = *this;
    auto& driver = std::get<slot>(child.groups_);
    static_assert(std::same_as<decltype(driver.control), decltype(replacement)>);
    driver.control = std::move(replacement);
    const SceneTime start{change.first_sample.seconds - driver.look_ahead};
    child.branch_ = std::make_shared<const Branch>(cache_->new_id(), start, branch_);
    return child;
  }

  Result seek(SceneTime target) const {
    if (target < SceneTime{})
      throw std::out_of_range("Time precedes initial simulation state");
    std::optional<Resume> saved;
    std::optional<history::Cache::Hit> hit;
    while ((hit = cache_->find(target, [&](SceneTime t) { return owner(t); }))) {
      try {
        saved.emplace(decode(*hit));
        break;
      } catch (const std::invalid_argument&) {
        // A solver may reject a well-formed record after its schema changes.
        cache_->reject(hit->key);
      }
    }
    const auto source = hit ? hit->source : RestoreSource::initial;
    const auto from = hit ? hit->key.time : SceneTime{};
    auto sim = std::apply(
        [&](const auto&... g) -> Engine {
          if (saved)
            return Engine(std::move(*saved), g...);
          return Engine(g...);
        },
        groups_);
    const auto before = sim.acquire().revision();
    auto result = sim.advance_to(target, [&](const Pin& pin) {
      if (!cache_->due(pin.revision()))
        return;
      const auto t = pin.get().time;
      const history::Key key{t, owner(t)};
      cache_->save(key, encode(key, pin));
    });
    return {result, source, from, result.revision() - before};
  }
};
template <class Codec, class... Groups> auto make_history(HistoryBudget budget, Groups... groups) {
  return History<Codec, Groups...>(std::move(budget), std::move(groups)...);
}
} // namespace ib
