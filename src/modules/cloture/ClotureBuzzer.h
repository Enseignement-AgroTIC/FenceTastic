#pragma once

#include "concurrency/OSThread.h"
#include <cstdint>

namespace cloture
{

enum class BeepPattern : uint8_t { NONE, BORDER, OUTSIDE, FENCE_RECEIVED, CONFIG_MODE, ERROR };

// Plays short on/off sequences without blocking the main loop.
class Buzzer : private concurrency::OSThread
{
  public:
    Buzzer();
    void play(BeepPattern p);
    bool busy() const { return steps != nullptr; }

  protected:
    int32_t runOnce() override;

  private:
    void output(bool on);
    const uint16_t *steps = nullptr; // alternating on/off durations in ms, 0-terminated
    uint8_t index = 0;
    bool pinReady = false;
};

} // namespace cloture
