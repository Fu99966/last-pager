#pragma once
#include <stdint.h>

namespace pager {
enum class Gesture : uint8_t { None, Single, Double, Triple, HoldStart, HoldEnd };

// Feed debounced pressure states, including unchanged samples while idle or held.
// Unsigned elapsed times keep both thresholds valid across the millis() rollover.
struct Gestures {
  static constexpr uint32_t gapMs = 360;
  static constexpr uint32_t holdMs = 800;

  Gesture tick(uint32_t now, bool held) {
    const uint32_t age = now - edge;
    if (!down) {
      // Finish a previous group even if this sample also starts a new press.
      uint8_t done = 0;
      if (count && age >= gapMs) {
        done = count;
        count = 0;
      }
      if (held) {
        down = true;
        edge = now;
      }
      switch (done) {
        case 1: return Gesture::Single;
        case 2: return Gesture::Double;
        case 3: return Gesture::Triple;
        default: return Gesture::None;
      }
    }
    if (held) {
      // A hold must be a fresh gesture, never the tail of a click group.
      if (age >= holdMs && !count && !recording) {
        recording = true;
        return Gesture::HoldStart;
      }
      return Gesture::None;
    }
    down = false;
    edge = now;
    if (recording) {
      recording = false;
      return Gesture::HoldEnd;
    }
    // A fourth click, a mixed hold or a missed hold threshold cancels the
    // entire group until a full quiet interval. No late recording on release.
    count = (age >= holdMs || count >= 3) ? 4 : count + 1;
    return Gesture::None;
  }

 private:
  uint32_t edge = 0;
  uint8_t count = 0;
  bool down = false, recording = false;
};
}  // namespace pager
