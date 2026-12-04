/*
 * Sun SPARCstation 1 emulator with SDL 3 (sdlsun).
 *
 * The desktop's side (window, sound, keyboard, setup screen, web page,
 * console, settings, the data folder) is the shared runtime in ../sdlemu;
 * the machine is components/sun4c (the workstation) and components/sparc
 * (the CPU), platform independent. This file plugs the machine into the
 * runtime, as the other sdl* projects' main.c files do theirs: memory,
 * settings, the boot PROM, status.
 *
 * Phase 3 of TODO.md: the machine runs its boot PROM (memory, the MMU,
 * the counters, the interrupts); the serial ports, the clock and NVRAM,
 * the disks and the framebuffer come with phases 4-6 (until then the PROM
 * meets absent devices: the log says which).
 */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "emu/emu.h"
#include "emu/log.h"
#include "settings.h"
#include "sun4c.h"

static const char *TAG = "main";

/* ---- Memory: the most a model takes, reserved once ---- */

#define RESERVE_MB  64

static uint8_t *s_ram;
static sun4c_t *s_mach;
static bool s_running;
static uint32_t s_frame_rem;
static uint8_t s_prom[512 * 1024];
static size_t s_prom_size;
static char s_prom_file[256];
static const sun4c_prom_t *s_prom_known;

static void reserve_memory(void)
{
    settings_load();
    void *p = NULL;
    if (posix_memalign(&p, 4096, (size_t)RESERVE_MB << 20) == 0) {
        s_ram = p;
    }
    s_mach = calloc(1, sizeof(*s_mach));
    EMU_LOGI(TAG, "RAM %u MB %s", (unsigned)RESERVE_MB, s_ram ? "ok" : "MISSING");
}

static void storage(bool sd_card)
{
    (void)sd_card;
}

/* ---- The boot PROM: from the machine's roms/ folder ----
 *
 * By name first (the archive's SS1V29.ROM, MAME's ss1v29.bin), else any
 * file there of the PROM's size with SPARC code at its start; a dump in
 * sun4c.c's table says its version.
 */
static const char *const s_prom_names[] = { "ss1v29.rom", "ss1v29.bin", "ss1.rom", NULL };

static bool load_prom(sun4c_model_t model)
{
    const sun4c_model_info_t *m = sun4c_model_info(model);
    s_prom_size = 0;
    s_prom_known = NULL;
    s_prom_file[0] = 0;
    for (int i = 0; s_prom_names[i]; i++) {
        long n = emu_rom_read(s_prom_names[i], s_prom, sizeof(s_prom));
        if (n > 0 && sun4c_prom_plausible(model, s_prom, (size_t)n)) {
            /* (the name as found: given, or in capitals as from a FAT card) */
            char path[1024];
            struct stat st;
            s_prom_size = (size_t)n;
            snprintf(s_prom_file, sizeof(s_prom_file), "%s", s_prom_names[i]);
            snprintf(path, sizeof(path), "%s/%s", emu_rom_dir(), s_prom_file);
            if (stat(path, &st) != 0) {
                for (char *c = s_prom_file; *c; c++) {
                    *c = (char)toupper((unsigned char)*c);
                }
            }
            break;
        }
    }
    DIR *d = s_prom_size ? NULL : opendir(emu_rom_dir());
    struct dirent *e;
    while (d && (e = readdir(d)) != NULL) {
        char path[1024];
        struct stat st;
        snprintf(path, sizeof(path), "%s/%s", emu_rom_dir(), e->d_name);
        if (e->d_name[0] == '.' || stat(path, &st) != 0 || !S_ISREG(st.st_mode) ||
            (uint64_t)st.st_size != m->prom_bytes) {
            continue;
        }
        long n = emu_rom_read(e->d_name, s_prom, sizeof(s_prom));
        if (n > 0 && sun4c_prom_plausible(model, s_prom, (size_t)n)) {
            s_prom_size = (size_t)n;
            snprintf(s_prom_file, sizeof(s_prom_file), "%s", e->d_name);
            break;
        }
    }
    if (d) {
        closedir(d);
    }
    if (s_prom_size) {
        s_prom_known = sun4c_prom_identify(s_prom, s_prom_size);
        EMU_LOGI(TAG, "boot PROM %s: %u KB, %s", s_prom_file, (unsigned)(s_prom_size >> 10),
                 s_prom_known ? s_prom_known->version : "a dump not known");
    }
    return s_prom_size != 0;
}

/* ---- The machine ---- */

static void machine_log(void *ctx, const char *text)
{
    (void)ctx;
    EMU_LOGI("sun4c", "%s", text);
}

static bool start(void)
{
    const sun4c_model_info_t *m = sun4c_model_info(settings.model);
    static char msg[512];
    if (!s_ram || !s_mach) {
        emu_set_message("Not enough memory for the workstation.");
        return false;
    }
    if (!load_prom(settings.model)) {
        snprintf(msg, sizeof(msg), "No %s boot PROM (%u KB) in %s: see the README for where to find one.",
                 m->name, (unsigned)(m->prom_bytes >> 10), emu_rom_dir());
        emu_set_message(msg);
        return false;
    }
    sun4c_config_t cfg = { .model = settings.model, .ram = s_ram, .prom = s_prom, .log = machine_log };
    if (!sun4c_memory_sets(settings.ram_mb, cfg.set_mb)) {
        emu_set_message("No such memory on this model.");
        return false;
    }
    memset(s_ram, 0, SUN4C_RAM_BYTES);
    sun4c_init(s_mach, &cfg);
    s_frame_rem = 0;
    s_running = true;
    EMU_LOGI(TAG, "%s, %u MB, boot PROM %s", m->name, (unsigned)settings.ram_mb,
             s_prom_known ? s_prom_known->version : "not a known dump");
    return true;
}

static void reset(void)
{
    if (s_running) {
        sun4c_reset(s_mach, SUN4C_RESET_SOFTWARE);
    }
}

/* A frame of the 66 Hz screen: the CPU's clocks in it */
static void run_frame(void)
{
    if (!s_running) {
        return;
    }
    uint32_t hz = s_mach->info->cpu_hz;
    uint64_t clocks = (hz + s_frame_rem) / 66;
    s_frame_rem = (hz + s_frame_rem) % 66;
    sun4c_run(s_mach, s_mach->cpu.clk + clocks);
}

static bool halted(void)
{
    return false;
}

/* The picture: the SPARCstation 1's usual screen, 1152 x 900 (nothing on
 * it yet: no framebuffer emulated)
 */
static void screen_mode(emu_screen_t *mode)
{
    mode->width = 1152;
    mode->height = 900;
    mode->hz = 66;
}

static uint32_t screen_signature(void)
{
    return 0;
}

static void render_line(int y, uint16_t *dst)
{
    (void)y;
    memset(dst, 0, 1152 * sizeof(uint16_t));
}

static void hid_key(uint8_t usage, bool pressed)
{
    (void)usage;
    (void)pressed;
}

/* ---- The data folder: sun/, its roms/ the boot PROM's (no drives yet:
 * the SCSI disks are phase 5) ---- */

static const char *const extensions[] = { ".img", ".iso", NULL };

static const disks_config_t disks = {
    .folder = "sun",
    .extensions = extensions,
    .description = "Disk images (.IMG, .ISO)",
    .title = "Disks",
    .button = "Disks",
    .nvs_namespace = "sundisks",
    .drives = 0,
};

/* ---- Setup screen choices ----
 *
 * Model: the SPARCstation 1 (more sun4c machines later); Memory: the
 * model's.
 */
enum { CHOICE_MODEL, CHOICE_MEMORY, CHOICES };

static const char *const model_names[] = { "SPARCstation 1", "" };
static const char *const default_names[] = { "-", "" };

static int model_get(void)
{
    return settings.model;
}

static void model_set(int i)
{
    if (i >= 0 && i < SUN4C_MODELS && i != settings.model) {
        settings_defaults(i);
        settings_save();
    }
}

static int memory_get(void)
{
    int n;
    const memory_t *m = settings_memories(settings.model, &n);
    for (int i = 0; i < n; i++) {
        if (m[i].mb == settings.ram_mb) {
            return i;
        }
    }
    return n - 1;
}

static void memory_set(int i)
{
    int n;
    const memory_t *m = settings_memories(settings.model, &n);
    if (i >= 0 && i < n) {
        settings.ram_mb = m[i].mb;
        settings_save();
    }
}

static const char *s_memory_names[8];

static const char *const *choice_names(int i)
{
    if (i == CHOICE_MEMORY) {
        int n;
        const memory_t *m = settings_memories(settings.model, &n);
        for (int k = 0; k < n && k < 7; k++) {
            s_memory_names[k] = m[k].name;
        }
        s_memory_names[n < 7 ? n : 7] = "";
        return s_memory_names;
    }
    return NULL;
}

static const emu_choice_t choices[CHOICES] = {
    { "Model", model_names, model_get, model_set, false },
    { "Memory", default_names, memory_get, memory_set, false },
};

/* ---- Status ---- */

static void status(emu_json_t *j, int section)
{
    if (section != EMU_STATUS_ROWS) {
        return;
    }
    const sun4c_model_info_t *m = sun4c_model_info(settings.model);
    char text[320];
    snprintf(text, sizeof(text), "%s (%s, sun4c): a %s, %u MB <span class=\"dim\">(no serial ports, disks or "
             "framebuffer yet: TODO.md)</span>", m->name, m->sun_name, m->cpu, (unsigned)settings.ram_mb);
    emu_json_row(j, "System", text);
    if (s_running) {
        const sparc_t *c = &s_mach->cpu;
        snprintf(text, sizeof(text), "PC %08X, PSR %08X, %s; %llu instructions, %llu resets",
                 (unsigned)c->pc, (unsigned)sparc_get_psr(c), (s_mach->sysen & 0x80) ? "MMU on" : "boot state",
                 (unsigned long long)c->insns, (unsigned long long)s_mach->resets);
        emu_json_row(j, "CPU", text);
    }
    if (s_prom_size) {
        snprintf(text, sizeof(text), "%s, %u KB: %s", s_prom_file, (unsigned)(s_prom_size >> 10),
                 s_prom_known ? s_prom_known->version : "a dump not in the table");
    } else {
        snprintf(text, sizeof(text), "None found in the machine's roms/ folder");
    }
    emu_json_row(j, "Boot PROM", text);
}

static void console_info(char *buf, size_t len)
{
    snprintf(buf, len, "%s, %u MB, boot PROM %s, PC %08X", sun4c_model_info(settings.model)->name,
             (unsigned)settings.ram_mb, s_prom_size ? (s_prom_known ? s_prom_known->version : "unknown") : "none",
             s_running ? (unsigned)s_mach->cpu.pc : 0);
}

static const emu_machine_t machine = {
    .name = "Sun SPARCstation 1",
    .short_name = "Sun",
    .view_width = 768,          /* 1152 x 900: its shape at 600 lines */
    .scale = EMU_SCALE_SMOOTH,
    .reserve_memory = reserve_memory,
    .storage = storage,
    .start = start,
    .reset = reset,
    .run_frame = run_frame,
    .halted = halted,
    .screen_mode = screen_mode,
    .screen_signature = screen_signature,
    .render_line = render_line,
    .hid_key = hid_key,
    .choices = choices,
    .choice_count = CHOICES,
    .choice_names = choice_names,
    .disks = &disks,
    .status = status,
    .console_info = console_info,
};

int main(int argc, char **argv)
{
    return emu_main(&machine, argc, argv);
}
