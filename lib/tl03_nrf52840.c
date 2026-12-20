/* v9 radio transport for the nRF52840. The caller owns RADIO and PPI for the
 * whole call, with HFCLK running and the BLE event fully stopped. */
#include "tl03_nrf52840.h"
#include <nrf.h>
#if !defined(NRF52840_XXAA)
#error This transport requires the nRF52840
#endif
bool tl03_transmit_power(const tl03_packet *packet, int8_t tx_dbm){
    if (!packet) return false;
    const uint8_t *payload=packet->bytes+4;
    NRF_RADIO_Type *r = NRF_RADIO;
    if (r->STATE != RADIO_STATE_STATE_Disabled) return false;
    uint32_t ppi = NRF_PPI->CHEN;
    NRF_PPI->CHENCLR = ppi;
    uint32_t irq = r->INTENSET;
    r->INTENCLR = irq;
#define FIELDS(X) X(SHORTS) X(PACKETPTR) X(FREQUENCY) X(TXPOWER) X(MODE) X(MODECNF0) X(PCNF0) X(PCNF1) X(BASE0) X(PREFIX0) X(TXADDRESS) X(CRCCNF)
#define SAVE(name) uint32_t old_##name = r->name;
    FIELDS(SAVE)
    r->SHORTS = RADIO_SHORTS_READY_START_Msk | RADIO_SHORTS_END_DISABLE_Msk;
    r->PACKETPTR = (uint32_t)(uintptr_t)payload;
    r->FREQUENCY = 19;                      /* 2419 MHz */
    r->TXPOWER = (uint32_t)(uint8_t)tx_dbm; /* register takes the signed dBm value */
    r->MODE = RADIO_MODE_MODE_Ble_1Mbit;
    r->MODECNF0 = RADIO_MODECNF0_RU_Fast;
    r->PCNF0 = 0;
    r->PCNF1 = 0x031010;                    /* 16 byte static payload, 3 byte base, LSB first */
    r->BASE0 = 0x2abc2300;
    r->PREFIX0 = 8;
    r->TXADDRESS = 0;
    r->CRCCNF = 0;                          /* no hardware CRC, no whitening */
    r->EVENTS_DISABLED = 0;
    __DSB();
    r->TASKS_TXEN = 1;
    for (unsigned i = 0; i < 5500 && !r->EVENTS_DISABLED; ++i) {}
    bool ok=r->EVENTS_DISABLED!=0;
    if (!ok) {
        r->TASKS_DISABLE = 1;
        for (unsigned i = 0; i < 1200 && r->STATE; ++i) {}
    }
    r->EVENTS_READY = r->EVENTS_ADDRESS = r->EVENTS_PAYLOAD = 0;
    r->EVENTS_END = r->EVENTS_DISABLED = r->EVENTS_TXREADY = 0;
    r->EVENTS_PHYEND = r->EVENTS_FRAMESTART = 0;
#define RESTORE(name) r->name = old_##name;
    FIELDS(RESTORE)
#undef RESTORE
#undef SAVE
#undef FIELDS
    __DSB();
    r->INTENSET = irq;
    NRF_PPI->CHENSET = ppi;
    return ok;
}
bool tl03_transmit(const tl03_packet *packet){ return tl03_transmit_power(packet, 8); }
