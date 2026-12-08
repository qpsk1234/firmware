#pragma once
#include "Channels.h"
#include "MeshService.h"
#include "PowerStatus.h"
#include "Router.h"
#include "L1sText.h"
namespace L1s {
static uint32_t start;
static bool running;
static uint32_t count43, count44, lastSeenMs, lastPrn;
static uint32_t lastDc, lastRc, rejected;
static uint32_t lastStatusMs;
static unsigned settings() { return config.position.gps_attempt_time; }
static bool enabled() {
    unsigned w=settings();
    return (w>>16)==0x4c53 && !(w&0xe000) && (w&255)>0 && (w&255)<=120 && !config.position.fixed_position;
}
static uint32_t period() {
    return Default::getConfiguredOrDefaultMs(config.position.gps_update_interval, default_gps_update_interval);
}
static bool continuous() {
    return ((settings()&256) && (NRF_POWER->USBREGSTATUS & POWER_USBREGSTATUS_VBUSDETECT_Msk)) ||
        (settings()&255)*60000UL>=period();
}
static bool due() { return continuous() || uint32_t(millis()-start)>=period(); }
static bool done() { return !continuous() && uint32_t(millis()-start)>=(settings()&255)*60000UL; }
static unsigned channel() { return (settings()>>9)&15; }
static bool channelOk(unsigned ch) {
    return ch && ch<channels.getNumChannels() &&
        channels.getByIndex(ch).role==meshtastic_Channel_Role_SECONDARY && service && router;
}
static void tick() {}
static void report(unsigned mt, unsigned prn, const uint8_t *p) {
    lastSeenMs=millis(); lastPrn=prn;
    if(mt==43)count43++; else if(mt==44)count44++;
    unsigned ch=channel();
    if(!channelOk(ch))return;
    // MT43 header sanity (report classification / disaster category);
    // MT44 (DCX) has a different layout, so only skip all-zero null frames.
    unsigned rc=p[0]>>5, dc=(p[0]>>1)&15;
    if(mt==43){ lastDc=dc; lastRc=rc; }
    // RC: 1=発表 2=訂正 3=取消 ... 7=訓練。訓練も含め全て通す。
    if(mt==43 && (!rc || !dc)){ rejected++; return; }
    if(mt==44) {
        bool allZero=true;
        for(unsigned i=0;i<26;i++) if(p[i]){allZero=false;break;}
        if(allZero)return;
    }
    struct Entry { uint8_t data[26]; uint8_t channel; uint8_t mt; uint32_t when; };
    static Entry history[64]={};
    static unsigned cursor;
    uint8_t key[26]; memcpy(key,p,26);key[25]&=0xfe;
    uint32_t now=millis();
    for(auto &e:history) {
        if(e.channel && uint32_t(now-e.when)>=86400000UL)e.channel=0;
        if(e.channel==ch && e.mt==mt && !memcmp(e.data,key,26))return;
    }
    // Post the Japanese text itself (split by postText when long) so the
    // official app can read it without a decoder.
    char text[1024];
    if(mt==43)
        L1sText::formatMt43(p,text,sizeof(text));
    else
        snprintf(text,sizeof(text),"[QZSS] Lアラート(DCX)を受信しました");
    postText(ch,text);
    auto &e=history[cursor++%64];memcpy(e.data,key,26);e.channel=ch;e.mt=mt;e.when=now;
}
#include "L1sParser.h"
}
