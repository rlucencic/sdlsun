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
#include <pthread.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "emu/console.h"
#include "emu/emu.h"
#include "emu/log.h"
#include "settings.h"
#include "sun4c.h"
#include "term.h"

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

/* ---- The NVRAM: <data>/sun/<model>-nvram.bin, a new one (with an ID
 * PROM: a random Ethernet address and serial number) when there's none ---- */

static uint8_t s_nvram[2048];
static char s_nvram_path[1024];

static void nvram_load(void)
{
    snprintf(s_nvram_path, sizeof(s_nvram_path), "%s/sun/ss1-nvram.bin", emu_data_dir());
    FILE *f = fopen(s_nvram_path, "rb");
    if (f && fread(s_nvram, 1, sizeof(s_nvram), f) == sizeof(s_nvram)) {
        fclose(f);
        return;
    }
    if (f) {
        fclose(f);
    }
    uint8_t r[6] = { 0 };
    FILE *u = fopen("/dev/urandom", "rb");
    if (!u || fread(r, 1, sizeof(r), u) != sizeof(r)) {
        uint32_t t = (uint32_t)time(NULL);
        memcpy(r, &t, 4);
    }
    if (u) {
        fclose(u);
    }
    const uint8_t ether[6] = { 0x08, 0x00, 0x20, r[0], r[1], r[2] };
    sun4c_nvram_new(s_nvram, settings.model, ether, (uint32_t)time(NULL), (uint32_t)(r[3] << 16 | r[4] << 8 | r[5]));
    EMU_LOGI(TAG, "a new NVRAM: Ethernet 08:00:20:%02x:%02x:%02x, host ID %02x%02x%02x%02x", r[0], r[1], r[2],
             sun4c_model_info(settings.model)->idprom_type, r[3], r[4], r[5]);
}

static void nvram_save(void)
{
    if (!s_running || !s_mach->nvram.dirty || !s_nvram_path[0]) {
        return;
    }
    s_mach->nvram.dirty = false;
    FILE *f = fopen(s_nvram_path, "wb");
    if (!f || fwrite(s_nvram, 1, sizeof(s_nvram), f) != sizeof(s_nvram)) {
        EMU_LOGW(TAG, "can't write %s", s_nvram_path);
    }
    if (f) {
        fclose(f);
    }
}

static int64_t host_time(void *ctx)
{
    (void)ctx;
    return (int64_t)time(NULL);
}

/* ---- ttya: its output a line at a time to the log and kept for the
 * console's `Y`; typing (the console's T) into its receiver ---- */

static char s_tty_line[256];
static int s_tty_len;
static char s_tty_ring[8192];
static unsigned s_tty_pos;
static pthread_mutex_t s_type_mutex = PTHREAD_MUTEX_INITIALIZER;
static char s_type_buf[4096];
static unsigned s_type_head, s_type_tail;

/* The terminal on ttya, drawn in the window: grey on black (esp32sun's
 * components/term; no framebuffer yet)
 */
static term_t s_term;

static void serial_tx(void *ctx, int line, uint8_t byte)
{
    (void)ctx;
    if (line != SUN4C_TTYA) {
        return;
    }
    term_put(&s_term, byte);
    s_tty_ring[s_tty_pos++ % sizeof(s_tty_ring)] = (char)byte;
    if (byte == '\n' || s_tty_len == (int)sizeof(s_tty_line) - 1) {
        s_tty_line[s_tty_len] = 0;
        EMU_LOGI("ttya", "%s", s_tty_line);
        s_tty_len = 0;
    } else if (byte >= 0x20 && byte < 0x7F) {
        s_tty_line[s_tty_len++] = (char)byte;
    }
}

static void type_bytes(const uint8_t *bytes, int n)
{
    pthread_mutex_lock(&s_type_mutex);
    for (int i = 0; i < n && s_type_head - s_type_tail < sizeof(s_type_buf); i++) {
        s_type_buf[s_type_head++ % sizeof(s_type_buf)] = (char)bytes[i];
    }
    pthread_mutex_unlock(&s_type_mutex);
}

static void type_text(const char *text)
{
    for (; *text; text++) {
        uint8_t c = *text == '\n' ? '\r' : (uint8_t)*text;
        type_bytes(&c, 1);
    }
}

/* The typed characters into ttya's receiver (it takes them at its rate) */
static int s_break;                     /* the console's B, Pause: 2 asked, 1 held for a frame */

static void type_drain(void)
{
    pthread_mutex_lock(&s_type_mutex);
    if (s_break) {                      /* a break on ttya: held one frame (~15 ms), the PROM's abort */
        sun4c_serial_break(s_mach, SUN4C_TTYA, s_break == 2);
        s_break--;
    }
    while (s_type_tail != s_type_head &&
           sun4c_serial_input(s_mach, SUN4C_TTYA, (uint8_t)s_type_buf[s_type_tail % sizeof(s_type_buf)])) {
        s_type_tail++;
    }
    pthread_mutex_unlock(&s_type_mutex);
}

static bool typing(void)
{
    pthread_mutex_lock(&s_type_mutex);
    bool busy = s_type_head != s_type_tail;
    pthread_mutex_unlock(&s_type_mutex);
    if (!busy && s_running) {
        const z8530_channel_t *c = &s_mach->scc[1].ch[Z8530_A];
        busy = c->rx_head != c->rx_tail || c->rx_n > 0;
    }
    return busy;
}

/*   B          a break on ttya: the console's abort (Stop-A), to the PROM's monitor
 *   T <text>   typed into ttya (\n Return)
 *   Y          what ttya printed last (up to 8 KB)
 */
static bool console_command(const char *line)
{
    if (!strcmp(line, "B")) {
        pthread_mutex_lock(&s_type_mutex);
        s_break = 2;
        pthread_mutex_unlock(&s_type_mutex);
        return true;
    }
    if (line[0] == 'T') {
        static char text[512];
        const char *p = line + 1;
        while (*p == ' ') {
            p++;
        }
        int n = 0;
        for (; *p && n < (int)sizeof(text) - 1; p++) {
            if (p[0] == '\\' && p[1] == 'n') {
                text[n++] = '\n';
                p++;
            } else {
                text[n++] = *p;
            }
        }
        text[n] = 0;
        type_text(text);
        return true;
    }
    if (!strcmp(line, "Y")) {
        unsigned n = s_tty_pos < sizeof(s_tty_ring) ? s_tty_pos : (unsigned)sizeof(s_tty_ring);
        for (unsigned i = s_tty_pos - n; i != s_tty_pos; i++) {
            emu_console_printf("%c", s_tty_ring[i % sizeof(s_tty_ring)]);
        }
        emu_console_printf("\n");
        return true;
    }
    return false;
}

static void every_second(void)
{
    nvram_save();
}

static void shutdown_(void)
{
    nvram_save();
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
    nvram_load();
    static uint8_t cache_ram[SUN4C_CACHE_RAM_BYTES];
    sun4c_config_t cfg = { .model = settings.model, .prom = s_prom, .cache_ram = cache_ram, .log = machine_log,
                           .serial_tx = serial_tx, .nvram = s_nvram, .time_now = host_time };
    if (!sun4c_memory_sets(settings.ram_mb, cfg.set_mb)) {
        emu_set_message("No such memory on this model.");
        return false;
    }
    memset(s_ram, 0, SUN4C_RAM_BYTES);
    for (int i = 0; i < 4; i++) {
        cfg.set_ram[i] = s_ram + ((size_t)i << 24);
    }
    term_init(&s_term, 1152, 900, 0xC618, 0x0000);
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
    type_drain();
    sun4c_run(s_mach, sparc_clk(&s_mach->cpu) + clocks);
}

static bool halted(void)
{
    return false;
}

/* The picture: the SPARCstation 1's usual screen, 1152 x 900: the terminal
 * on ttya (no framebuffer yet), its 80 x 34 cells where the Sun console's
 * text would be
 */
static void screen_mode(emu_screen_t *mode)
{
    mode->width = 1152;
    mode->height = 900;
    mode->hz = 66;
}

static uint32_t screen_signature(void)
{
    return term_signature(&s_term);
}

static void render_line(int y, uint16_t *dst)
{
    term_render_line(&s_term, y, dst);
}

/* The keyboard: keys as the terminal on ttya sends them (a US layout);
 * Pause/Break a break on the line (the PROM's abort, as Stop-A)
 */
static uint8_t s_mods;

static void hid_key(uint8_t usage, bool pressed)
{
    if (usage >= 0xE0 && usage <= 0xE7) {
        s_mods = (uint8_t)(pressed ? s_mods | (1u << (usage - 0xE0)) : s_mods & ~(1u << (usage - 0xE0)));
        return;
    }
    if (usage == 0x48) {
        if (pressed) {
            pthread_mutex_lock(&s_type_mutex);
            s_break = 2;
            pthread_mutex_unlock(&s_type_mutex);
        }
        return;
    }
    uint8_t out[4];
    int n = pressed ? term_key(usage, (s_mods & 0x22) != 0, (s_mods & 0x11) != 0, out) : 0;
    if (n) {
        type_bytes(out, n);
    }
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
    .console_command = console_command,
    .typing = typing,
    .every_second = every_second,
    .shutdown = shutdown_,
};

int main(int argc, char **argv)
{
    return emu_main(&machine, argc, argv);
}
