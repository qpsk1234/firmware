#pragma once
#include "Channels.h"
#include "MeshService.h"
#include "PowerStatus.h"
#include "Router.h"
#include "QzssDcr.h"
namespace L1s {
static uint32_t start;
static bool running;
static uint32_t count43, count44, lastSeenMs, lastPrn;
static uint32_t lastDc, lastRc, rejected;
static uint32_t lastStatusMs;
static uint32_t seenPrns[8]; static unsigned seenPrnCount; static uint32_t lastMt;
static uint32_t activeDiagEndMs, nextDiagMs;
// Reception diagnostics: UART bytes fed to the parser, valid binary
// frame-2017 count (any MT, incl. prn=0 placeholders and SLAS MT47-50),
// and checksum/trailer failures. These separate "module silent" (uart
// flat) from "NMEA only, QZSS/SLAS not enabled" (uart grows, f17 flat)
// from "frames arriving but no L1S lock" (f17 grows, prn=0).
static uint32_t uartBytes, frames2017, framesBad, lastFrameMs;
static bool pairRestart; // re-run PAIR sequence at next GPS thread pass
static unsigned settings() { return config.position.gps_attempt_time; }
// Settings bits (low 16 of gps_attempt_time, magic 0x4C53 in high 16):
// bit0-6 reception minutes (1-120), bit8 USB-continuous, bit9-11 posting
// channel (0-7), bit13 Debug, bit14 active-reception trigger. Bits 7 and
// 12 were unreachable in the original layout (minutes >127 / channel >7
// are invalid), so they carry the active-reception duration code
// (bit7 = low, bit12 = high: 0=1, 1=3, 2=5, 3=10 minutes) and bit15 is
// the dedup-cache reset trigger. Duration/reset bits are only set on the
// trigger save and are cleared when consumed, so the persisted setting
// returns to the original layout; older apps (which never set them) get
// the original 1-minute window.
static unsigned minutes() { return settings()&0x7f; }
static unsigned activeMinutes(unsigned w) {
    static const unsigned table[4]={1,3,5,10};
    return table[((w>>7)&1)|(((w>>12)&1)<<1)];
}
static bool enabled() {
    unsigned w=settings();
    return (w>>16)==0x4c53 && !(w&0x8000) && minutes()>0 && minutes()<=120 && !config.position.fixed_position;
}
static bool debug() { return settings()&0x2000; }
static uint32_t activeUntilMs;
static bool active() { return activeUntilMs && int32_t(activeUntilMs-millis())>0; }
static uint32_t period() {
    return Default::getConfiguredOrDefaultMs(config.position.gps_update_interval, default_gps_update_interval);
}
static bool continuous() {
    return ((settings()&256) && (NRF_POWER->USBREGSTATUS & POWER_USBREGSTATUS_VBUSDETECT_Msk)) ||
        minutes()*60000UL>=period();
}
static bool receiving() { return enabled() || active(); }
static bool due() { return active() || continuous() || uint32_t(millis()-start)>=period(); }
static bool done() { return !active() && !continuous() && uint32_t(millis()-start)>=minutes()*60000UL; }
static unsigned channel() { return (settings()>>9)&7; }
static bool channelOk(unsigned ch) {
    return ch && ch<channels.getNumChannels() &&
        channels.getByIndex(ch).role==meshtastic_Channel_Role_SECONDARY && service && router;
}
// T1000-E only (this header is included only for TRACKER_T1000_E): keep
// QzssDcr posting in line with the settings app (t1000e-l1s-tool), as in
// the original l1s-t1000e design. Enabling L1S in the app enables posting
// to the app-selected channel (bit9-12; unset/invalid = no LoRa posting,
// QZSS-DCR is never created on T1000-E), and Debug (bit13) bypasses
// QzssDcr dedup. This does not touch the QzssDcr forwarding toggle:
// on screen devices that toggle (default off) remains the only way to
// enable posting.
static void syncQzssDcr() {
    unsigned ch=channel();
    QzssDcr::setT1000ePosting(channelOk(ch) ? (int)ch : -1, enabled() || active(), debug() || active());
}
// Outgoing queue: long texts are split into <=180-byte chunks (UTF-8 safe)
// and sent one every 5 seconds so the mesh is not flooded.
struct Outbox { char text[200]; uint8_t channel; };
static Outbox outbox[8];
static unsigned outHead, outTail;
static uint32_t lastSendMs;
static void sendNow(unsigned ch, const char *text, bool ccToPhone=true) {
    auto packet=router->allocForSending();
    if(!packet)return;
    packet->channel=ch;packet->to=NODENUM_BROADCAST;packet->want_ack=false;
    packet->decoded.portnum=meshtastic_PortNum_TEXT_MESSAGE_APP;
    auto &body=packet->decoded.payload;
    body.size=snprintf((char*)body.bytes,sizeof(body.bytes),"%s",text);
    service->sendToMesh(packet,RX_SRC_LOCAL,ccToPhone);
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
// Periodic satellite/reception status. Normally debug log (LogRadio)
// only; during an active-reception window it is also sent as text once a
// minute (at the end for a 1-minute window) to the connected phone only:
// diagnostics are for the settings app, never a LoRa/channel post.
static void sendDiag(const char *text) {
    if(!service || !router) return;
    // Always deliver a copy straight to the connected phone first: going
    // through sendToMesh ccToPhone loses the diagnostic whenever the
    // router/TX hook defers or drops the LoRa send (carrier sense etc.),
    // which made the active-reception window report nothing at all.
    auto packet=router->allocForSending();
    if(packet) {
        packet->channel=channel();packet->to=NODENUM_BROADCAST;packet->want_ack=false;
        packet->decoded.portnum=meshtastic_PortNum_TEXT_MESSAGE_APP;
        auto &body=packet->decoded.payload;
        body.size=snprintf((char*)body.bytes,sizeof(body.bytes),"%s",text);
        service->sendToPhone(packet);
    }
    // No LoRa copy: diagnostics are for the connected phone. Sending the
    // status to the mesh held TX-queue/packet-pool slots while the
    // Japan TX hook deferred for carrier sense, and pool exhaustion then
    // silently dropped the phone copy too (config ack / L1SSTAT missing).
}
static void postStatus(bool toPhone) {
    uint32_t now=millis();
    lastStatusMs=now;
    bool usb=(NRF_POWER->USBREGSTATUS & POWER_USBREGSTATUS_VBUSDETECT_Msk)!=0;
    int batt=powerStatus && powerStatus->getHasBattery() ? powerStatus->getBatteryChargePercent() : -1;
    uint32_t ago=lastSeenMs ? uint32_t(now-lastSeenMs)/1000 : 0;
    char prns[48]=""; unsigned o=0;
    for(unsigned i=0;i<seenPrnCount && o<40;i++)
        o+=snprintf(prns+o,sizeof(prns)-o,"%s%lu",i?",":"",(unsigned long)seenPrns[i]);
    char text[260];
    snprintf(text,sizeof(text),
        "[QZSS] L1SSTAT run=%u cont=%u usb=%u batt=%d prn=%lu prns=%s mt=%lu mt43=%lu mt44=%lu ago=%lus ch=%u min=%u per=%lus dc=%lu rc=%lu rej=%lu dbg=%u act=%u remain=%lus en=%u uart=%lu f17=%lu bad=%lu sats=%d fix=%d",
        running?1:0, continuous()?1:0, usb?1:0, batt,
        (unsigned long)lastPrn, seenPrnCount?prns:"-", (unsigned long)lastMt,(unsigned long)count43,(unsigned long)count44,(unsigned long)ago,channel(),minutes(),(unsigned long)(period()/1000),
        (unsigned long)lastDc,(unsigned long)lastRc,(unsigned long)rejected,debug()?1:0,active()?1:0,
        active()?(unsigned long)(uint32_t(activeUntilMs-now)/1000):0UL,enabled()?1:0,
        (unsigned long)uartBytes,(unsigned long)frames2017,(unsigned long)framesBad,
        gps ? (int)gps->p.sats_in_view : -1, gps ? (int)gps->p.fix_quality : -1);
    LOG_INFO("%s",text);
    if(toPhone) sendDiag(text);
}
static void tick() {
    drainOutbox();
    unsigned w=settings();
    bool magic=(w>>16)==0x4c53;
    // Dedup-cache reset trigger (bit15, settings app button): clear the
    // persistent QzssDcr cache and confirm to the phone only.
    if(magic && (w&0x8000)) {
        config.position.gps_attempt_time &= ~0x8000u;
        bool ok=QzssDcr::resetDedupCache();
        sendDiag(ok ? "[QZSS] L1S dedup cache reset"
                    : "[QZSS] L1S dedup cache reset failed (not ready)");
        w=settings();
    }
    // Active reception trigger works even if normal L1S enable conditions
    // (minutes/fixed_position) would keep enabled() false: it is a
    // diagnostic action from the settings app.
    bool trigger=magic && (w&0x4000);
    if(trigger) {
        // Consume the trigger and duration bits so the persisted setting
        // does not retrigger forever; pressing the app button again sets
        // them again.
        config.position.gps_attempt_time &= ~(0x4000u|0x1000u|0x80u);
        if(!active()) {
            unsigned mins=activeMinutes(w);
            activeUntilMs=millis()+mins*60000UL;
            // Diagnostics are not sent every 10 s: one at the end of a
            // 1-minute window, then once a minute for longer windows
            // (the config ack already confirms the press immediately).
            activeDiagEndMs=activeUntilMs;
            nextDiagMs=millis()+60000UL;
            if(int32_t(nextDiagMs-activeDiagEndMs)>0) nextDiagMs=activeDiagEndMs;
            seenPrnCount=0;
            // An active window must re-assert the PAIR setup: with
            // continuous settings (minutes*60 >= period) running stays
            // true forever and the sequence otherwise runs only once at
            // boot, so a module that slept/reset since then never gets
            // QZSS/SLAS re-enabled and the window sees no frames at all.
            pairRestart=true;
            syncQzssDcr();
            return;
        }
    }
    syncQzssDcr();
    uint32_t now=millis();
    if(activeDiagEndMs && int32_t(now-nextDiagMs)>=0) {
        postStatus(true); // phone only, see sendDiag
        if(int32_t(now-activeDiagEndMs)>=0) activeDiagEndMs=0;
        else {
            nextDiagMs+=60000UL;
            if(int32_t(nextDiagMs-activeDiagEndMs)>0) nextDiagMs=activeDiagEndMs;
        }
        return;
    }
    if(!enabled() && !active())return;
    if(lastStatusMs && uint32_t(now-lastStatusMs)<60000UL)return;
    postStatus(false); // LogRadio only outside the diagnostic schedule
}
// Feed the AG3335M 212-bit L1S data field to QzssDcr (t-miura) by
// reconstructing the full 250-bit frame (preamble + MT + 212bit + CRC-24Q)
// and synthesising a u-blox RXM-SFRBX packet for its consumeByte() parser.
// Japanese expansion, dedup/cache and channel posting are QzssDcr's job.
static uint32_t crc24q(const uint8_t *frame) {
    uint32_t crc=0;
    for(unsigned i=0;i<226;i++){
        unsigned bit=(frame[i>>3]>>(7-(i&7)))&1;
        unsigned top=(crc>>23)&1;
        crc=((crc<<1)&0xffffff);
        if(top^bit)crc^=0x864cfb;
    }
    return crc;
}
static void feedQzssDcr(unsigned mt, unsigned prn, const uint8_t *p) {
    uint8_t frame[32]={};
    // bit writer, MSB first
    unsigned pos=0;
    auto put=[&](uint32_t v,unsigned n){for(unsigned i=0;i<n;i++){unsigned b=(v>>(n-1-i))&1;frame[pos>>3]|=b<<(7-(pos&7));pos++;}};
    put(0x53,8); put(mt,6);
    for(unsigned i=0;i<212;i++) put((p[i>>3]>>(7-(i&7)))&1,1);
    put(crc24q(frame),24);
    // AG3335M reports L1S PRNs (observed 185), not the 193-202 L1C/A PRNs
    // QzssDcr assumes (192+svId). Map 183-192 and 193-202 both to svId 1-10;
    // svId only names the virtual node, decoding does not depend on it.
    unsigned svId = prn>192 ? prn-192 : (prn>=183 ? prn-182 : prn);
    if(!svId || svId>10) svId=1;
    // UBX RXM-SFRBX: class 0x02 id 0x13, payload 8 + 8 words
    uint8_t pkt[8+40]={0xb5,0x62,0x02,0x13,40,0, 5,(uint8_t)svId,1,0,8,0,0,0};
    for(unsigned w=0;w<8;w++) for(unsigned i=0;i<4;i++) pkt[14+w*4+i]=frame[w*4+(3-i)];
    uint8_t a=0,b=0;
    for(unsigned i=2;i<46;i++){a+=pkt[i];b+=a;}
    pkt[46]=a;pkt[47]=b;
    if(QzssDcr::beginReceiveBatch())
        for(unsigned i=0;i<48;i++) QzssDcr::consumeByte(pkt[i]);
}
static void report(unsigned mt, unsigned prn, const uint8_t *p) {
    // dc/rc bits are MT43 header fields; for MT44 they are DCX payload bits.
    LOG_INFO("L1S frame mt=%u prn=%u dc=%u rc=%u", mt, prn, (p[0]>>1)&15, p[0]>>5);
    // Count first: the diagnostic used to print the pre-increment counts, so
    // the first MT44 frame showed mt44=0 and looked like a decode failure.
    if(mt==43)count43++; else if(mt==44)count44++;
    lastSeenMs=millis(); lastMt=mt;
    if(prn) {
        lastPrn=prn;
        bool known=false; for(unsigned i=0;i<seenPrnCount;i++) if(seenPrns[i]==prn)known=true;
        if(!known && seenPrnCount<8) seenPrns[seenPrnCount++]=prn;
    }
    // No per-frame diagnostic text: frame details (mt/prn/counts/dc/rc)
    // are summarised in the once-a-minute L1SSTAT during active
    // reception; the frame line above stays in the debug log.
    // prn=0 is the module placeholder before L1S lock (payload carries no
    // satellite): do not feed it to QzssDcr as a bogus svId=1 frame.
    if(!prn){ rejected++; return; }
    unsigned rc=p[0]>>5, dc=(p[0]>>1)&15;
    if(mt==43){ lastDc=dc; lastRc=rc; }
    if(mt==43 && (!rc || !dc)){ rejected++; return; }
    if(mt==44) {
        bool allZero=true;
        for(unsigned i=0;i<26;i++) if(p[i]){allZero=false;break;}
        if(allZero)return;
    }
    syncQzssDcr();
    feedQzssDcr(mt,prn,p);
}
#include "L1sParser.h"
}
