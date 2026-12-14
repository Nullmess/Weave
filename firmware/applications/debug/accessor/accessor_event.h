#pragma once
#include <stdint.h>

class AccessorEvent {
public:
    // Enum des events
    enum class Type : uint8_t {
        Tick,
        Back,
    };

    // Payload
    union {
        uint32_t menu_index;
    } payload;

    // Type d'event
    Type type;
};
