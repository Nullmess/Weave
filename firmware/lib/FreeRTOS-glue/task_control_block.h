#pragma once

#include <FreeRTOS.h>
#include <task.h>

#if tskKERNEL_VERSION_MAJOR != 10 || tskKERNEL_VERSION_MINOR != 6 || tskKERNEL_VERSION_BUILD != 2
#error "Weave requires the pinned FreeRTOS Kernel 10.6.2"
#endif

typedef struct {
    volatile StackType_t * pxTopOfStack; /* Pointeur sommet stack obligatoirement premier membre TCB */

    #if ( portUSING_MPU_WRAPPERS == 1 )
        xMPU_SETTINGS xMPUSettings; /* Settings MPU obligatoirement deuxième membre TCB */
    #endif

    ListItem_t xStateListItem;                  /* Liste state task détermine Ready/Blocked/Suspended */
    ListItem_t xEventListItem;                  /* Référence task depuis event list */
    UBaseType_t uxPriority;                     /* Priorité : 0 minimale */
    StackType_t * pxStack;                      /* Début stack */
    char pcTaskName[ configMAX_TASK_NAME_LEN ]; /* Nom task descriptif pour debug uniquement */ /*lint !e971 Unqualified char types are allowed for strings and single characters only. */

    #if ( ( portSTACK_GROWTH > 0 ) || ( configRECORD_STACK_HIGH_ADDRESS == 1 ) )
        StackType_t * pxEndOfStack; /* Adresse stack valide la plus haute */
    #endif

    #if ( portCRITICAL_NESTING_IN_TCB == 1 )
        UBaseType_t uxCriticalNesting; /* Profondeur critical section si port sans compteur propre */
    #endif

    #if ( configUSE_TRACE_FACILITY == 1 )
        UBaseType_t uxTCBNumber;  /* Numéro incrémental TCB pour détecter recréation depuis debugger */
        UBaseType_t uxTaskNumber; /* Compteur réservé aux outils de trace externes */
    #endif

    #if ( configUSE_MUTEXES == 1 )
        UBaseType_t uxBasePriority; /* Dernière priorité assignée pour priority inheritance */
        UBaseType_t uxMutexesHeld;
    #endif

    #if ( configUSE_APPLICATION_TASK_TAG == 1 )
        TaskHookFunction_t pxTaskTag;
    #endif

    #if ( configNUM_THREAD_LOCAL_STORAGE_POINTERS > 0 )
        void * pvThreadLocalStoragePointers[ configNUM_THREAD_LOCAL_STORAGE_POINTERS ];
    #endif

    #if ( configGENERATE_RUN_TIME_STATS == 1 )
        configRUN_TIME_COUNTER_TYPE ulRunTimeCounter; /* Temps cumulé en état Running */
    #endif

    #if ( configUSE_C_RUNTIME_TLS_SUPPORT == 1 )
        configTLS_BLOCK_TYPE xTLSBlock;
    #endif

    #if ( configUSE_TASK_NOTIFICATIONS == 1 )
        volatile uint32_t ulNotifiedValue[ configTASK_NOTIFICATION_ARRAY_ENTRIES ];
        volatile uint8_t ucNotifyState[ configTASK_NOTIFICATION_ARRAY_ENTRIES ];
    #endif

    /* Voir définition tskSTATIC_AND_DYNAMIC_ALLOCATION_POSSIBLE dans FreeRTOS.h */

    #if ( tskSTATIC_AND_DYNAMIC_ALLOCATION_POSSIBLE != 0 ) /*lint !e731 !e9029 Macro has been consolidated for readability reasons. */
        uint8_t ucStaticallyAllocated;                     /* pdTRUE : allocation statique, aucune libération mémoire */
    #endif

    #if ( INCLUDE_xTaskAbortDelay == 1 )
        uint8_t ucDelayAborted;
    #endif

    #if ( configUSE_POSIX_ERRNO == 1 )
        int iTaskErrno;
    #endif
} TaskControlBlock;

_Static_assert(sizeof(TaskControlBlock) == sizeof(StaticTask_t), "FreeRTOS TCB layout mismatch");
