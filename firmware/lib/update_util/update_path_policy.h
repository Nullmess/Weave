#pragma once
#include <stdbool.h>
#include <stddef.h>

/* Membres du package = noms feuilles ; rejette alias FAT, séparateurs, préfixes */
static inline bool update_path_component_valid(const char* s, size_t n) {
    if(!s || !n || n > 255U || s[n-1] == '.' || s[n-1] == ' ' || s[0] == ' ') return false;
    for(size_t i=0; i<n; ++i) {
        unsigned char c=(unsigned char)s[i];
        if(c < 32U || c == 127U || c == '/' || c == '\\' || c == ':' || c == '*' ||
           c == '?' || c == '"' || c == '<' || c == '>' || c == '|') return false;
    }
    return true;
}

/* Chemin absolu dans le mount SD, sans composant vide/dot/traversal */
static inline bool update_path_absolute_valid(const char* s) {
    if(!s || *s++ != '/') return false;
    const char* start=s;
    for(;; ++s) {
        if(*s == '/' || !*s) {
            if(!update_path_component_valid(start,(size_t)(s-start))) return false;
            if(!*s) return true;
            start=s+1;
        }
    }
}
