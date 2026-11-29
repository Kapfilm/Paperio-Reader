#pragma once
#include <cstdint>

namespace textadv_ui {
// Suppress the short release following a hold, including screen transitions.
// Sending must not reopen the composer; erasing must not leave it.
class CommandButtonPress {
 public:
  enum class Action { None, Short, Long, IgnoreRelease };
  bool longHandled() const { return ignoreRelease_; }
  void consumeLong() { tracking_ = false; ignoreRelease_ = true; }
  Action update(bool enabled, bool pressed, bool held, bool released, uint32_t now) {
    if (ignoreRelease_) {
      if (released || !held) { ignoreRelease_ = false; return Action::IgnoreRelease; }
      return Action::None;
    }
    if (!enabled) { tracking_ = false; return Action::None; }
    if (pressed) { tracking_ = true; started_ = now; }
    if (tracking_ && held && uint32_t(now - started_) >= 1000) {
      tracking_ = false; ignoreRelease_ = true; return Action::Long;
    }
    if (released) {
      const bool choose = tracking_; tracking_ = false;
      return choose ? Action::Short : Action::None;
    }
    return Action::None;
  }
 private:
  bool tracking_ = false, ignoreRelease_ = false;
  uint32_t started_ = 0;
};
}
