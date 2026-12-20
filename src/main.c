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
 * esp32sun's TODO.md says where it stands: a bwtwo in SBus slot 3 (the
 * setup screen's Framebuffer row) with the Type 4 keyboard and the mouse,
 * the window showing it once its video is on, a terminal on ttya before or
 * without it, the keyboard typing into whichever it shows; the drives (the
 * data folder's sun/): SCSI disks at targets 3 (sd0) and 1 (sd1), the
 * CD-ROM at 6, the floppy, images read and written in place.
 */
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include "emu/thread.h"
#include <unistd.h>
#include <time.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "emu/console.h"
#include "emu/disks.h"
#include "emu/emu.h"
#include "emu/json.h"
#include "emu/log.h"
#include "diskcache.h"
#include "diskspace.h"
#include "sunos.h"
#include "settings.h"
#include "sun4c.h"
#include "sun4m.h"
#include "term.h"
#include "am7990.h"
#include "usernet.h"
#include "emudbg.h"
#include "sparc_dbg.h"

static const char *TAG = "main";

/* ---- Memory: the most a model takes, reserved once ---- */

#define RESERVE_MB  128

static uint8_t *s_ram;
static uint8_t s_fb_ram[SBUSFB_RAM_BYTES(SBUSFB_CG3_VRAM, 1)];   /* the framebuffer's memory, keys, palette */
static sun4c_t *s_mach;
static sun4m_t *s_mach4m;
static bool s_is_sun4m;
static bool s_running;
static uint32_t s_frame_rem;
static uint8_t s_prom[512 * 1024];
static size_t s_prom_size;
static char s_prom_file[256];
static const sun4c_prom_t *s_prom_known;

static const char *model_display_name(int model)
{
    return model == SUN_MODEL_SS20 ? "SPARCstation 20" : sun4c_model_info(model)->name;
}

static uint32_t model_prom_bytes(int model)
{
    return model == SUN_MODEL_SS20 ? SUN4M_PROM_BYTES : sun4c_model_info(model)->prom_bytes;
}

static void drives_reserve(void);

static void reserve_memory(void)
{
    settings_load();
    drives_reserve();
    s_ram = SDL_aligned_alloc(4096, (size_t)RESERVE_MB << 20);     /* (never freed) */
    s_mach = calloc(1, sizeof(*s_mach));
    s_mach4m = calloc(1, sizeof(*s_mach4m));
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
static const char *const s_prom_names[] = { "ss1v29.rom", "ss1v29.bin", "ss1.rom", "ss20-225.rom", "ss20.rom", NULL };

static bool prom_plausible_for(int model, const uint8_t *img, size_t n)
{
    return model == SUN_MODEL_SS20 ? sun4m_prom_plausible(img, n) : sun4c_prom_plausible(model, img, n);
}

static bool load_prom(int model)
{
    uint32_t want_bytes = model_prom_bytes(model);
    s_prom_size = 0;
    s_prom_known = NULL;
    s_prom_file[0] = 0;
    for (int i = 0; s_prom_names[i]; i++) {
        long n = emu_rom_read(s_prom_names[i], s_prom, sizeof(s_prom));
        if (n > 0 && prom_plausible_for(model, s_prom, (size_t)n)) {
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
            (uint64_t)st.st_size != want_bytes) {
            continue;
        }
        long n = emu_rom_read(e->d_name, s_prom, sizeof(s_prom));
        if (n > 0 && prom_plausible_for(model, s_prom, (size_t)n)) {
            s_prom_size = (size_t)n;
            snprintf(s_prom_file, sizeof(s_prom_file), "%s", e->d_name);
            break;
        }
    }
    if (d) {
        closedir(d);
    }
    if (s_prom_size) {
        s_prom_known = model == SUN_MODEL_SS20 ? NULL : sun4c_prom_identify(s_prom, s_prom_size);
        EMU_LOGI(TAG, "boot PROM %s: %u KB, %s", s_prom_file, (unsigned)(s_prom_size >> 10),
                 s_prom_known ? s_prom_known->version : (model == SUN_MODEL_SS20 ? "2.25" : "a dump not known"));
    }
    return s_prom_size != 0;
}

/* ---- The NVRAM: <data>/sun/<model>-nvram.bin, a new one (with an ID
 * PROM: a random Ethernet address and serial number) when there's none ---- */

static uint8_t s_nvram[SUN4M_NVRAM_BYTES];
static size_t s_nvram_len;
static char s_nvram_path[1024];

static void nvram_load(void)
{
    const char *prefix = settings.model == SUN_MODEL_SS20 ? "ss20" :
                         (settings.model == SUN4C_SS2 ? "ss2" : "ss1");
    s_nvram_len = settings.model == SUN_MODEL_SS20 ? SUN4M_NVRAM_BYTES : 2048u;
    snprintf(s_nvram_path, sizeof(s_nvram_path), "%s/sun/%s-nvram.bin", emu_data_dir(), prefix);
    FILE *f = fopen(s_nvram_path, "rb");
    if (f && fread(s_nvram, 1, s_nvram_len, f) == s_nvram_len) {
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
    uint32_t serial = (uint32_t)(r[3] << 16 | r[4] << 8 | r[5]);
    if (settings.model == SUN_MODEL_SS20) {
        sun4m_nvram_new(s_nvram, ether, (uint32_t)time(NULL), serial);
    } else {
        sun4c_nvram_new(s_nvram, settings.model, ether, (uint32_t)time(NULL), serial);
    }
    uint8_t idtype = settings.model == SUN_MODEL_SS20 ? SUN4M_IDPROM_SS20 : sun4c_model_info(settings.model)->idprom_type;
    EMU_LOGI(TAG, "a new NVRAM: Ethernet 08:00:20:%02x:%02x:%02x, host ID %02x%02x%02x%02x", r[0], r[1], r[2],
             idtype, r[3], r[4], r[5]);
}

static void nvram_save(void)
{
    if (!s_running || !s_nvram_path[0]) {
        return;
    }
    if (s_is_sun4m) {
        if (!s_mach4m->nvram_dirty) {
            return;
        }
        s_mach4m->nvram_dirty = false;
    } else {
        if (!s_mach->nvram.dirty) {
            return;
        }
        s_mach->nvram.dirty = false;
    }
    FILE *f = fopen(s_nvram_path, "wb");
    if (!f || fwrite(s_nvram, 1, s_nvram_len, f) != s_nvram_len) {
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
static emu_mutex_t s_type_mutex = EMU_MUTEX_INIT;
static char s_type_buf[4096];
static unsigned s_type_head, s_type_tail;

/* The terminal on ttya, drawn in the window until the framebuffer's video
 * comes on (or without one): grey on black (esp32emu's components/term)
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
    emu_mutex_lock(&s_type_mutex);
    for (int i = 0; i < n && s_type_head - s_type_tail < sizeof(s_type_buf); i++) {
        s_type_buf[s_type_head++ % sizeof(s_type_buf)] = (char)bytes[i];
    }
    emu_mutex_unlock(&s_type_mutex);
}

static int s_break;                     /* the console's B, Pause: 2 asked, 1 held for a frame */

/* ---- The keyboard and the mouse. With a framebuffer the Type 4 keyboard
 * and the mouse are plugged in, and what's typed goes where the screen
 * shows: the Type 4 once the framebuffer's video is on (the PROM's console
 * there, then SunOS's), the terminal on ttya before (the PROM's
 * diagnostics) or without a framebuffer. Pause is the abort either way:
 * Stop-A on the Type 4, a break on ttya. Keys and the mouse reach the
 * machine between frames (type_drain()), the keys as the keyboard's line
 * takes them (1200 baud) ---- */

static volatile bool s_show_fb;         /* the framebuffer's video came on since power-on */

typedef struct {
    uint8_t key;
    bool down;
} key_event_t;

#define KEYQ    512
static key_event_t s_keyq[KEYQ];
static unsigned s_keyq_head, s_keyq_tail;
static int s_mouse_dx, s_mouse_dy;
static uint8_t s_mouse_buttons;
static bool s_mouse_moved;

/* (with s_type_mutex held) */
static void key_queue(int key, bool down)
{
    if (key && s_keyq_head - s_keyq_tail < KEYQ) {
        s_keyq[s_keyq_head++ % KEYQ] = (key_event_t){ (uint8_t)key, down };
    }
}

static void stop_a(void)
{
    key_queue(SUNKBD_L1, true);
    key_queue(SUNKBD_A, true);
    key_queue(SUNKBD_A, false);
    key_queue(SUNKBD_L1, false);
}

/* The console's B, Pause: the abort where the keyboard types */
static void abort_key(void)
{
    emu_mutex_lock(&s_type_mutex);
    if (s_show_fb) {
        stop_a();
    } else {
        s_break = 2;
    }
    emu_mutex_unlock(&s_type_mutex);
}

/* The console's T: on the Type 4 (a US layout) or into ttya */
static void type_text(const char *text)
{
    if (!s_show_fb) {
        for (; *text; text++) {
            uint8_t c = *text == '\n' ? '\r' : (uint8_t)*text;
            type_bytes(&c, 1);
        }
        return;
    }
    emu_mutex_lock(&s_type_mutex);
    for (; *text; text++) {
        bool shift;
        int key = sunkbd_from_ascii(*text, &shift);
        if (key && shift) {
            key_queue(SUNKBD_SHIFT_L, true);
        }
        key_queue(key, true);
        key_queue(key, false);
        if (key && shift) {
            key_queue(SUNKBD_SHIFT_L, false);
        }
    }
    emu_mutex_unlock(&s_type_mutex);
}

/* The keyboard (the host's): on the Type 4 by position, or
 * as the terminal on ttya sends keys (term_key(): a US layout)
 */
static uint8_t s_mods;

static void hid_key(uint8_t usage, bool pressed)
{
    if (usage == 0x48) {
        if (pressed) {
            abort_key();
        }
        return;
    }
    if (s_show_fb) {
        emu_mutex_lock(&s_type_mutex);
        key_queue(sunkbd_from_hid(usage), pressed);
        emu_mutex_unlock(&s_type_mutex);
        return;
    }
    if (usage >= 0xE0 && usage <= 0xE7) {
        s_mods = (uint8_t)(pressed ? s_mods | (1u << (usage - 0xE0)) : s_mods & ~(1u << (usage - 0xE0)));
        return;
    }
    uint8_t out[4];
    int n = pressed ? term_key(usage, (s_mods & 0x22) != 0, (s_mods & 0x11) != 0, out) : 0;
    if (n) {
        type_bytes(out, n);
    }
}

/* The host's mouse (grabbed by a click in the window): the Sun mouse's
 * counts a pixel each
 */
static void hid_mouse(int dx, int dy, uint8_t buttons)
{
    emu_mutex_lock(&s_type_mutex);
    s_mouse_dx += dx;
    s_mouse_dy += dy;
    s_mouse_buttons = buttons;
    s_mouse_moved = true;
    emu_mutex_unlock(&s_type_mutex);
}

static void type_drain(void)
{
    emu_mutex_lock(&s_type_mutex);
    if (s_break) {                      /* a break on ttya: held one frame (~15 ms), the PROM's abort */
        if (s_is_sun4m) {
            sun4m_serial_break(s_mach4m, SUN4M_TTYA, s_break == 2);
        } else {
            sun4c_serial_break(s_mach, SUN4C_TTYA, s_break == 2);
        }
        s_break--;
    }
    while (s_type_tail != s_type_head &&
           (s_is_sun4m
                ? sun4m_serial_input(s_mach4m, SUN4M_TTYA, (uint8_t)s_type_buf[s_type_tail % sizeof(s_type_buf)])
                : sun4c_serial_input(s_mach, SUN4C_TTYA, (uint8_t)s_type_buf[s_type_tail % sizeof(s_type_buf)]))) {
        s_type_tail++;
    }
    const z8530_channel_t *kc = s_is_sun4m ? &s_mach4m->scc[0].ch[Z8530_A] : &s_mach->scc[0].ch[Z8530_A];
    while (s_keyq_tail != s_keyq_head && kc->rx_head - kc->rx_tail < 32) {
        key_event_t e = s_keyq[s_keyq_tail++ % KEYQ];
        if (s_is_sun4m) {
            sun4m_key(s_mach4m, e.key, e.down);
        } else {
            sun4c_key(s_mach, e.key, e.down);
        }
    }
    if (s_mouse_moved) {
        if (s_is_sun4m) {
            sun4m_mouse(s_mach4m, s_mouse_dx, s_mouse_dy, s_mouse_buttons);
        } else {
            sun4c_mouse(s_mach, s_mouse_dx, s_mouse_dy, s_mouse_buttons);
        }
        s_mouse_dx = s_mouse_dy = 0;
        s_mouse_moved = false;
    }
    emu_mutex_unlock(&s_type_mutex);
}

static bool typing(void)
{
    emu_mutex_lock(&s_type_mutex);
    bool busy = s_type_head != s_type_tail || s_keyq_head != s_keyq_tail;
    emu_mutex_unlock(&s_type_mutex);
    if (!busy && s_running) {
        const z8530_channel_t *c = s_is_sun4m ? &s_mach4m->scc[1].ch[Z8530_A] : &s_mach->scc[1].ch[Z8530_A];
        const z8530_channel_t *k = s_is_sun4m ? &s_mach4m->scc[0].ch[Z8530_A] : &s_mach->scc[0].ch[Z8530_A];
        busy = c->rx_head != c->rx_tail || c->rx_n > 0 || k->rx_head != k->rx_tail;
    }
    return busy;
}

/*   B          the abort, to the PROM's monitor: Stop-A on the Type 4, or a break on ttya
 *   T <text>   typed where the screen shows (\n Return): the Type 4, or ttya
 *   Y          what ttya printed last (up to 8 KB)
 */
static bool console_command(const char *line)
{
    if (!strcmp(line, "B")) {
        abort_key();
        return true;
    }
    if (line[0] == 'M' && (line[1] == ' ' || !line[1])) {
        int dx = 0, dy = 0, buttons = 0;
        if (sscanf(line + 1, "%d %d %d", &dx, &dy, &buttons) >= 2) {
            hid_mouse(dx, dy, (uint8_t)buttons);
            return true;
        }
    }
    if (line[0] == 'K' && line[1] == ' ') {
        unsigned usage, down;
        if (sscanf(line + 2, "%x %u", &usage, &down) == 2) {
            hid_key((uint8_t)usage, down != 0);
            return true;
        }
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

static void drives_flush(void);

static void shutdown_(void)
{
    emudbg_set_machine(NULL);
    nvram_save();
    drives_flush();
}

/* ---- The drives: SCSI disks at targets 3 (sd0) and 1 (sd1), the CD-ROM
 * at 6, the floppy; images in the data folder's sun/, read and written in
 * place through a 64 KB window each (esp32sun's diskcache.h, as on the
 * board), flushed every second and when the image goes ---- */

enum { DRIVE_SD0, DRIVE_SD1, DRIVE_CD, DRIVE_FD, DRIVES };
static const int s_target_id[3] = { 3, 1, 6 };

typedef struct {
    char path[1024];
    int fd;
    bool read_only;
    uint64_t bytes;
    diskcache_t cache;
    uint8_t *window;
    i82072_diskette_t diskette;
    uint32_t reads, writes;
    /* free space as its filesystems count it (UFS on a Sun label), for
     * status(): counted at insert and after its writes reach the image */
    bool space_ok;
    uint64_t space_free, space_size;
    uint32_t space_writes;
} drive_t;

static drive_t s_drive[DRIVES];
static scsi_target_t s_scsi[3];

static void drives_reserve(void)
{
    for (int d = 0; d < DRIVES; d++) {
        s_drive[d].fd = -1;
        if (d != DRIVE_FD) {
            s_drive[d].window = SDL_aligned_alloc(64, DISKCACHE_BYTES);  /* (never freed) */
        }
    }
    scsi_drive_t cd;
    sun4c_cdrom_drive(&cd);
    scsi_attach(&s_scsi[DRIVE_CD], &cd);        /* the CD-ROM drive, empty */
}

static bool image_read(void *ctx, uint64_t offset, void *buf, uint32_t bytes)
{
    const drive_t *d = ctx;
    return pread(d->fd, buf, bytes, (off_t)offset) == (ssize_t)bytes;
}

static bool image_write(void *ctx, uint64_t offset, const void *buf, uint32_t bytes)
{
    const drive_t *d = ctx;
    return pwrite(d->fd, buf, bytes, (off_t)offset) == (ssize_t)bytes;
}

static bool floppy_read(void *ctx, uint32_t offset, uint8_t *buf, uint32_t bytes)
{
    ((drive_t *)ctx)->reads++;
    return image_read(ctx, offset, buf, bytes);
}

static bool floppy_write(void *ctx, uint32_t offset, const uint8_t *buf, uint32_t bytes)
{
    ((drive_t *)ctx)->writes++;
    return image_write(ctx, offset, buf, bytes);
}

static bool diskette_size(uint64_t bytes)
{
    i82072_diskette_t g;
    return bytes < UINT32_MAX && i82072_diskette_geometry((uint32_t)bytes, &g);
}

/* The free space on the image (it must be up to date: the window flushed) */
static void drive_count_space(int drive)
{
    drive_t *d = &s_drive[drive];
    const diskspace_disk_t disk = { .read = image_read, .ctx = d, .size = d->bytes };
    diskspace_t sp;
    bool ok = false;
    if (d->fd >= 0 && drive != DRIVE_CD) {      /* (a CD: read only, nothing to count) */
        ok = diskspace_sun_disk(&disk, &sp) || (drive == DRIVE_FD && diskspace_ufs(&disk, 0, &sp));
    }
    d->space_free = ok ? sp.free : 0;
    d->space_size = ok ? sp.size : 0;
    d->space_ok = ok;
}

static bool s_kernel_tried;             /* SunOS's symbols looked for on the disks (sunos_poll()) */

static void drive_close(int drive)
{
    drive_t *d = &s_drive[drive];
    if (d->fd >= 0) {
        if (drive != DRIVE_FD) {
            diskcache_flush(&d->cache);
        }
        close(d->fd);
    }
    d->fd = -1;
    d->path[0] = 0;
    d->bytes = 0;
    d->space_ok = false;
    s_kernel_tried = false;
}

static void drive_eject(int drive)
{
    if (drive < 0 || drive >= DRIVES) {
        return;
    }
    if (drive == DRIVE_FD) {
        if (s_running && !s_is_sun4m) {
            sun4c_floppy_insert(s_mach, NULL);
        }
    } else if (drive == DRIVE_CD) {
        scsi_medium(&s_scsi[drive], NULL, 0, true);
    } else {
        scsi_init(&s_scsi[drive]);              /* the disk's gone from the bus */
    }
    drive_close(drive);
}

static bool drive_insert(int drive, const char *path)
{
    if (drive < 0 || drive >= DRIVES) {
        return false;
    }
    drive_eject(drive);
    drive_t *d = &s_drive[drive];
    bool ro = drive == DRIVE_CD;
    int fd = ro ? -1 : open(path, O_RDWR);
    if (fd < 0) {
        fd = open(path, O_RDONLY);
        ro = true;
    }
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0 || st.st_size < 512) {
        if (fd >= 0) {
            close(fd);
        }
        return false;
    }
    if ((drive == DRIVE_FD) != diskette_size((uint64_t)st.st_size)) {
        close(fd);                              /* (diskettes in the floppy drive, the rest on SCSI) */
        return false;
    }
    d->fd = fd;
    d->read_only = ro;
    d->bytes = (uint64_t)st.st_size;
    snprintf(d->path, sizeof(d->path), "%s", path);
    if (drive == DRIVE_FD) {
        i82072_diskette_geometry((uint32_t)d->bytes, &d->diskette);
        d->diskette.read = floppy_read;
        d->diskette.write = floppy_write;
        d->diskette.ctx = d;
        d->diskette.write_protected = ro;
        if (s_running && !s_is_sun4m) {
            sun4c_floppy_insert(s_mach, &d->diskette);
        }
        drive_count_space(drive);
        d->space_writes = d->writes;
        return true;
    }
    drive_count_space(drive);
    s_kernel_tried = false;
    const scsi_io_t raw = { .read = image_read, .write = image_write, .ctx = d };
    diskcache_init(&d->cache, &raw, d->window, d->bytes);
    const scsi_io_t io = diskcache_io(&d->cache);
    if (drive != DRIVE_CD) {
        scsi_drive_t disk;
        sun4c_disk_drive(d->bytes, &disk);
        scsi_attach(&s_scsi[drive], &disk);
    }
    scsi_medium(&s_scsi[drive], &io, d->bytes, ro);
    EMU_LOGI(TAG, "drive %d: %s, %llu bytes%s", drive, path, (unsigned long long)d->bytes, ro ? " (read only)" : "");
    return true;
}

static const char *drive_path(int drive)
{
    return drive >= 0 && drive < DRIVES && s_drive[drive].fd >= 0 ? s_drive[drive].path : NULL;
}

static bool drive_write_protected(int drive)
{
    return drive >= 0 && drive < DRIVES && s_drive[drive].read_only;
}

/* A blank disk: zeros (an unlabeled disk; format labels it), sparse */
static bool drive_create(const char *path, uint32_t bytes)
{
    if (bytes == 0 || (bytes & 511)) {
        return false;
    }
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return false;
    }
    bool ok = ftruncate(fd, (off_t)bytes) == 0;
    ok = close(fd) == 0 && ok;
    if (!ok) {
        remove(path);
    }
    return ok;
}

static bool has_extension(const char *name, const char *ext)
{
    size_t n = strlen(name), e = strlen(ext);
    return n > e && strcasecmp(name + n - e, ext) == 0;
}

/* Which images a drive takes: diskettes (by size) the floppy, CD images
 * (.iso, or a non-diskette .img: Sun's CDs are often kept so) the CD-ROM
 */
static bool drive_accepts(int drive, const char *name)
{
    char path[1024];
    struct stat st;
    disks_path(path, sizeof(path), name);
    bool diskette = stat(path, &st) == 0 && diskette_size((uint64_t)st.st_size);
    bool iso = has_extension(name, ".iso") || has_extension(name, ".cdr");
    switch (drive) {
    case DRIVE_FD: return diskette;
    case DRIVE_CD: return !diskette;
    default: return !diskette && !iso;
    }
}

static bool drive_takes_blank(int drive)
{
    return drive != DRIVE_CD;
}

static uint32_t drive_default_size(int drive)
{
    return drive == DRIVE_FD ? 1474560u : 425041920u;
}

static void drives_flush(void)
{
    for (int d = 0; d < DRIVE_FD; d++) {
        if (s_drive[d].fd >= 0 && diskcache_dirty(&s_drive[d].cache)) {
            diskcache_flush(&s_drive[d].cache);
            drive_count_space(d);
        }
    }
    drive_t *f = &s_drive[DRIVE_FD];
    if (f->fd >= 0 && f->writes != f->space_writes) {
        f->space_writes = f->writes;
        drive_count_space(DRIVE_FD);
    }
}

/* ---- SunOS's memory: the kernel's freemem and physmem (their addresses
 * from /vmunix on the boot disk's root partition, read once a boot), read
 * through the MMU each second (esp32sun's sunos.h) ---- */

static sunos_kernel_t s_kernel;
static uint64_t s_kernel_resets;
static volatile bool s_sunos_up;
static volatile uint32_t s_sunos_free_kb, s_sunos_total_kb;

static void sunos_poll(void)
{
    if (s_is_sun4m) {
        s_sunos_up = false;
        return;
    }
    if (s_mach->resets != s_kernel_resets) {    /* (rebooted: another kernel, perhaps) */
        s_kernel_resets = s_mach->resets;
        s_kernel_tried = false;
    }
    if (!s_kernel_tried) {
        s_kernel_tried = true;
        memset(&s_kernel, 0, sizeof(s_kernel));
        for (int d = DRIVE_SD0; d <= DRIVE_SD1 && !s_kernel.known; d++) {
            if (s_drive[d].fd >= 0) {
                diskcache_flush(&s_drive[d].cache);
                const sunos_disk_t disk = { .read = image_read, .ctx = &s_drive[d] };
                sunos_kernel(&disk, &s_kernel);
            }
        }
    }
    uint32_t free_kb = 0, total_kb = 0;
    bool up = sunos_memory(s_mach, &s_kernel, &free_kb, &total_kb);
    s_sunos_free_kb = free_kb;
    s_sunos_total_kb = total_kb;
    s_sunos_up = up;
}

static void floppy_ejected(void *ctx)
{
    (void)ctx;
    drive_close(DRIVE_FD);
    disks_ejected(DRIVE_FD);
}

static const char *const s_extensions[] = { ".img", ".iso", ".cdr", ".dsk", ".hd", NULL };
static const char *const s_drive_names[] = { "sd0 (SCSI 3)", "sd1 (SCSI 1)", "CD-ROM (SCSI 6)", "Floppy" };
/* format.dat's disks (SUN0424 the first that holds the 4.1.4 CD's miniroot
 * in its swap partition) and a 1.44 MB diskette
 */
static const disks_size_t s_sizes[] = {
    { 425041920u, "SUN0424 424 MB" },
    { 104939520u, "SUN0104 104 MB" },
    { 208355328u, "SUN0207 207 MB" },
    { 1047552000u, "SUN1.0G 1 GB" },
    { 1474560u, "1.44 MB diskette" },
};

static const disks_config_t disks = {
    .folder = "sun",
    .extensions = s_extensions,
    .description = "Disk images (.IMG, .ISO): SCSI disks, CD-ROMs, 1.44 MB diskettes",
    .title = "Drives",
    .button = "Drives",
    .nvs_namespace = "sundisks",
    .drives = DRIVES,
    .drive_names = s_drive_names,
    .new_prefix = "BLANK",
    .new_extension = ".img",
    .sizes = s_sizes,
    .size_count = sizeof(s_sizes) / sizeof(s_sizes[0]),
    .max_upload = 2000ull * 1024 * 1024,
    .insert = drive_insert,
    .eject = drive_eject,
    .path = drive_path,
    .write_protected = drive_write_protected,
    .create = drive_create,
    .accepts = drive_accepts,
    .takes_blank = drive_takes_blank,
    .default_size = drive_default_size,
};

static void drives_status(emu_json_t *j)
{
    for (int d = 0; d < DRIVES; d++) {
        const drive_t *dr = &s_drive[d];
        char detail[96] = "";
        unsigned long reads = dr->reads, writes = dr->writes;
        if (d != DRIVE_FD) {
            const scsi_target_t *t = &s_scsi[d];
            reads = t->reads;
            writes = t->writes;
            if (dr->fd >= 0) {
                snprintf(detail, sizeof(detail), "%s %s, %llu MB", t->drive.vendor ? t->drive.vendor : "",
                         t->drive.product ? t->drive.product : "", (unsigned long long)(dr->bytes >> 20));
            }
        } else if (dr->fd >= 0) {
            snprintf(detail, sizeof(detail), "%u x %u x %u at %u kbit/s", dr->diskette.cylinders,
                     dr->diskette.heads, dr->diskette.sectors, dr->diskette.kbps);
        }
        if (dr->space_ok) {
            emu_json_drive_space(j, s_drive_names[d], disks_name(d), dr->read_only, false, reads, writes,
                                 detail[0] ? detail : NULL, dr->space_free, dr->space_size);
        } else {
            emu_json_drive(j, s_drive_names[d], disks_name(d), dr->read_only, false, reads, writes,
                           detail[0] ? detail : NULL);
        }
    }
}

/* ---- The machine ---- */

static void machine_log(void *ctx, const char *text)
{
    (void)ctx;
    EMU_LOGI("sun4c", "%s", text);
}

/* ---- Sound: the audio chip's samples (esp32sun's am79c30.h), 8000 a
 * second of the machine's time while SunOS plays. Each frame hands the
 * runtime exactly the frame's share (121-122): what the chip made, the
 * last sample held over a short gap, silence while nothing plays; a backlog
 * over 64 samples is dropped (the latency stays a frame). Through a high-
 * pass of ~5 Hz, as the SPARCstation's coupled analog output: the chip
 * keeps sending its last byte when SunOS stops mid-wave (a close drops
 * what's queued), a level the speakers mustn't get ---- */

#define SUN_AUDIO_HZ    8000
#define CHIPQ           2048

static int16_t s_chipq[CHIPQ];
static unsigned s_chipq_r, s_chipq_w;           /* (free-running: the count is w - r) */
static int16_t s_frame_audio[256];
static int s_frame_audio_n, s_frame_audio_pos;
static unsigned s_audio_rem;
static int16_t s_audio_last;
static unsigned s_audio_samples;                /* (the chip's, for the status) */
static float s_dc_x, s_dc_y;                    /* the high-pass's last input and output */
static sunkbd_voice_t s_kbd_voice;              /* the Type 4's beeper (its bell, its clicks) */

static void audio_out(void *ctx, int16_t sample)
{
    (void)ctx;
    if (s_chipq_w - s_chipq_r < CHIPQ) {
        s_chipq[s_chipq_w++ % CHIPQ] = sample;
    }
    s_audio_samples++;
}

static void audio_frame(void)
{
    s_audio_rem += SUN_AUDIO_HZ;
    int n = (int)(s_audio_rem / 66);
    s_audio_rem %= 66;
    unsigned have = s_chipq_w - s_chipq_r;
    if (have > (unsigned)n + 64) {
        s_chipq_r += have - (unsigned)n;                /* (a backlog: the oldest dropped) */
        have = (unsigned)n;
    }
    bool playing = have > 0;
    s_frame_audio_n = s_frame_audio_pos = 0;
    int16_t raw[256];
    for (int i = 0; i < n; i++) {
        if (s_chipq_w != s_chipq_r) {
            s_audio_last = s_chipq[s_chipq_r++ % CHIPQ];
        } else if (!playing) {
            s_audio_last = 0;
        }
        raw[i] = s_audio_last;
    }
    sunkbd_sound(s_is_sun4m ? &s_mach4m->kbd : &s_mach->kbd, &s_kbd_voice, raw, n, SUN_AUDIO_HZ);     /* (the keyboard's own beeper) */
    for (int i = 0; i < n; i++) {
        float y = (float)raw[i] - s_dc_x + 0.996f * s_dc_y;     /* (y = x - x' + R y') */
        s_dc_x = (float)raw[i];
        s_dc_y = y;
        s_frame_audio[s_frame_audio_n++] = (int16_t)(y > 32767.0f ? 32767 : y < -32768.0f ? -32768 : (int)y);
    }
}

static int sun_audio_render(int16_t *dst, int frames)
{
    int n = s_frame_audio_n - s_frame_audio_pos;
    n = n < frames ? n : frames;
    for (int i = 0; i < n; i++) {
        dst[2 * i] = dst[2 * i + 1] = s_frame_audio[s_frame_audio_pos++];
    }
    return n;
}

/* ---- The Ethernet on esp32emu's usernet (the Network row): 192.0.2.0/24,
 * the gateway 192.0.2.2 this computer (its 127.0.0.1) and the way out, DNS
 * at 192.0.2.3; this computer's ports forwarded to SunOS's (127.0.0.1
 * only), by default 2324 to telnet (sdlsgi takes 2323), or as
 * SDLSUN_FORWARDS lists them: <port>:<SunOS's port>[,...] ---- */

static usernet_t *s_net;
static usernet_config_t s_net_cfg;

static void net_send(void *ctx, const uint8_t *frame, int len)
{
    (void)ctx;
    if (s_net) {
        usernet_from_guest(s_net, frame, len);
    }
}

static void net_log(void *ctx, const char *text)
{
    (void)ctx;
    EMU_LOGW(TAG, "%s", text);
}

static void net_stop(void)
{
    usernet_free(s_net);
    s_net = NULL;
}

/* A new network for a new machine (its connections are the old one's) */
static void net_start(void)
{
    net_stop();
    usernet_config_t nc = { .loopback_only = true, .log = net_log };
    const char *spec = getenv("SDLSUN_FORWARDS");
    for (const char *p = spec ? spec : "2324:23"; p && *p && nc.nfwd < USERNET_FORWARDS;) {
        unsigned h, g;
        if (sscanf(p, "%u:%u", &h, &g) == 2 && h && h < 65536 && g && g < 65536) {
            nc.fwd[nc.nfwd].host_port = (uint16_t)h;
            nc.fwd[nc.nfwd++].guest_port = (uint16_t)g;
        } else {
            EMU_LOGW(TAG, "SDLSUN_FORWARDS: %s: not <port>:<SunOS's port>[,...]", p);
            break;
        }
        p = strchr(p, ',');
        p = p ? p + 1 : NULL;
    }
    s_net_cfg = nc;
    s_net = usernet_new(&nc);
    if (!s_net) {
        EMU_LOGW(TAG, "no network: usernet couldn't start");
    }
}

/* Each frame: the sockets, then the frames the LANCE has buffers for */
static void net_poll(void)
{
    if (!s_net) {
        return;
    }
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    usernet_poll(s_net, (uint32_t)((uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u));
    const uint8_t *f;
    int n;
    while ((n = usernet_peek(s_net, &f)) > 0 &&
           (s_is_sun4m ? sun4m_net_receive(s_mach4m, f, n) : sun4c_net_receive(s_mach, f, n)) != AM7990_WIRE_BUSY) {
        usernet_pop(s_net);
    }
}

static void render_line(int y, uint16_t *dst);

#if EMUDBG_ENABLED
static uint8_t dbg_peek(void *ctx, uint32_t addr)
{
    int b = s_is_sun4m ? sun4m_peek(ctx, addr, true) : sun4c_peek(ctx, addr, true);
    return b >= 0 ? (uint8_t)b : 0xFF;
}

static void dbg_poke(void *ctx, uint32_t addr, uint8_t v)
{
    if (s_is_sun4m) {
        sun4m_poke(ctx, addr, true, v);
    } else {
        sun4c_poke(ctx, addr, v);
    }
}

static void dbg_where(char *buf, size_t len)
{
    if (s_is_sun4m) {
        snprintf(buf, len, "clk %llu, %s", (unsigned long long)sparc_clk(&s_mach4m->cpu),
                 (s_mach4m->mmu.cr & SRMMU_CR_E) ? "SRMMU" : "boot");
    } else {
        snprintf(buf, len, "clk %llu, %s", (unsigned long long)sparc_clk(&s_mach->cpu),
                 (s_mach->sysen & 0x80) ? "MMU" : "boot");
    }
}

static void dbg_reset(void)
{
    if (s_running) {
        if (s_is_sun4m) {
            sun4m_reset(s_mach4m);
        } else {
            sun4c_reset(s_mach, SUN4C_RESET_POWER);
        }
    }
}

static void dbg_screen(int *w, int *h)
{
    *w = 1152;
    *h = 900;
}

static emudbg_cpu_t s_dbg_cpu;
static emudbg_machine_t s_dbg_machine = {
    .cpus = &s_dbg_cpu,
    .cpu_count = 1,
    .where = dbg_where,
    .reset = dbg_reset,
    .screen = dbg_screen,
    .render_line = render_line,
    .type = type_text,
};
#endif

static bool start(void)
{
    const char *mname = model_display_name(settings.model);
    uint32_t pbytes = model_prom_bytes(settings.model);
    static char msg[512];
    if (!s_ram || !s_mach || !s_mach4m) {
        emu_set_message("Not enough memory for the workstation.");
        return false;
    }
    if (!load_prom(settings.model)) {
        snprintf(msg, sizeof(msg), "No %s boot PROM (%u KB) in %s: see the README for where to find one.",
                 mname, (unsigned)(pbytes >> 10), emu_rom_dir());
        emu_set_message(msg);
        return false;
    }
    nvram_load();
    s_is_sun4m = (settings.model == SUN_MODEL_SS20);
    s_chipq_r = s_chipq_w = 0;
    term_init(&s_term, 1152, 900, 0xC618, 0x0000);
    emu_mutex_lock(&s_type_mutex);
    s_show_fb = false;
    s_keyq_head = s_keyq_tail = 0;
    s_mouse_moved = false;
    emu_mutex_unlock(&s_type_mutex);
    if (settings.net) {
        net_start();
    } else {
        net_stop();
    }

    if (s_is_sun4m) {
        uint32_t ram_bytes = (uint32_t)settings.ram_mb << 20;
        memset(s_ram, 0, ram_bytes);
        sun4m_config_t cfg = { .ram = s_ram, .ram_bytes = ram_bytes, .prom = s_prom, .nvram = s_nvram,
                               .time_now = host_time, .log = machine_log, .serial_tx = serial_tx,
                               .fb_type = settings.fb, .fb_ram = s_fb_ram,
                               .audio_out = audio_out,
                               .net_send = (settings.net && s_net) ? net_send : NULL };
        for (int d = 0; d < 3; d++) {
            cfg.scsi[s_target_id[d]] = &s_scsi[d];
        }
        sun4m_init(s_mach4m, &cfg);
        /* Keep Type 4 keyboard present so SS20 OpenBoot skips manufacturing POST even when headless */
        s_mach4m->kbd_present = true;
    } else {
        static uint8_t cache_ram[SUN4C_CACHE_RAM_BYTES];
        sun4c_config_t cfg = { .model = settings.model, .prom = s_prom, .cache_ram = cache_ram, .log = machine_log,
                               .serial_tx = serial_tx, .nvram = s_nvram, .time_now = host_time,
                               .floppy_ejected = floppy_ejected, .fb_type = settings.fb, .fb_ram = s_fb_ram,
                               .audio_out = audio_out,
                               .net_send = (settings.net && s_net) ? net_send : NULL };
        for (int d = 0; d < 3; d++) {
            cfg.scsi[s_target_id[d]] = &s_scsi[d];
        }
        if (!sun4c_memory_sets(settings.ram_mb, cfg.set_mb)) {
            emu_set_message("No such memory on this model.");
            return false;
        }
        memset(s_ram, 0, SUN4C_RAM_BYTES);
        for (int i = 0; i < 4; i++) {
            cfg.set_ram[i] = s_ram + ((size_t)i << 24);
        }
        sun4c_init(s_mach, &cfg);
        if (s_drive[DRIVE_FD].fd >= 0) {
            sun4c_floppy_insert(s_mach, &s_drive[DRIVE_FD].diskette);
        }
    }
    s_frame_rem = 0;
    s_running = true;
#if EMUDBG_ENABLED
    s_dbg_cpu = (emudbg_cpu_t){ .name = "SPARC", .arch = &emudbg_arch_sparc,
                                .core = s_is_sun4m ? &s_mach4m->cpu : &s_mach->cpu,
                                .peek = dbg_peek, .poke = dbg_poke,
                                .ctx = s_is_sun4m ? (void *)s_mach4m : (void *)s_mach };
    static char dbg_name[48];
    snprintf(dbg_name, sizeof(dbg_name), "Sun %s", model_display_name(settings.model));
    s_dbg_machine.name = dbg_name;
    emudbg_set_machine(&s_dbg_machine);
#endif
    EMU_LOGI(TAG, "%s, %u MB, boot PROM %s", mname, (unsigned)settings.ram_mb,
             s_prom_known ? s_prom_known->version : (s_is_sun4m ? "2.25" : "not a known dump"));
    return true;
}

static void reset(void)
{
    if (s_running) {
        if (s_is_sun4m) {
            sun4m_reset(s_mach4m);
        } else {
            sun4c_reset(s_mach, SUN4C_RESET_SOFTWARE);
        }
    }
}

/* A frame of the 66 Hz screen: the CPU's clocks in it */
static void run_frame(void)
{
    if (!s_running) {
        return;
    }
    uint32_t hz = s_is_sun4m ? SUN4M_CPU_HZ : s_mach->info->cpu_hz;
    uint32_t clocks = (hz + s_frame_rem) / 66;
    s_frame_rem = (hz + s_frame_rem) % 66;
    type_drain();
    net_poll();
    if (s_is_sun4m) {
        sun4m_run(s_mach4m, clocks);
        if (!s_show_fb && sbusfb_video(&s_mach4m->fb)) {
            s_show_fb = true;
        }
    } else {
        sun4c_run(s_mach, sparc_clk(&s_mach->cpu) + clocks);
        if (!s_show_fb && sbusfb_video(&s_mach->fb)) {
            s_show_fb = true;
        }
    }
    audio_frame();
    static int frames;
    if (++frames >= 66) {                       /* (a second: written sectors to the image) */
        frames = 0;
        drives_flush();
        sunos_poll();
    }
}

static bool halted(void)
{
    return false;
}

/* The SPARCstation 1's usual screen, 1152 x 900: the framebuffer once its
 * video is on, else the terminal on ttya (its 80 x 34 cells where the Sun
 * console's text would be)
 */
static void screen_mode(emu_screen_t *mode)
{
    mode->width = 1152;
    mode->height = 900;
    mode->hz = 66;
}

static uint32_t screen_signature(void)
{
    sbusfb_t *fb = s_is_sun4m ? &s_mach4m->fb : &s_mach->fb;
    return s_show_fb ? sbusfb_signature(fb) ^ 0x80000000u : term_signature(&s_term);
}

static void render_line(int y, uint16_t *dst)
{
    if (s_show_fb) {
        sbusfb_render_line(s_is_sun4m ? &s_mach4m->fb : &s_mach->fb, y, dst);
    } else {
        term_render_line(&s_term, y, dst);
    }
}

/* The framebuffer's lines' keys (each moves on with its line's writes), or
 * the terminal's version for every line
 */
static uint32_t line_key(int y)
{
    sbusfb_t *fb = s_is_sun4m ? &s_mach4m->fb : &s_mach->fb;
    return s_show_fb ? sbusfb_line_key(fb, y) ^ 0x80000000u : term_signature(&s_term);
}

/* ---- Setup screen choices: Model (the SPARCstation 1), Memory, the
 * framebuffer (none: a server, the console on ttya; the bwtwo or the
 * cgthree, with the keyboard and mouse) ---- */

enum { CHOICE_MODEL, CHOICE_MEMORY, CHOICE_FB, CHOICE_NETWORK, CHOICES };

static const char *const network_names[] = { "Off", "On\nNAT, telnet 2324", "" };

static int network_get(void)
{
    return settings.net;
}

static void network_set(int i)
{
    if (i >= 0 && i <= 1 && i != settings.net) {
        settings.net = (uint8_t)i;
        settings_save();
    }
}

static const char *const fb_names[] = { "None\nttya, no keyboard", "bwtwo\n1152 x 900 mono",
                                        "cgthree\n256 colours", "" };

static int fb_get(void)
{
    return settings.fb;
}

static void fb_set(int i)
{
    if (i >= SBUSFB_NONE && i <= SBUSFB_CGTHREE) {
        settings.fb = (uint8_t)i;
        settings_save();
    }
}

static const char *const model_names[] = { "SPARCstation 1", "SPARCstation 2", "SPARCstation 20", "" };
static const char *const default_names[] = { "-", "" };

static int model_get(void)
{
    return settings.model;
}

static void model_set(int i)
{
    if (i >= 0 && i < SUN_MODELS && i != settings.model) {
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
    { "Framebuffer", fb_names, fb_get, fb_set, false },
    { "Network", network_names, network_get, network_set, false },
};

/* ---- Status ---- */

static void status(emu_json_t *j, int section)
{
    if (section == EMU_STATUS_DRIVES) {
        drives_status(j);
        return;
    }
    if (section != EMU_STATUS_ROWS) {
        return;
    }
    char text[320];
    if (settings.model == SUN_MODEL_SS20) {
        snprintf(text, sizeof(text), "SPARCstation 20 (sun4m): TI TMS390Z50 SuperSPARC at 50 MHz, %u MB",
                 (unsigned)settings.ram_mb);
    } else {
        const sun4c_model_info_t *m = sun4c_model_info(settings.model);
        snprintf(text, sizeof(text), "%s (%s, sun4c): a %s, %u MB", m->name, m->sun_name, m->cpu,
                 (unsigned)settings.ram_mb);
    }
    emu_json_row(j, "System", text);
    if (s_running && s_net) {
        usernet_stats_t ns;
        usernet_stats(s_net, &ns);
        char nt[512];
        int k = snprintf(nt, sizeof(nt), "NAT 192.0.2.0/24, gateway 192.0.2.2 (this computer); SunOS ");
        if (ns.guest_seen) {
            k += snprintf(nt + k, sizeof(nt) - (size_t)k, "%u.%u.%u.%u", (unsigned)(ns.guest_ip >> 24),
                          (unsigned)((ns.guest_ip >> 16) & 255), (unsigned)((ns.guest_ip >> 8) & 255),
                          (unsigned)(ns.guest_ip & 255));
        } else {
            k += snprintf(nt + k, sizeof(nt) - (size_t)k, "not seen yet");
        }
        k += snprintf(nt + k, sizeof(nt) - (size_t)k, "; %u TCP connections (%u so far), %u UDP flows; frames %u in, "
                      "%u out", (unsigned)ns.tcp_open, (unsigned)ns.tcp_total, (unsigned)ns.udp_open,
                      (unsigned)ns.frames_in, (unsigned)ns.frames_out);
        for (int i = 0; i < s_net_cfg.nfwd && k < (int)sizeof(nt) - 40; i++) {
            k += snprintf(nt + k, sizeof(nt) - (size_t)k, "%s127.0.0.1:%u &rarr; %u", i ? ", " : "; ",
                          (unsigned)s_net_cfg.fwd[i].host_port, (unsigned)s_net_cfg.fwd[i].guest_port);
        }
        emu_json_row(j, "Network", nt);
    } else if (s_running) {
        emu_json_row(j, "Network", settings.net ? "On, but usernet couldn't start (the log says why)"
                                                : "Off: nothing on the Ethernet's cable");
    }
    if (s_running && !s_is_sun4m) {
        const am79c30_t *au = &s_mach->audio;
        bool on = au->next_frame != UINT64_MAX;
        float g = (float)au->gain_q12 / 4096.0f;
        char st[200];
        snprintf(st, sizeof(st), "Am79C30A: %s, the output gain %+.1f dB <span class=\"dim\">(SunOS's volume)</span> to "
                 "the %s; %u s of samples", on ? ((au->map[44] & 1) ? "8 kHz A-law" : "8 kHz mu-law") : "idle",
                 g > 0.0f ? 20.0f * log10f(g) : -99.0f, (au->map[45] & 2) ? "speaker" : "headphones",
                 (unsigned)(s_audio_samples / 8000));
        emu_json_row(j, "Sound", st);
    }
    if (settings.fb == SBUSFB_NONE) {
        emu_json_row(j, "Screen", "No framebuffer (a server): the terminal on ttya, no keyboard or mouse");
    } else if (s_running) {
        const sbusfb_t *fb = s_is_sun4m ? &s_mach4m->fb : &s_mach->fb;
        const sunkbd_t *kbd = s_is_sun4m ? &s_mach4m->kbd : &s_mach->kbd;
        const sunmouse_t *ms = s_is_sun4m ? &s_mach4m->mouse : &s_mach->mouse;
        const z8530_t *scc0 = s_is_sun4m ? &s_mach4m->scc[0] : &s_mach->scc[0];
        snprintf(text, sizeof(text), "%s in SBus slot 3, 1152 x 900 %s, video %s; the screen shows %s "
                 "<span class=\"dim\">(the keyboard types into it)</span>",
                 fb->cfg.type == SBUSFB_CGTHREE ? "cgthree" : "bwtwo",
                 fb->cfg.type == SBUSFB_CGTHREE ? "in 256 colours" : "mono", sbusfb_video(fb) ? "on" : "off",
                 s_show_fb ? "the framebuffer" : "the terminal on ttya");
        emu_json_row(j, "Screen", text);
        static const char *const leds[] = { "Num Lock", "Compose", "Scroll Lock", "Caps Lock" };
        char lit[64] = "";
        for (int i = 0; i < 4; i++) {
            if (kbd->leds & (1u << i)) {
                snprintf(lit + strlen(lit), sizeof(lit) - strlen(lit), "%s%s", lit[0] ? ", " : "", leds[i]);
            }
        }
        snprintf(text, sizeof(text), "Type 4 (US), %s; LEDs: %s; %u bytes from the machine "
                 "<span class=\"dim\">(Pause: Stop-A)</span>",
                 kbd->commands ? "in use" : "not reset yet", lit[0] ? lit : "none", (unsigned)kbd->commands);
        emu_json_row(j, "Keyboard", text);
        snprintf(text, sizeof(text), "Mouse Systems, 3 buttons: %s, %u packets sent",
                 (scc0->ch[Z8530_B].wr[3] & 1) ? "listened to" : "nobody listening", (unsigned)ms->packets);
        emu_json_row(j, "Mouse", text);
    }
    if (s_running) {
        const sparc_t *c = s_is_sun4m ? &s_mach4m->cpu : &s_mach->cpu;
        bool mmu_on = s_is_sun4m ? ((s_mach4m->mmu.cr & SRMMU_CR_E) != 0) : ((s_mach->sysen & 0x80) != 0);
        uint64_t resets = s_is_sun4m ? s_mach4m->resets : s_mach->resets;
        snprintf(text, sizeof(text), "PC %08X, PSR %08X, %s; %llu instructions, %llu resets",
                 (unsigned)c->pc, (unsigned)sparc_get_psr(c), mmu_on ? "MMU on" : "boot state",
                 (unsigned long long)c->insns, (unsigned long long)resets);
        emu_json_row(j, "CPU", text);
        uint32_t free_kb = s_sunos_free_kb, total_kb = s_sunos_total_kb;
        if (s_sunos_up && total_kb) {
            snprintf(text, sizeof(text), "SunOS is running: %u KB of %u KB free <span class=\"dim\">(the "
                     "kernel's freemem of physmem, vmstat's fre)</span>", (unsigned)free_kb, (unsigned)total_kb);
            emu_json_row_bar(j, "Free RAM", text, 100 - (int)((uint64_t)free_kb * 100 / total_kb));
        }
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
    uint32_t pc = s_running ? (unsigned)(s_is_sun4m ? s_mach4m->cpu.pc : s_mach->cpu.pc) : 0;
    snprintf(buf, len, "%s, %u MB, boot PROM %s, PC %08X", model_display_name(settings.model),
             (unsigned)settings.ram_mb, s_prom_size ? (s_prom_known ? s_prom_known->version : (s_is_sun4m ? "2.25" : "unknown")) : "none",
             pc);
}

static const emu_machine_t machine = {
    .name = "Sun SPARCstation",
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
    .line_key = line_key,
    .hid_key = hid_key,
    .hid_mouse = hid_mouse,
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
    .audio_hz = SUN_AUDIO_HZ,
    .audio_render = sun_audio_render,
};

int main(int argc, char **argv)
{
    return emu_main(&machine, argc, argv);
}
