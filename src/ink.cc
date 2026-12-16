// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.ink;
import std;
// Keep the reference film's C entry points on exactly the same rasterizer.
export namespace ib::ink {
#include "ink.inc"
}
