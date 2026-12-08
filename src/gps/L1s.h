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
    return (w>>16)==0x4c53 && !(w&0x8000) && (w&255)>0 && (w&255)<=120 && !config.position.fixed_position;
}
static bool debug() { return settings()&0x2000; }
static uint32_t activeUntilMs;
static bool active() { return activeUntilMs && int32_t(activeUntilMs-millis())>0; }
static uint32_t period() {
    return Default::getConfiguredOrDefaultMs(config.position.gps_update_interval, default_gps_update_interval);
}
static bool continuous() {
    return ((settings()&256) && (NRF_POWER->USBREGSTATUS & POWER_USBREGSTATUS_VBUSDETECT_Msk)) ||
        (settings()&255)*60000UL>=period();
}
static bool due() { return active() || continuous() || uint32_t(millis()-start)>=period(); }
static bool done() { return !active() && !continuous() && uint32_t(millis()-start)>=(settings()&255)*60000UL; }
static unsigned channel() { return (settings()>>9)&15; }
static bool channelOk(unsigned ch) {
    return ch && ch<channels.getNumChannels() &&
        channels.getByIndex(ch).role==meshtastic_Channel_Role_SECONDARY && service && router;
}
// Outgoing queue: long texts are split into <=180-byte chunks (UTF-8 safe)
// and sent one every 5 seconds so the mesh is not flooded.
struct Outbox { char text[200]; uint8_t channel; };
static Outbox outbox[8];
static unsigned outHead, outTail;
static uint32_t lastSendMs;
static void sendNow(unsigned ch, const char *text) {
    auto packet=router->allocForSending();
    if(!packet)return;
    packet->channel=ch;packet->to=NODENUM_BROADCAST;packet->want_ack=false;
    packet->decoded.portnum=meshtastic_PortNum_TEXT_MESSAGE_APP;
    auto &body=packet->decoded.payload;
    body.size=snprintf((char*)body.bytes,sizeof(body.bytes),"%s",text);
    service->sendToMesh(packet,RX_SRC_LOCAL,true);
    lastSendMs=millis();
}
static void postText(unsigned ch, const char *text) {
    unsigned len=strlen(text);
    if(len<=180) { sendNow(ch,text); return; }
    unsigned parts=(len+159)/160;
    unsigned pos=0;
    for(unsigned i=0;i<parts;i++) {
        unsigned next=(outTail+1)%8;
        if(next==outHead)break; // queue full: drop the rest
        unsigned chunk=len-pos>160?160:len-pos;
        while(chunk>0 && pos+chunk<len && (text[pos+chunk]&0xc0)==0x80)chunk--;
        auto &o=outbox[outTail];
        o.channel=ch;
        snprintf(o.text,sizeof(o.text),"(%u/%u) %.*s",i+1,parts,(int)chunk,text+pos);
        outTail=next;
        pos+=chunk;
    }
}
static void drainOutbox() {
    if(outHead==outTail)return;
    if(lastSendMs && uint32_t(millis()-lastSendMs)<5000UL)return;
    sendNow(outbox[outHead].channel,outbox[outHead].text);
    outHead=(outHead+1)%8;
}
// Periodic satellite/reception status for the settings app, via debug log
// (LogRadio) only; no longer posted to a mesh channel.
static void tick() {
    drainOutbox();
    if(!enabled())return;
    if((settings()&0x4000) && !active()) { activeUntilMs=millis()+60000UL; lastStatusMs=0; }
    uint32_t now=millis();
    if(lastStatusMs && uint32_t(now-lastStatusMs)<60000UL)return;
    unsigned ch=channel();
    lastStatusMs=now;
    bool usb=(NRF_POWER->USBREGSTATUS & POWER_USBREGSTATUS_VBUSDETECT_Msk)!=0;
    int batt=powerStatus && powerStatus->getHasBattery() ? powerStatus->getBatteryChargePercent() : -1;
    uint32_t ago=lastSeenMs ? uint32_t(now-lastSeenMs)/1000 : 0;
    char text[160];
    snprintf(text,sizeof(text),
        "[QZSS] L1SSTAT run=%u cont=%u usb=%u batt=%d prn=%lu mt43=%lu mt44=%lu ago=%lus ch=%u min=%u per=%lus dc=%lu rc=%lu rej=%lu",
        running?1:0, continuous()?1:0, usb?1:0, batt,
        (unsigned long)lastPrn,(unsigned long)count43,(unsigned long)count44,(unsigned long)ago,ch,settings()&255,(unsigned long)(period()/1000),
        (unsigned long)lastDc,(unsigned long)lastRc,(unsigned long)rejected,debug()?1:0,active()?1:0);
    LOG_INFO("%s",text);
}
static void report(unsigned mt, unsigned prn, const uint8_t *p) {
    // Debug: log every received frame before dedup/rejection (visible in app debug log).
    LOG_INFO("L1S frame mt=%u prn=%u dc=%u rc=%u", mt, prn, (p[0]>>1)&15, p[0]>>5);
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
    for(auto &e:history) { if(debug())break;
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
