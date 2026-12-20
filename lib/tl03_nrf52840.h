#ifndef OOWOLF_TL03_NRF52840_H
#define OOWOLF_TL03_NRF52840_H
#include "tl03.h"
/* Send one aligned packet from RAM. Synchronous. Call only inside an exclusive
 * radio slot: RADIO idle, radio timers stopped, HFCLK running. tx_dbm must be a
 * value the nRF52840 TXPOWER register accepts (+8..+2, 0, -4, -8, -12, -16, -20, -40).
 * Returns true when the local transmission completed. The lamp sends no reply. */
bool tl03_transmit_power(const tl03_packet *packet, int8_t tx_dbm);
/* v9 behaviour, +8 dBm. */
bool tl03_transmit(const tl03_packet *packet);
#endif
