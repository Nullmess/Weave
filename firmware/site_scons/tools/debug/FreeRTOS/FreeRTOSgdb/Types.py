# Types.py - Carl Allendorph - 05NOV2014

# Types standards pour l'inspection FreeRTOS

import gdb


class StdTypes:
    uint32_t = gdb.lookup_type("uint32_t")
    uint16_t = gdb.lookup_type("uint16_t")
