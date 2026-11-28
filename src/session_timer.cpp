#include "session_timer.h"
#include "config.h"

void SessionTimer::start(Mode mode, uint8_t minutes) {
  startMs(mode, (uint32_t)minutes * MINUTE_MS);
  minutes_ = minutes;
}

void SessionTimer::startMs(Mode mode, uint32_t durationMs) {
  mode_ = mode;
  minutes_ = durationMs / MINUTE_MS;
  totalMs_ = durationMs;
  elapsedBefore_ = 0;
  startedAt_ = millis();
  state_ = State::Running;
}

void SessionTimer::pause() {
  if (state_ != State::Running) return;
  elapsedBefore_ += millis() - startedAt_;
  state_ = State::Paused;
}

void SessionTimer::resume() {
  if (state_ != State::Paused) return;
  startedAt_ = millis();
  state_ = State::Running;
}

void SessionTimer::stop() { state_ = State::Idle; }

uint32_t SessionTimer::elapsedMs() const {
  return elapsedBefore_ + (state_ == State::Running ? millis() - startedAt_ : 0);
}

uint32_t SessionTimer::remainingMs() const {
  if (state_ == State::Idle) return 0;
  uint32_t e = elapsedMs();
  return e >= totalMs_ ? 0 : totalMs_ - e;
}

bool SessionTimer::checkFinished() {
  if (state_ == State::Running && elapsedMs() >= totalMs_) {
    state_ = State::Idle;
    return true;
  }
  return false;
}
