#pragma once
namespace L1s {
static uint32_t start;
static bool running;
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
static void tick() {}
static bool feed(uint8_t) { return false; }
}
