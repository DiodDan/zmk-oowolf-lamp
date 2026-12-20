#ifndef OOWOLF_TL03_H
#define OOWOLF_TL03_H
#include <stdint.h>
#include <stdbool.h>
typedef enum {
    TL03_BRIGHTER=1, TL03_POWER=2, TL03_DIMMER=3, TL03_FRONT=4,
    TL03_REAR=5, TL03_PAIR=6, TL03_UNPAIR=7
} tl03_cmd;
/* Identity bytes in decoded packet order. Keep byte 2 at 1 for the tested family. */
typedef struct { uint8_t id[3]; } tl03_profile;
typedef struct { _Alignas(4) uint8_t bytes[20]; } tl03_packet;
typedef struct {
    tl03_profile profile;
    uint32_t started, last, first;
    uint8_t mode, cmd, prev, a, b, group, copies;
    bool started_tx;
    tl03_packet packet;
} tl03_state;
/* One state per profile. All time arguments are uint32 microseconds. Serialize calls. */
void tl03_init(tl03_state *s, tl03_profile profile, uint8_t seed);
bool tl03_press(tl03_state *s, tl03_cmd cmd, uint32_t now);
void tl03_release(tl03_state *s, tl03_cmd cmd, uint32_t now);
void tl03_cancel(tl03_state *s);
bool tl03_active(const tl03_state *s,uint32_t now);
/* Invoke once per granted TX slot. Every true result consumes one slot. */
bool tl03_next(tl03_state *s,uint32_t now,tl03_packet *out);
/* a,b use decoded wire values. PAIR/UNPAIR encode the special stage only. */
bool tl03_encode(tl03_profile p, tl03_cmd cmd, uint8_t a, uint8_t b, tl03_packet *out);
#endif
