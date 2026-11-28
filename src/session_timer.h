#pragma once
#include <Arduino.h>

enum class Mode { Focus, Break };

// millis()-based countdown with pause/resume. No blocking, no interrupts.
class SessionTimer {
 public:
  void start(Mode mode, uint8_t minutes);
  void startMs(Mode mode, uint32_t durationMs);  // any length (e.g. the 30 s test focus)
  void pause();
  void resume();
  void stop();

  // Returns true exactly once, on the loop() pass where the countdown hits zero.
  bool checkFinished();

  bool isRunning() const { return state_ == State::Running; }
  bool isPaused() const { return state_ == State::Paused; }
  bool isActive() const { return state_ != State::Idle; }

  Mode mode() const { return mode_; }
  uint8_t minutes() const { return minutes_; }
  uint32_t totalMs() const { return totalMs_; }
  uint32_t remainingMs() const;

 private:
  enum class State { Idle, Running, Paused };
  uint32_t elapsedMs() const;

  State state_ = State::Idle;
  Mode mode_ = Mode::Focus;
  uint8_t minutes_ = 0;
  uint32_t totalMs_ = 0;
  uint32_t startedAt_ = 0;     // millis() when last (re)started
  uint32_t elapsedBefore_ = 0; // time accumulated before the last pause
};
