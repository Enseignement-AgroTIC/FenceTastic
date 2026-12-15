#pragma once

#include "mesh/Throttle.h"
#include <Arduino.h>

// Wrap-safe timing helpers that Meshtastic 2.8 provides in Throttle/UptimeClock but 2.7 does not.
namespace cloture
{

inline bool hasElapsed(uint32_t lastMs, uint32_t intervalMs)
{
    return !Throttle::isWithinTimespanMs(lastMs, intervalMs);
}

// Never returns 0, which rebootAtMsec reserves for "not scheduled".
inline uint32_t timerEndsAtMillis(uint32_t delayMs)
{
    const uint32_t at = millis() + delayMs;
    return at ? at : 1;
}

// Valid for deadlines up to ~24.8 days ahead.
inline bool deadlinePassedAt(uint32_t nowMs, uint32_t deadlineMs)
{
    return (uint32_t)(nowMs - deadlineMs) < 0x80000000u;
}

inline bool deadlinePassed(uint32_t deadlineMs)
{
    return deadlinePassedAt(millis(), deadlineMs);
}

} // namespace cloture
