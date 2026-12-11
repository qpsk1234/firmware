#include "configuration.h"
#ifdef L1S_AT6668
#include "At6668L1s.h"
#include "Channels.h"
#include "MeshService.h"
#include "QzssDcr.h"
#include "Router.h"

#include <Arduino.h>
#include <cstdlib>
#include <cstring>

namespace
{
uint32_t lastQzqsmMs = 0;
uint32_t frames = 0;
bool uranus6 = false;
char line[192];
unsigned lineLen = 0;
void handleLine(char *text);
void feedFrame(unsigned satId, const uint8_t frame[32]);
// CASIC CFG-MSG: periodic $QZQSM output (message ID 0x4E 0x19), verified
// on URANUS6 V6.3.8.0 hardware.
constexpr uint8_t CFG_MSG_QZQSM_ON[] = {0xBA, 0xCE, 0x04, 0x00, 0x06, 0x01, 0x4E, 0x19,
                                        0x01, 0x00, 0x52, 0x19, 0x07, 0x01};

unsigned settingsWord()
{
    unsigned w = config.position.gps_attempt_time;
    return (w >> 16) == 0x4c53 ? w : 0x4c530000u;
}

bool channelOk(unsigned ch)
{
    return ch && ch < channels.getNumChannels() &&
           channels.getByIndex(ch).role == meshtastic_Channel_Role_SECONDARY && service && router;
}

int hexVal(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
} // namespace

bool At6668L1s::receptionOn()
{
    unsigned w = settingsWord();
    return (w & 0x7f) > 0 && (w & 0x7f) <= 120;
}

void At6668L1s::applySettings()
{
    unsigned w = settingsWord();
    unsigned ch = (w >> 9) & 7;
    // Same policy as T1000-E: posting only to the selected channel
    // (none/invalid = local display only, QZSS-DCR never created),
    // Debug bypasses dedup.
    QzssDcr::setCmdPosting(channelOk(ch) ? (int)ch : -1, receptionOn(), (w & 0x2000) != 0);
}

void At6668L1s::sendInit(Stream &serial)
{
    // $PCAS04,FF enables all constellations incl. QZSS L1S tracking;
    // settings are re-sent every start instead of relying on module
    // NVRAM persistence. $PCAS06,0 reports the firmware version.
    // Nothing here drops QZSS tracking (unlike CAS CFG-NAVX or
    // $PCAS04,7, both verified to kill L1S on hardware), so the GPS
    // thread may re-send this whenever $QZQSM goes silent.
    serial.print("$PCAS04,FF*29\r\n");
    serial.write(CFG_MSG_QZQSM_ON, sizeof(CFG_MSG_QZQSM_ON));
    serial.print("$PCAS06,0*1B\r\n");
    lastQzqsmMs = millis();
    LOG_INFO("AT6668 L1S init sent (PCAS04,FF + CFG-MSG $QZQSM + PCAS06,0)");
}

bool At6668L1s::initStale()
{
    // Empty $QZQSM lines arrive every second once periodic output is
    // on, so a minute of silence means the module reset or lost the
    // setting. lastQzqsmMs==0 means init was never sent this boot.
    return lastQzqsmMs == 0 || uint32_t(millis() - lastQzqsmMs) > 60000UL;
}

bool At6668L1s::uranus6Detected()
{
    return uranus6;
}

void At6668L1s::feedByte(uint8_t byte)
{
    char c = static_cast<char>(byte);
    if (c == '\n') {
        line[lineLen] = '\0';
        if (lineLen && line[lineLen - 1] == '\r')
            line[--lineLen] = '\0';
        if (lineLen)
            handleLine(line);
        lineLen = 0;
    } else if (lineLen < sizeof(line) - 1) {
        line[lineLen++] = c;
    } else {
        lineLen = 0; // overlong line: drop and resync on next newline
    }
}

namespace
{
void handleLine(char *text)
{
    // Firmware version reply: $GPTXT,01,01,02,SW=URANUS6,Vx.x.x.x*cs
    // (the version value itself contains commas, so search for "SW=").
    if (strncmp(text, "$GPTXT", 6) == 0) {
        const char *sw = strstr(text, "SW=");
        if (sw) {
            if (strncmp(sw + 3, "URANUS6", 7) == 0)
                uranus6 = true;
            LOG_INFO("AT6668 firmware: %s (L1S needs V6.3.8.0+)", sw + 3);
        }
        return;
    }
    if (strncmp(text, "$QZQSM", 6) != 0)
        return;
    lastQzqsmMs = millis();

    // Verify the NMEA checksum before trusting the payload.
    char *star = strrchr(text, '*');
    if (!star || hexVal(star[1]) < 0 || hexVal(star[2]) < 0)
        return;
    unsigned cs = 0;
    for (char *p = text + 1; p < star; p++)
        cs ^= static_cast<unsigned char>(*p);
    if (cs != static_cast<unsigned>(hexVal(star[1]) * 16 + hexVal(star[2]))) {
        LOG_WARN("AT6668: $QZQSM checksum mismatch");
        return;
    }
    *star = '\0';

    // $QZQSM,<satellite ID>,<63 hex digits>  (empty: $QZQSM,, every second)
    char *comma1 = strchr(text, ',');
    if (!comma1)
        return;
    char *comma2 = strchr(comma1 + 1, ',');
    if (!comma2 || comma2 == comma1 + 1 || !comma2[1])
        return; // empty line: no L1S message this second
    unsigned satId = strtoul(comma1 + 1, nullptr, 10);
    const char *hex = comma2 + 1;
    if (strlen(hex) != 63) {
        LOG_WARN("AT6668: $QZQSM hex length %u (expected 63)", (unsigned)strlen(hex));
        return;
    }
    // 63 hex digits = 252 bits: the 250-bit L1S frame plus 2 pad bits at
    // the end (verified against hardware samples: preamble, MT and
    // CRC-24Q all line up after dropping the low 2 bits).
    uint8_t frame[32] = {};
    for (unsigned i = 0; i < 63; i++) {
        int v = hexVal(hex[i]);
        if (v < 0)
            return;
        // bit position of this nibble in the 252-bit value, MSB first
        unsigned pos = i * 4;
        for (unsigned b = 0; b < 4; b++) {
            unsigned bitPos = pos + b;
            if (bitPos >= 250)
                break; // trailing pad bits
            if (v & (8 >> b))
                frame[bitPos >> 3] |= 1 << (7 - (bitPos & 7));
        }
    }
    frames++;
    unsigned mt = (frame[1] >> 2) & 0x3f;
    LOG_INFO("AT6668 $QZQSM sat=%u mt=%u frames=%lu en=%u", satId, mt, (unsigned long)frames,
             At6668L1s::receptionOn() ? 1 : 0);
    if (At6668L1s::receptionOn())
        feedFrame(satId, frame);
}

void feedFrame(unsigned satId, const uint8_t frame[32])
{
    // QzssDcr expects svId 1-10 (PRN 193-202). $QZQSM reports CASIC
    // satellite IDs (observed 56/61); svId only names the virtual
    // Michibiki node, decoding does not depend on it.
    unsigned svId = 1;
    if (satId >= 193 && satId <= 202)
        svId = satId - 192;
    else if (satId >= 56 && satId <= 65)
        svId = satId - 55;
    // Synthesise a u-blox RXM-SFRBX packet (gnssId 5, sigId 1 = L1S,
    // 8 words, little-endian words) for QzssDcr::consumeByte(), same as
    // the T1000-E AG3335M path in src/gps/L1s.h.
    uint8_t pkt[48] = {0xb5, 0x62, 0x02, 0x13, 40, 0, 5, (uint8_t)svId, 1, 0, 8, 0, 0, 0};
    for (unsigned w = 0; w < 8; w++)
        for (unsigned i = 0; i < 4; i++)
            pkt[14 + w * 4 + i] = frame[w * 4 + (3 - i)];
    uint8_t a = 0, b = 0;
    for (unsigned i = 2; i < 46; i++) {
        a += pkt[i];
        b += a;
    }
    pkt[46] = a;
    pkt[47] = b;
    if (QzssDcr::beginReceiveBatch())
        for (unsigned i = 0; i < 48; i++)
            QzssDcr::consumeByte(pkt[i]);
}
} // namespace
#endif // L1S_AT6668
