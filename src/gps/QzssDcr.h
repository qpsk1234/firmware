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

// Creates the QZSS-DCR secondary channel if missing (all devices, at
// boot) and, once only, makes it the default posting channel.
void ensureChannel();
void begin();
bool isEnabled();
bool isForwardingEnabled();
// Posting hop_limit / ok_to_mqtt for DCR/DCX LoRa posts. Defaults are
// hop=0 and mqtt off (DontMqttMeBro); persisted in /prefs/l1s_cmd.dat v2
// and changeable via l1s-cmd on command devices. Screen devices keep the
// defaults unless the file already carries other values.
uint8_t postingHopLimit();
bool postingMqttOk();
bool setPostingHopLimit(uint8_t hop);
bool setPostingMqttOk(bool ok);
// One-time migration flag: the posting channel has been auto-set to the
// auto-created QZSS-DCR channel once; afterwards the user's ch setting wins.
bool channelDefaultMigrated();
bool markChannelDefaultMigrated();
bool setForwardingEnabled(bool enabled);
#if defined(TRACKER_T1000_E) || defined(L1S_AT6668)
void setT1000ePosting(int channel, bool forwarding, bool dedupBypass);
inline void setCmdPosting(int channel, bool forwarding, bool dedupBypass)
{
    setT1000ePosting(channel, forwarding, dedupBypass);
}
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
