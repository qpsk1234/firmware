#pragma once
#include "configuration.h"
#ifdef L1S_AT6668
#include <Arduino.h>

/**
 * AT6668 (M5 Unit GPS SMA / U190) L1S line parser for the M5Stack
 * Unit C6L.
 *
 * The Grove UART (RX=G4, TX=G5, 115200 8N1) is owned by the standard
 * GPS subsystem, which uses the U190's NMEA for node position/time.
 * GPS::whileActive() feeds every received byte here as well; $QZQSM
 * lines are parsed and handed to QzssDcr, everything else is ignored
 * (the GPS subsystem parses NMEA itself). GPS setup for the ATGM336H
 * probe path is replaced under L1S_AT6668 so nothing drops QZSS L1S
 * tracking: no CAS CFG-NAVX / $PCAS04,7, instead $PCAS04,FF (all
 * constellations incl. QZSS) + CFG-MSG periodic $QZQSM + $PCAS06,0
 * (firmware version log; L1S tracking needs URANUS6 V6.3.8.0+,
 * V6.3.2.0 ACKs but never tracks L1S). Verified on hardware that
 * $PCAS04,FF + RMC/GGA + periodic $QZQSM coexist at 1 Hz.
 *
 * Settings live in the same gps_attempt_time magic word as on T1000-E
 * (0x4C53xxxx: minutes>0 = reception on, bits 9-11 = posting channel,
 * bit13 = Debug/dedup bypass) and are changed with l1s-cmd channel
 * commands. Posting follows the T1000-E policy: only to the selected
 * channel, QZSS-DCR is never auto-created, no channel = local display
 * only. C6L is mains/USB powered, so reception is continuous while
 * gps_mode is ENABLED; DISABLED/NOT_PRESENT stops L1S too (same
 * coupling as the u-blox M10 QzssDcr path).
 */
class At6668L1s
{
  public:
    // Re-read the magic settings word and sync QzssDcr posting control.
    // Called at GPS setup and after every l1s-cmd settings change.
    static void applySettings();
    static bool receptionOn();

    // Send the L1S init sequence on the GPS UART. Never sends anything
    // that drops QZSS tracking, so re-sending it is safe.
    static void sendInit(Stream &serial);
    // True when no $QZQSM line has arrived for 60 s (module reset or
    // lost setting); the GPS thread then re-sends sendInit().
    static bool initStale();
    // Feed one UART byte from GPS::whileActive().
    static void feedByte(uint8_t c);
    // True once a $PCAS06,0 reply with SW=URANUS6 has been seen.
    static bool uranus6Detected();
};

#endif // L1S_AT6668
