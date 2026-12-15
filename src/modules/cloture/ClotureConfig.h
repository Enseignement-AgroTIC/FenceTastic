#pragma once
// Build-time settings of the virtual-fence module; every value can be overridden with -D in platformio.ini.

#ifndef CLOTURE_CONFIG_PIN
#define CLOTURE_CONFIG_PIN 17 // switch to GND = configuration mode; -1 disables
#endif

#ifndef CLOTURE_BUZZER_PIN
#define CLOTURE_BUZZER_PIN 6 // -1 disables
#endif

#ifndef CLOTURE_BUZZER_ACTIVE_HIGH
#define CLOTURE_BUZZER_ACTIVE_HIGH 1
#endif

#ifndef CLOTURE_BUZZER_TONE_HZ
#define CLOTURE_BUZZER_TONE_HZ 0 // 0 = active buzzer driven high/low; >0 = passive buzzer driven at this frequency
#endif

#ifndef CLOTURE_AP_PASSWORD
#define CLOTURE_AP_PASSWORD "cloture-mobilab" // WPA2, 8 characters minimum
#endif

#ifndef CLOTURE_MDNS_NAME
#define CLOTURE_MDNS_NAME "colar"
#endif

#ifndef CLOTURE_DEFAULT_BORDER_M
#define CLOTURE_DEFAULT_BORDER_M 20
#endif

#ifndef CLOTURE_DEFAULT_STATUS_INTERVAL_S
#define CLOTURE_DEFAULT_STATUS_INTERVAL_S 300
#endif

#ifndef CLOTURE_CHANNEL_INDEX
#define CLOTURE_CHANNEL_INDEX 0
#endif

// A fix older than this, or with a PDOP above the limit (in hundredths), is not used to judge the zone.
#ifndef CLOTURE_MAX_FIX_AGE_S
#define CLOTURE_MAX_FIX_AGE_S 120
#endif
#ifndef CLOTURE_MAX_PDOP
#define CLOTURE_MAX_PDOP 600
#endif

// Consecutive fixes that must agree before the zone used for the alarm changes.
#ifndef CLOTURE_ZONE_CONFIRMATIONS
#define CLOTURE_ZONE_CONFIRMATIONS 2
#endif

#ifndef CLOTURE_BORDER_BEEP_EVERY_S
#define CLOTURE_BORDER_BEEP_EVERY_S 10
#endif
#ifndef CLOTURE_OUTSIDE_BEEP_EVERY_S
#define CLOTURE_OUTSIDE_BEEP_EVERY_S 5
#endif

// Private-application port (>= 256); PRIVATE_APP itself (256) is already used by the games module.
#ifndef CLOTURE_PORTNUM
#define CLOTURE_PORTNUM 287
#endif
