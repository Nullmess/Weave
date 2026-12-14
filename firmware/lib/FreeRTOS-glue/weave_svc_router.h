#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Contrat port interne, jamais exporté via SDK FAP */
typedef enum { WeaveSvcReject, WeaveSvcStart, WeaveSvcUser } WeaveSvcRoute;
typedef enum { WeaveSvcCold, WeaveSvcArmed, WeaveSvcRunning } WeaveSvcPhase;
static inline WeaveSvcRoute weave_svc_route(WeaveSvcPhase* phase, uint32_t exc_return,
                                           uint32_t control, bool start_instruction) {
    if(*phase == WeaveSvcArmed && exc_return == UINT32_C(0xfffffff9) &&
       !(control & 1U) && start_instruction) {
        *phase = WeaveSvcRunning;
        return WeaveSvcStart;
    }
    if(*phase == WeaveSvcRunning && (control & 1U) &&
       (exc_return == UINT32_C(0xfffffffd) || exc_return == UINT32_C(0xffffffed)))
        return WeaveSvcUser;
    return WeaveSvcReject;
}

/* Callback scheduler privilégié, remis à zéro à chaque switch */
typedef bool (*WeaveSvcDispatch)(uint32_t exc_return, uint32_t control, uint32_t psp);
void weave_port_svc_switch(void);
bool weave_port_svc_set_dispatch(WeaveSvcDispatch dispatch);
