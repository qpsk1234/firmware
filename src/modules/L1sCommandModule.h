#pragma once
#include "configuration.h"
#if defined(TRACKER_T1000_E) || defined(L1S_AT6668)
#include "SinglePortModule.h"

/**
 * L1S settings via text commands on a dedicated channel ("l1s-cmd").
 *
 * T1000-E and C6L+U190 (L1S_AT6668): the settings this controls are the
 * gps_attempt_time magic value (src/gps/L1s.h on T1000-E,
 * src/gps/At6668L1s.cpp on C6L). Other screen devices keep their
 * original QzssDcr UI toggles instead.
 *
 * Local posts (connected phone, official app) are always accepted.
 * Commands received over LoRa are accepted only after remote access is
 * enabled with a local "!l1s remote on" command; the toggle itself can
 * never be changed remotely. See README for the command list.
 */
class L1sCommandModule : public SinglePortModule
{
  public:
    L1sCommandModule();

  protected:
    virtual ProcessMessage handleReceived(const meshtastic_MeshPacket &mp) override;

  private:
    bool remoteAllowed = false;
    bool langEnglish = false; // reply language; default Japanese, persisted in l1s_cmd.dat
    bool remoteLoaded = false;
    uint32_t lastRemoteMs = 0;
    unsigned lastMinutes = 5; // restored by "!l1s on" after "!l1s off" (RAM only)
    struct Seen {
        uint32_t from = 0;
        uint32_t id = 0;
    };
    Seen seen[16];
    unsigned seenIdx = 0;

    void loadRemote();
    bool saveRemote();
    bool alreadySeen(uint32_t from, uint32_t id);
    void reply(const meshtastic_MeshPacket &mp, bool local, const char *text);
    void replyStatus(const meshtastic_MeshPacket &mp, bool local, const char *prefix);
    void replyHelp(const meshtastic_MeshPacket &mp, bool local);
};

extern L1sCommandModule *l1sCommandModule;
#endif // TRACKER_T1000_E || L1S_AT6668
