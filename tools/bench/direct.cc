// SPDX-License-Identifier: AGPL-3.0-only
export module bench.direct;

import inbetween.time;
import inbetween.math;

export namespace bench {
constexpr float direct(int frame, float strength) {
  const float t = ib::phase(frame);
  const float amplitude = (129.f - 8.f) * strength;
  return 8.f + amplitude * ib::ease((t - .05f) / .38f) - amplitude * ib::ease((t - .52f) / .45f);
}
} // namespace bench
