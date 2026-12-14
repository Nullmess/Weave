

#pragma once

#ifdef __cplusplus
extern "C" {
typedef const char linker_symbol_t;
#else
typedef const void linker_symbol_t;
#endif

extern linker_symbol_t _stack_end;
extern linker_symbol_t _stack_size; /**< Taille de la stack */

extern linker_symbol_t _sidata; /**< Début de la valeur initiale de data */
extern linker_symbol_t _sdata; /**< Début de data */
extern linker_symbol_t _edata; /**< Fin de data */

extern linker_symbol_t _sbss; /**< Début de bss */
extern linker_symbol_t _ebss; /**< Fin de bss */

extern linker_symbol_t _sMB_MEM2; /**< Début RAM2a */
extern linker_symbol_t _eMB_MEM2; /**< Fin RAM2a */

extern linker_symbol_t __heap_start__; /**< Début heap RAM1 */
extern linker_symbol_t __heap_end__; /**< Fin heap RAM1 */

extern linker_symbol_t __free_flash_start__; /* Début flash libre */

#ifdef __cplusplus
}
#endif
