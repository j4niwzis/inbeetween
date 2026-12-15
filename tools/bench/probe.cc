// SPDX-License-Identifier: AGPL-3.0-only
import bench.direct;
import inbetween.bend;

extern "C" float direct_bend(int frame, float strength) {
  return bench::direct(frame, strength);
}
extern "C" float compiled_bend(int frame, float strength) {
  return ib::bend::evaluate(frame, strength);
}
