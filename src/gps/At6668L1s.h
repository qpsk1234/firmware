#pragma once
#include "configuration.h"
#ifdef L1S_AT6668
#include "concurrency/OSThread.h"

/**
 * AT6668 (M5 Unit GPS SMA / U190) L1S receiver for the M5Stack Unit C6L.
 *
 * The Grove UART (RX=G4, TX=G5, 115200 8N1) is owned by this thread, not
 * by the standard GPS subsystem (HAS_GPS=0 in the variant), so nothing
 * probes or sleeps the module behind our back. Trade-off: the node gets
 * no position from the U190 in this build.
 *
 * On start (and again after 60 s without any $QZQSM line, e.g. module
 * reset) it sends $PCAS04,FF (all constellations incl. QZSS L1S), the
 * CASIC CFG-MSG binary that enables periodic $QZQSM output, and
 * $PCAS06,0 to log the module firmware version (L1S tracking needs
 * URANUS6 V6.3.8.0 or later; V6.3.2.0 ACKs but never tracks L1S).
 *
 * Settings live in the same gps_attempt_time magic word as on T1000-E
 * (0x4C53xxxx: minutes>0 = reception on, bits 9-11 = posting channel,
 * bit13 = Debug/dedup bypass) and are changed with l1s-cmd channel
 * commands. Posting follows the T1000-E policy: only to the selected
 * channel, QZSS-DCR is never auto-created, no channel = local display
 * only. C6L is mains/USB powered, so reception is continuous.
 */
class At6668L1s : private concurrency::OSThread
{
  public:
    At6668L1s();

    // Re-read the magic settings word and sync QzssDcr posting control.
    // Called at start and after every l1s-cmd settings change.
    static void applySettings();
    static bool receptionOn();

  protected:
    virtual int32_t runOnce() override;

  private:
    bool started = false;
    uint32_t lastQzqsmMs = 0;
    uint32_t frames = 0;
    char line[192];
    unsigned lineLen = 0;

    void sendInit();
    void handleLine(char *line);
    void feedFrame(unsigned satId, const uint8_t frame[32]);
};

extern At6668L1s *at6668L1s;
#endif // L1S_AT6668
