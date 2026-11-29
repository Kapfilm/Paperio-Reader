#pragma once
#include <cstdint>

namespace textadv_ui {
// Keep the release suppression across the Commands -> Reading transition.
// Otherwise releasing a hold that sent a command opens the composer again.
class CommandConfirmPress {
 public:
  enum class Action { None, Choose, Send, IgnoreRelease };
  Action update(bool enabled, bool pressed, bool held, bool released, uint32_t now) {
    if (ignoreRelease_) {
      if (released || !held) { ignoreRelease_ = false; return Action::IgnoreRelease; }
      return Action::None;
    }
    if (!enabled) { tracking_ = false; return Action::None; }
    if (pressed) { tracking_ = true; started_ = now; }
    if (tracking_ && held && uint32_t(now - started_) >= 1000) {
      tracking_ = false; ignoreRelease_ = true; return Action::Send;
    }
    if (released) {
      const bool choose = tracking_; tracking_ = false;
      return choose ? Action::Choose : Action::None;
    }
    return Action::None;
  }
 private:
  bool tracking_ = false, ignoreRelease_ = false;
  uint32_t started_ = 0;
};
}
