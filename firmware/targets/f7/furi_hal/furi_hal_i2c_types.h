#pragma once

#include <stm32wbxx_ll_i2c.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FuriHalI2cBus FuriHalI2cBus;
typedef struct FuriHalI2cBusHandle FuriHalI2cBusHandle;

/** États du bus I2C FuriHal */
typedef enum {
    FuriHalI2cBusEventInit, /* Init bus au démarrage système */
    FuriHalI2cBusEventDeinit, /* Deinit bus à arrêt système */
    FuriHalI2cBusEventLock, /* Bus lock avant activation */
    FuriHalI2cBusEventUnlock, /* Bus unlock après désactivation */
    FuriHalI2cBusEventActivate, /* Activation bus avant activation handle */
    FuriHalI2cBusEventDeactivate, /* Désactivation bus après désactivation handle */
} FuriHalI2cBusEvent;

/** Callback d'events du bus I2C */
typedef void (*FuriHalI2cBusEventCallback)(FuriHalI2cBus* bus, FuriHalI2cBusEvent event);

/** Bus I2C FuriHal */
struct FuriHalI2cBus {
    I2C_TypeDef* i2c;
    const FuriHalI2cBusHandle* current_handle;
    FuriHalI2cBusEventCallback callback;
};

/** États du handle I2C */
typedef enum {
    FuriHalI2cBusHandleEventActivate, /* Activation handle, GPIO connectées, config bus appliquée */
    FuriHalI2cBusHandleEventDeactivate, /* Désactivation handle, GPIO déconnectées, config bus reset */
} FuriHalI2cBusHandleEvent;

/** Callback d'events du handle I2C */
typedef void (*FuriHalI2cBusHandleEventCallback)(
    const FuriHalI2cBusHandle* handle,
    FuriHalI2cBusHandleEvent event);

/** Handle I2C FuriHal */
struct FuriHalI2cBusHandle {
    FuriHalI2cBus* bus;
    FuriHalI2cBusHandleEventCallback callback;
};

#ifdef __cplusplus
}
#endif
