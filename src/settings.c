#include <string.h>
#include "emu/log.h"
#include "emu/nvs.h"
#include "settings.h"
#include "sun4c.h"

#define NAMESPACE   "sun"

static const char *TAG = "settings";

settings_t settings;

/* The SPARCstation 1's memory: up to four sets of 4 SIMMs, each 4 MB (1 MB
 * SIMMs) or 16 MB (4 MB SIMMs): 4 to 64 MB (docs/hardware.md). As shipped
 * and as commonly filled: two or four sets of 1 MB SIMMs, two or four of 4 MB
 */
static const memory_t s_mem_ss1[] = {
    { 8, "8 MB" },
    { 16, "16 MB" },
    { 32, "32 MB" },
    { 64, "64 MB" },
};

static const memory_t s_mem_ss20[] = {
    { 32, "32 MB" },
    { 64, "64 MB" },
    { 128, "128 MB" },
};

const memory_t *settings_memories(int model, int *count)
{
    if (model == SUN_MODEL_SS20) {
        *count = (int)(sizeof(s_mem_ss20) / sizeof(s_mem_ss20[0]));
        return s_mem_ss20;
    }
    *count = (int)(sizeof(s_mem_ss1) / sizeof(s_mem_ss1[0]));
    return s_mem_ss1;
}

void settings_defaults(int model)
{
    settings.model = (uint8_t)(model < SUN_MODELS ? model : SUN4C_SS1);
    settings.ram_mb = (settings.model == SUN_MODEL_SS20) ? 64 : 16;
    settings.fb = (settings.model == SUN_MODEL_SS20) ? SBUSFB_CGTHREE : SBUSFB_BWTWO;
    settings.net = 1;
}

/* Settings that don't make a machine go back to its defaults */
static void validate(void)
{
    if (settings.model >= SUN_MODELS) {
        settings_defaults(SUN4C_SS1);
        return;
    }
    int n;
    const memory_t *m = settings_memories(settings.model, &n);
    bool ok = false;
    for (int i = 0; i < n; i++) {
        ok |= m[i].mb == settings.ram_mb;
    }
    if (!ok) {
        settings.ram_mb = m[n - 1].mb;
    }
    if (settings.fb > SBUSFB_CGTHREE) {
        settings.fb = SBUSFB_BWTWO;
    }
    if (settings.net > 1) {
        settings.net = 1;
    }
}

void settings_load(void)
{
    settings_defaults(SUN4C_SS1);
    nvs_handle_t h;
    if (nvs_open(NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    nvs_get_u8(h, "model", &settings.model);
    nvs_get_u16(h, "ram_mb", &settings.ram_mb);
    nvs_get_u8(h, "fb", &settings.fb);
    nvs_get_u8(h, "net", &settings.net);
    nvs_close(h);
    settings_t before = settings;
    validate();
    if (memcmp(&before, &settings, sizeof(settings))) {
        EMU_LOGW(TAG, "settings didn't make a machine: back to its defaults");
    }
}

void settings_save(void)
{
    validate();
    nvs_handle_t h;
    if (nvs_open(NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        EMU_LOGW(TAG, "can't open the settings");
        return;
    }
    nvs_set_u8(h, "model", settings.model);
    nvs_set_u16(h, "ram_mb", settings.ram_mb);
    nvs_set_u8(h, "fb", settings.fb);
    nvs_set_u8(h, "net", settings.net);
    nvs_commit(h);
    nvs_close(h);
}
