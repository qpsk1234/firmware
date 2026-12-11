#pragma once

#include <cstdint>

struct _meshtastic_MeshPacket;

namespace QzssDcr
{
inline constexpr char SETTINGS_FILE_NAME[] = "/prefs/qzss_dcr.dat";
inline constexpr uint8_t MAX_QZSS_SATELLITES = 10;
inline constexpr uint32_t MICHIBIKI_NODE_NUM = 0x515A5301;
inline constexpr uint32_t MICHIBIKI_NODE_NUM_BASE = MICHIBIKI_NODE_NUM - 1;

struct SatelliteStatus {
    uint8_t svId;
    uint8_t cno;
};

struct SatelliteReceptionStatus {
    uint8_t cno;
    uint8_t messageType;
    uint32_t lastL1SAgeSeconds;
    bool hasL1S;
};

// Create the QZSS-DCR channel only once reception is turned on with the
// on-screen toggle (screen devices). T1000-E never creates it.
void ensureChannelIfEnabled();
void begin();
bool isEnabled();
bool isForwardingEnabled();
bool setForwardingEnabled(bool enabled);
#if defined(TRACKER_T1000_E) || defined(L1S_AT6668)
// Command/settings-app posting control (T1000-E settings app, C6L l1s-cmd). The T1000-E
// has no screen, so enabling L1S in the settings app also enables posting
// to the app-selected channel (channel >= 0; -1 = none selected, so no
// LoRa posting and no QZSS-DCR creation), and dedupBypass reposts duplicates
// (settings-app Debug mode). Screen devices do not have this API: there,
// posting is enabled only by the original on-screen forwarding toggle
// (default off).
void setT1000ePosting(int channel, bool forwarding, bool dedupBypass);
// Same control under a device-neutral name (C6L l1s-cmd commands).
inline void setCmdPosting(int channel, bool forwarding, bool dedupBypass)
{
    setT1000ePosting(channel, forwarding, dedupBypass);
}
// Clear the persistent dedup (recent-message) cache at the
// settings app's request and flush it to storage immediately, so already
// seen alerts can be posted again. Returns false if not initialised yet.
bool resetDedupCache();
#endif
bool isMeshText(const _meshtastic_MeshPacket &packet);
void handleMeshText(const _meshtastic_MeshPacket &packet);
bool isUbloxM10Detected();
bool getCapturedSatellite(uint8_t &svId, uint8_t *ageSeconds = nullptr);
bool getSatelliteStatus(SatelliteStatus *satellites, uint8_t &count);
bool getLastSatelliteCno(uint8_t svId, uint8_t &cno);
bool getSatelliteReceptionStatus(uint8_t svId, SatelliteReceptionStatus &status);
void logDiagnostics(const char *powerState);
void setUbloxM10Detected(bool detected);
bool setEnabled(bool enabled);
void setReceptionEnabled(bool enabled);
void reset();
bool beginReceiveBatch();
bool consumeByte(uint8_t byte);
} // namespace QzssDcr
