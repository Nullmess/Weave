#pragma once
#include "weave_hardware_policy.h"

/* Préparation interne des tasks isolées, arena exclusive et effacée, aucune allocation */
bool weave_mpu_plan_layout(WeaveMpuRange arena, const uint32_t bytes[4], WeaveMpuLayout* out);

/* Réservé au gateway Weave, pas un numéro syscall FreeRTOS, frames PSP basic et étendues */
#define WEAVE_MPU_SVC_NUMBER 127U
#define WEAVE_MPU_EXC_RETURN_THREAD_PSP UINT32_C(0xfffffffd)
#define WEAVE_MPU_EXC_RETURN_THREAD_PSP_FPU UINT32_C(0xffffffed)

typedef struct {
    uint32_t exc_return, control, frame_address;
} WeaveMpuSvcContext;

/* Appelé par handler de confiance, task épinglée, retourne true si dispatch réussi */
bool weave_mpu_svc_dispatch(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    const WeaveMpuSvcContext* context, const WeaveMpuCallBackend* backend);

typedef enum {
    WeaveMpuSvcInvalidFrame,
    WeaveMpuSvcRejected,
    WeaveMpuSvcCompleted,
} WeaveMpuSvcResult;
/* Mêmes checks que dispatch, retour 1/0 dans R0 validé, frames invalides jamais écrites */
WeaveMpuSvcResult weave_mpu_svc_complete(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    const WeaveMpuSvcContext* context, const WeaveMpuCallBackend* backend);

/* Adapter natif, dans handler SVC masqué de la task courante, exige CONTROL et EXC_RETURN */
WeaveMpuSvcResult weave_mpu_svc_dispatch_native(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    const WeaveMpuSvcContext* context, uint32_t capabilities);

/* Gateway SVC pour switch scheduler, appelé en PendSV masqué après install des mappings */
bool weave_mpu_svc_bind_current(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    unsigned first, uint32_t capabilities);
