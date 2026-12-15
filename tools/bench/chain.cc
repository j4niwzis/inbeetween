// SPDX-License-Identifier: AGPL-3.0-only
// A deliberately long dependency chain exercises the compiler's expansion cost.
import inbetween.expression;

namespace {
using namespace ib;
constexpr float mix(float x, float y) {
  return x * 0.999f + y;
}

template <unsigned N> consteval auto scene() {
  expr::Builder<Inputs<From<0, float>, From<1, float>>, expr::Operations<mix>, N> b;
  auto x = b.template input<0>();
  auto y = b.template input<1>();
  for (unsigned i = 0; i < N; ++i)
    x = b.template call<mix>(x, y);
  return b.finish(x);
}
inline constexpr auto plan = scene<256>();
static_assert(plan.live == 256);
} // namespace

extern "C" float compiled_chain(float x, float y) {
  return expr::Executor<plan>::run({x}, {y});
}
