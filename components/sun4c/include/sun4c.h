#pragma once

/*
 * Sun's sun4c workstations, platform independent (no SDL, no host
 * calls): the SPARCstation 1 (Sun 4/60) first. The machine gives the
 * memory and the boot PROM's image (sun4c_config_t); the CPU is
 * components/sparc's, the devices this component's.
 *
 * Under way (TODO.md): the models and their boot PROMs so far; the memory
 * map, the MMU and the devices are phase 3 on.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    SUN4C_SS1,                      /* SPARCstation 1, Sun 4/60 */
    SUN4C_MODELS
} sun4c_model_t;

/* What a model is, as its documentation has it (docs/hardware.md) */
typedef struct {
    const char *name;               /* "SPARCstation 1" */
    const char *sun_name;           /* "Sun 4/60" */
    const char *cpu;                /* "Fujitsu MB86901A at 20 MHz" */
    uint32_t cpu_hz;
    uint32_t prom_bytes;            /* the boot PROM's size */
    uint8_t idprom_type;            /* the ID PROM's machine type byte */
} sun4c_model_info_t;

const sun4c_model_info_t *sun4c_model_info(sun4c_model_t model);

/* A boot PROM image recognised: a dump in the table of known ones (by CRC-32) */
typedef struct {
    sun4c_model_t model;
    const char *version;            /* "2.9" */
    uint32_t crc32;
} sun4c_prom_t;

/* The known dump this image is (NULL: none) */
const sun4c_prom_t *sun4c_prom_identify(const uint8_t *image, size_t size);

/* Whether an image could be a boot PROM for the model at all: its size,
 * and SPARC code at its start (a dump not in the table is still tried)
 */
bool sun4c_prom_plausible(sun4c_model_t model, const uint8_t *image, size_t size);

uint32_t sun4c_crc32(const uint8_t *data, size_t size);
