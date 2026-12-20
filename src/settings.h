#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sun4c.h"

/* Models in sdlsun: sun4c (SS1, SS2) plus desktop sun4m (SS20) */
#define SUN_MODEL_SS20  SUN4C_MODELS
#define SUN_MODELS      (SUN4C_MODELS + 1)

/* The machine, kept in the settings file (section "sun") */
typedef struct {
    uint8_t model;          /* SUN4C_SS1, SUN4C_SS2, or SUN_MODEL_SS20 */
    uint16_t ram_mb;        /* its memory */
    uint8_t fb;             /* sbusfb_type_t in SBus slot 3: none (a server, ttya), the bwtwo, the cgthree */
    uint8_t net;            /* the Ethernet: 0 nothing on its cable, 1 esp32emu's usernet (a NAT) */
} settings_t;

extern settings_t settings;

/* The memory each model takes (the setup screen's Memory row) */
typedef struct {
    uint16_t mb;
    const char *name;       /* the button */
} memory_t;

const memory_t *settings_memories(int model, int *count);

/* The model's defaults */
void settings_defaults(int model);

void settings_load(void);
void settings_save(void);
