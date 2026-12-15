#include "configuration.h"

#if !MESHTASTIC_EXCLUDE_CLOTURE

#include "ClotureBuzzer.h"
#include "ClotureConfig.h"
#include <Arduino.h>

namespace cloture
{

static const uint16_t PAT_BORDER[] = {150, 0};
static const uint16_t PAT_OUTSIDE[] = {300, 150, 300, 150, 300, 0};
static const uint16_t PAT_RECEIVED[] = {80, 80, 80, 0};
static const uint16_t PAT_CONFIG[] = {600, 0};
static const uint16_t PAT_ERROR[] = {80, 80, 80, 80, 80, 80, 80, 0};

Buzzer::Buzzer() : concurrency::OSThread("ClotureBuzzer")
{
    disable();
}

void Buzzer::output(bool on)
{
#if CLOTURE_BUZZER_PIN >= 0
    if (!pinReady) {
        pinMode(CLOTURE_BUZZER_PIN, OUTPUT);
        pinReady = true;
    }
#if CLOTURE_BUZZER_TONE_HZ > 0
    if (on)
        tone(CLOTURE_BUZZER_PIN, CLOTURE_BUZZER_TONE_HZ);
    else
        noTone(CLOTURE_BUZZER_PIN);
#else
    digitalWrite(CLOTURE_BUZZER_PIN, on == (CLOTURE_BUZZER_ACTIVE_HIGH != 0) ? HIGH : LOW);
#endif
#endif
}

void Buzzer::play(BeepPattern p)
{
    const uint16_t *pat = nullptr;
    switch (p) {
    case BeepPattern::BORDER:
        pat = PAT_BORDER;
        break;
    case BeepPattern::OUTSIDE:
        pat = PAT_OUTSIDE;
        break;
    case BeepPattern::FENCE_RECEIVED:
        pat = PAT_RECEIVED;
        break;
    case BeepPattern::CONFIG_MODE:
        pat = PAT_CONFIG;
        break;
    case BeepPattern::ERROR:
        pat = PAT_ERROR;
        break;
    default:
        break;
    }
    if (!pat)
        return;
    steps = pat;
    index = 0;
    output(true);
    setIntervalFromNow(steps[0]);
    enabled = true;
}

int32_t Buzzer::runOnce()
{
    if (!steps)
        return disable();
    index++;
    if (steps[index] == 0) {
        output(false);
        steps = nullptr;
        return disable();
    }
    output(index % 2 == 0);
    return steps[index];
}

} // namespace cloture

#endif
