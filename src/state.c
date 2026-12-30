#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "state.h"

#define STATE_MAGIC     "EMU09 STATE\n"
#define STATE_MAGIC_LEN 12
#define STATE_VERSION   2       /* 2: cartridge bank */

#define PATH_LEN        1024
#define MAX_STATE_SIZE  (16l << 20)
#define MAX_TAPE_BITS   (4u << 20)  /* as in cassette.c */
#define DISK_MAX_HEAD   (FDC_MAX_TRACKS - 1)

/* ---- Reading and writing values ----
 *
 * The same code describes the contents for both directions, so they can't get out
 * of step. Each io_ function either appends a value or replaces it by the next one
 * in the file. After an error `ok` is false and the values mean nothing. */

typedef struct {
    uint8_t *data;
    size_t   size;      /* bytes in the file, or allocated when saving */
    size_t   pos;
    uint32_t version;
    bool     saving;
    bool     ok;
} stream_t;

static void io_bytes(stream_t *s, void *bytes, size_t count) {
    if (!s->ok)
        return;
    if (count > s->size - s->pos) {
        uint8_t *data = NULL;
        size_t size = (s->pos + count) * 2;
        if (s->saving)
            data = realloc(s->data, size);
        if (!data) {
            s->ok = false;
            return;
        }
        s->data = data;
        s->size = size;
    }
    if (count > 0 && s->saving)
        memcpy(s->data + s->pos, bytes, count);
    else if (count > 0)
        memcpy(bytes, s->data + s->pos, count);
    s->pos += count;
}

static uint64_t io_number(stream_t *s, uint64_t value, int size) {
    uint8_t bytes[8] = {0};
    for (int i = 0; i < size; i++)
        bytes[i] = (uint8_t)(value >> (8 * (size - 1 - i)));
    io_bytes(s, bytes, (size_t)size);
    value = 0;
    for (int i = 0; i < size; i++)
        value = (value << 8) | bytes[i];
    return value;
}

static void io_u8(stream_t *s, uint8_t *v)   { *v = (uint8_t)io_number(s, *v, 1); }
static void io_u16(stream_t *s, uint16_t *v) { *v = (uint16_t)io_number(s, *v, 2); }
static void io_u32(stream_t *s, uint32_t *v) { *v = (uint32_t)io_number(s, *v, 4); }
static void io_u64(stream_t *s, uint64_t *v) { *v = io_number(s, *v, 8); }
static void io_bool(stream_t *s, bool *v)    { *v = io_number(s, *v, 1) != 0; }

/* Also checks the range, as a wrong index would crash the emulator later */
static void io_int(stream_t *s, int *v, int min, int max) {
    *v = (int)(int32_t)(uint32_t)io_number(s, (uint32_t)*v, 4);
    if (*v < min || *v > max)
        s->ok = false;
}

/* ---- Disk and tape files ---- */

typedef struct {
    char     path[PATH_LEN];  /* empty if there is no disk or tape */
    uint32_t size;
    uint32_t checksum;
} media_t;

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t size) {
    for (size_t i = 0; i < size; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320u : 0);
    }
    return crc;
}

/* Checksum of up to `limit` bytes. Sets *size to how many there were. */
static uint32_t file_checksum(FILE *f, uint32_t limit, uint32_t *size) {
    uint8_t buf[4096];
    uint32_t crc = 0xFFFFFFFFu;
    size_t n;
    *size = 0;
    fseek(f, 0, SEEK_SET);
    do {
        size_t want = limit - *size < sizeof(buf) ? limit - *size : sizeof(buf);
        n = fread(buf, 1, want, f);
        crc = crc32_update(crc, buf, n);
        *size += (uint32_t)n;
    } while (n > 0);
    return crc;
}

static void describe_media(media_t *media, FILE *f, const char *name) {
    memset(media, 0, sizeof(*media));
    if (!f)
        return;
#ifdef _WIN32
    bool absolute = _fullpath(media->path, name, PATH_LEN) != NULL;
#else
    char *full = realpath(name, NULL);
    bool absolute = full && strlen(full) < PATH_LEN;
    if (absolute)
        strcpy(media->path, full);
    free(full);
#endif
    if (!absolute)
        snprintf(media->path, PATH_LEN, "%s", name);
    media->checksum = file_checksum(f, UINT32_MAX, &media->size);
}

static const char *base_name(const char *path) {
    const char *base = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\')
            base = p + 1;
    return base;
}

typedef enum { MEDIA_MISSING, MEDIA_CHANGED, MEDIA_SAME } media_status_t;

/* A tape may have become longer: programs are only ever added at its end */
static media_status_t check_media(const media_t *media, const char *path, bool is_tape) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return MEDIA_MISSING;
    uint32_t size;
    uint32_t checksum = file_checksum(f, is_tape ? media->size : UINT32_MAX, &size);
    fclose(f);
    return size == media->size && checksum == media->checksum ? MEDIA_SAME : MEDIA_CHANGED;
}

/* Look where the file was and then next to the state file, in case both were
 * moved. Changes media->path to where it is. */
static media_status_t find_media(media_t *media, const char *state_file, bool is_tape) {
    char beside[PATH_LEN];
    int dir_len = (int)(base_name(state_file) - state_file);
    int len = snprintf(beside, sizeof(beside), "%.*s%s", dir_len, state_file,
                       base_name(media->path));

    media_status_t status = check_media(media, media->path, is_tape);
    if (status != MEDIA_SAME && len < (int)sizeof(beside)) {
        media_status_t other = check_media(media, beside, is_tape);
        if (other > status) {
            strcpy(media->path, beside);
            status = other;
        }
    }
    if (status == MEDIA_MISSING)
        fprintf(stderr, "Warning: '%s' was in use when the state was saved, but can't be "
                "opened\n", media->path);
    else if (status == MEDIA_CHANGED)
        fprintf(stderr, "Warning: '%s' has changed since the state was saved, so it is "
                "read-only now.\nMount it again to write to it.\n", media->path);
    return status;
}

/* ---- Contents of the file ---- */

static void io_media(stream_t *s, media_t *media) {
    int len = (int)strlen(media->path);
    io_int(s, &len, 0, PATH_LEN - 1);
    if (!s->ok)
        return;
    io_bytes(s, media->path, (size_t)len);
    media->path[len] = '\0';
    io_u32(s, &media->size);
    io_u32(s, &media->checksum);
}

/* A block of memory that is allocated when loading */
static void io_buffer(stream_t *s, uint8_t **data, size_t *size, int max) {
    int count = (int)*size;
    io_int(s, &count, 0, max);
    if (!s->ok)
        return;
    if (!s->saving) {
        *size = 0;
        *data = NULL;
        if (count == 0)
            return;
        *data = malloc((size_t)count);
        if (!*data) {
            s->ok = false;
            return;
        }
        *size = (size_t)count;
    }
    io_bytes(s, *data, (size_t)count);
}

static void io_cpu(stream_t *s, cpu_t *cpu) {
    io_u8(s, &cpu->a);
    io_u8(s, &cpu->b);
    io_u16(s, &cpu->x);
    io_u16(s, &cpu->y);
    io_u16(s, &cpu->u);
    io_u16(s, &cpu->s);
    io_u16(s, &cpu->pc);
    io_u8(s, &cpu->dp);
    io_u8(s, &cpu->cc);
    io_bool(s, &cpu->is_6309);
    io_u8(s, &cpu->e);
    io_u8(s, &cpu->f);
    io_u16(s, &cpu->v);
    io_u8(s, &cpu->md);
    io_bool(s, &cpu->repeating);
    io_bool(s, &cpu->halted);
    io_bool(s, &cpu->wait_irq);
    io_bool(s, &cpu->cwai);
    io_u64(s, &cpu->cycles);
    io_bool(s, &cpu->irq_line);
    io_bool(s, &cpu->firq_line);
    io_bool(s, &cpu->nmi_pending);
    io_bool(s, &cpu->nmi_armed);
}

static void io_bus(stream_t *s, bus_t *bus) {
    io_bytes(s, bus->ram, sizeof(bus->ram));
    io_int(s, &bus->rom_count, 0, BUS_MAX_ROM_REGIONS);
    for (int i = 0; s->ok && i < bus->rom_count; i++) {
        io_u16(s, &bus->rom_regions[i].start);
        io_u16(s, &bus->rom_regions[i].end);
    }
    io_u16(s, &bus->ram_page);
    io_u16(s, &bus->ram_size);
}

static void io_pia(stream_t *s, pia_t *pia) {
    io_u8(s, &pia->ddra);
    io_u8(s, &pia->ora);
    io_u8(s, &pia->cra);
    io_u8(s, &pia->ddrb);
    io_u8(s, &pia->orb);
    io_u8(s, &pia->crb);
    io_bool(s, &pia->ca2);
    io_bool(s, &pia->cb2);
}

static void io_fdc(stream_t *s, fdc_t *fdc) {
    io_u8(s, &fdc->status);
    io_u8(s, &fdc->track);
    io_u8(s, &fdc->sector);
    io_u8(s, &fdc->data);
    io_u8(s, &fdc->command);
    io_u8(s, &fdc->dskreg);
    io_bytes(s, fdc->buf, sizeof(fdc->buf));
    io_int(s, &fdc->buf_pos, 0, FDC_TRACK_BYTES);
    io_int(s, &fdc->buf_len, 0, FDC_TRACK_BYTES);
    if (fdc->buf_len > 0 && fdc->buf_pos >= fdc->buf_len)
        s->ok = false;
    io_int(s, &fdc->unread_steps, 0, INT32_MAX - 1);
    io_bool(s, &fdc->writing);
    io_bool(s, &fdc->formatting);
    io_int(s, &fdc->format_count, 0, FDC_TRACK_BYTES);
    io_int(s, &fdc->step_dir, -1, 1);
    int wt_state = (int)fdc->wt_state;
    io_int(s, &wt_state, WT_IDLE, WT_DATA);
    fdc->wt_state = wt_state;
    io_int(s, &fdc->wt_count, 0, FDC_BYTES_PER_SECTOR);
    if (fdc->wt_state == WT_DATA && fdc->wt_count == FDC_BYTES_PER_SECTOR)
        s->ok = false;
    io_u8(s, &fdc->wt_sector_id);
    io_int(s, &fdc->cur_drive, -1, FDC_NUM_DRIVES - 1);
    io_int(s, &fdc->cur_side, 0, 1);
    io_bool(s, &fdc->drq_pending);
    io_int(s, &fdc->completion_delay, 0, 100);
    for (int i = 0; i < FDC_NUM_DRIVES; i++) {
        io_int(s, &fdc->drives[i].head, 0, DISK_MAX_HEAD);
        io_int(s, &fdc->drives[i].next_id, 0, FDC_SECTORS_PER_TRACK - 1);
    }
}

static void io_cassette(stream_t *s, cassette_t *cas) {
    int read_pos = (int)cas->read_pos;
    io_int(s, &read_pos, 0, INT32_MAX);
    cas->read_pos = read_pos;
    io_bool(s, &cas->motor);
    io_u64(s, &cas->play_time);
    io_u64(s, &cas->play_elapsed);
    io_int(s, &cas->play_byte, -1, 0xFF);
    io_int(s, &cas->play_bit, 0, 7);
    io_u64(s, &cas->rec_edge);
    io_bool(s, &cas->rec_high);
    io_buffer(s, &cas->rec_bits, &cas->rec_count, MAX_TAPE_BITS);
    io_bool(s, &cas->rom_leader);
}

/* Not here: keys, pasted text and joysticks, which belong to the host */
static void io_machine(stream_t *s, coco_t *coco, cpu_t *cpu, bus_t *bus) {
    io_cpu(s, cpu);
    io_bus(s, bus);
    io_pia(s, &coco->pia0);
    io_pia(s, &coco->pia1);
    io_u16(s, &coco->sam.reg);
    io_u16(s, &coco->sam.video_addr);
    io_u8(s, &coco->sam.video_repeat);

    io_u64(s, &coco->half_cycles);
    io_u64(s, &coco->last_line);
    /* The video hardware catches up line by line, which must not take forever */
    if (coco->half_cycles - coco->last_line > COCO_CYCLES_PER_FRAME * 2)
        s->ok = false;
    io_int(s, &coco->line, 0, COCO_LINES_PER_FRAME - 1);
    io_bool(s, &coco->line_drawn);
    io_bool(s, &coco->frame_done);
    io_u8(s, &coco->vdg_latched_mode);
    io_u8(s, &coco->joy_mux);
    if (coco->joy_mux > 3)
        s->ok = false;
    io_u8(s, &coco->sound_dac);

    io_bytes(s, coco->sys_rom, sizeof(coco->sys_rom));
    io_buffer(s, &coco->cart_rom, &coco->cart_rom_size, COCO_CART_MAX_SIZE);
    if (s->version >= 2)
        io_u8(s, &coco->cart_bank);
    else
        coco->cart_bank = 0;
    io_bool(s, &coco->cart_present);
    io_bool(s, &coco->cart_autostart);

    io_fdc(s, &coco->fdc);
    io_cassette(s, &coco->cassette);
}

/* ---- Saving ---- */

/* The file ends with a checksum of everything before it */
#define CHECKSUM_LEN 4

/* False if there is some other file with this name */
static bool may_replace(const char *filename) {
    char start[STATE_MAGIC_LEN];
    FILE *f = fopen(filename, "rb");
    if (!f)
        return true;
    size_t n = fread(start, 1, sizeof(start), f);
    fclose(f);
    return n == 0 || (n == sizeof(start) && memcmp(start, STATE_MAGIC, sizeof(start)) == 0);
}

/* Write a new file first, so that a full disk doesn't cost the old state */
static bool write_file(const char *filename, const uint8_t *data, size_t size) {
    char temp[PATH_LEN];
    if (snprintf(temp, sizeof(temp), "%s.tmp", filename) >= (int)sizeof(temp) ||
        !may_replace(temp))
        return false;

    FILE *f = fopen(temp, "wb");
    if (!f)
        return false;
    bool ok = fwrite(data, 1, size, f) == size;
    if (fclose(f) != 0)
        ok = false;
#ifdef _WIN32
    if (ok)
        remove(filename); /* rename doesn't replace files */
#endif
    ok = ok && rename(temp, filename) == 0;
    if (!ok)
        remove(temp);
    return ok;
}

bool state_save(coco_t *coco, const char *filename) {
    if (!may_replace(filename)) {
        fprintf(stderr, "Error: '%s' is not a saved state, so it was not replaced\n", filename);
        return false;
    }

    stream_t s = { .version = STATE_VERSION, .saving = true, .ok = true };
    char magic[] = STATE_MAGIC;
    io_bytes(&s, magic, STATE_MAGIC_LEN);
    io_u32(&s, &s.version);
    io_machine(&s, coco, coco->cpu, coco->bus);

    media_t media;
    for (int i = 0; i < FDC_NUM_DRIVES; i++) {
        describe_media(&media, coco->fdc.drives[i].file, coco->fdc.drives[i].name);
        io_media(&s, &media);
    }
    describe_media(&media, coco->cassette.fp, coco->cassette.name);
    io_media(&s, &media);

    uint32_t checksum = crc32_update(0xFFFFFFFFu, s.data, s.ok ? s.pos : 0);
    io_u32(&s, &checksum);

    bool ok = s.ok && write_file(filename, s.data, s.pos);
    free(s.data);
    if (ok)
        printf("State saved in '%s'\n", filename);
    else
        fprintf(stderr, "Error: cannot write the state to '%s'\n", filename);
    fflush(stdout);
    return ok;
}

/* ---- Loading ---- */

/* The machine described by a file, before it replaces the running one */
typedef struct {
    coco_t  coco;
    cpu_t   cpu;
    bus_t   bus;
    media_t disks[FDC_NUM_DRIVES];
    media_t tape;
} loaded_t;

/* Read and check the start and end of the file; prints an error if it is no good */
static bool read_file(const char *filename, stream_t *s) {
    FILE *f = fopen(filename, "rb");
    if (!f) {
        fprintf(stderr, "Error: cannot open state '%s'\n", filename);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size >= STATE_MAGIC_LEN + 4 + CHECKSUM_LEN && size <= MAX_STATE_SIZE)
        s->data = malloc((size_t)size);
    bool ok = s->data && fread(s->data, 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    if (!ok || memcmp(s->data, STATE_MAGIC, STATE_MAGIC_LEN) != 0) {
        fprintf(stderr, "Error: '%s' is not a saved state\n", filename);
        return false;
    }

    uint32_t checksum = 0;
    s->ok = true;
    s->size = (size_t)size;
    s->pos = s->size - CHECKSUM_LEN;
    io_u32(s, &checksum);
    s->pos = STATE_MAGIC_LEN;
    io_u32(s, &s->version);
    s->size -= CHECKSUM_LEN;
    if (s->version < 1 || s->version > STATE_VERSION) {
        fprintf(stderr, "Error: '%s' was saved by a newer version of EMU09\n", filename);
        return false;
    }
    if (checksum != crc32_update(0xFFFFFFFFu, s->data, s->size)) {
        fprintf(stderr, "Error: state '%s' is damaged\n", filename);
        return false;
    }
    return true;
}

static void mount_media(coco_t *coco, loaded_t *in, const char *state_file) {
    for (int i = 0; i < FDC_NUM_DRIVES; i++) {
        if (!in->disks[i].path[0])
            continue;
        media_status_t status = find_media(&in->disks[i], state_file, false);
        if (status == MEDIA_MISSING || !fdc_mount_disk(&coco->fdc, i, in->disks[i].path))
            continue;
        fdc_drive_t *drv = &coco->fdc.drives[i];
        drv->next_id = in->coco.fdc.drives[i].next_id % drv->sectors;
        if (status == MEDIA_CHANGED)
            drv->write_protect = true;
    }

    if (in->tape.path[0]) {
        media_status_t status = find_media(&in->tape, state_file, true);
        if (status != MEDIA_MISSING)
            cassette_mount(&coco->cassette, in->tape.path);
        if (status == MEDIA_CHANGED)
            coco->cassette.read_only = true;
    }
    /* Mounting rewound the tape; put it where it was */
    cassette_t *from = &in->coco.cassette;
    from->fp = coco->cassette.fp;
    from->read_only = coco->cassette.read_only;
    memcpy(from->name, coco->cassette.name, sizeof(from->name));
    from->rec_size = from->rec_count;
    coco->cassette = *from;
}

bool state_load(coco_t *coco, const char *filename) {
    stream_t s = {0};
    loaded_t *in = NULL;
    bool ok = read_file(filename, &s);
    if (ok) {
        in = malloc(sizeof(*in));
        ok = in != NULL;
    }
    if (ok) {
        /* What the file doesn't have, such as the wiring and the window, stays */
        in->coco = *coco;
        in->cpu = *coco->cpu;
        in->bus = *coco->bus;
        in->coco.cart_rom = NULL;
        in->coco.cassette.rec_bits = NULL;
        memset(in->disks, 0, sizeof(in->disks));
        memset(&in->tape, 0, sizeof(in->tape));

        io_machine(&s, &in->coco, &in->cpu, &in->bus);
        for (int i = 0; i < FDC_NUM_DRIVES; i++)
            io_media(&s, &in->disks[i]);
        io_media(&s, &in->tape);
        ok = s.ok && s.pos == s.size;
        if (!ok) {
            fprintf(stderr, "Error: state '%s' is damaged\n", filename);
            free(in->coco.cart_rom);
            free(in->coco.cassette.rec_bits);
        }
    }
    free(s.data);
    if (!ok) {
        free(in);
        return false;
    }

    /* Nothing can fail from here on. A disk that isn't found leaves the drive
     * empty: the one in it now would be the wrong one. */
    for (int i = 0; i < FDC_NUM_DRIVES; i++) {
        fdc_unmount_disk(&coco->fdc, i);
        in->coco.fdc.drives[i].file = NULL;
        in->coco.fdc.drives[i].write_protect = false;
    }
    cassette_unmount(&coco->cassette);
    cassette_t no_tape = coco->cassette;
    free(coco->cart_rom);

    *coco->cpu = in->cpu;
    *coco->bus = in->bus;
    *coco = in->coco;
    coco->cassette = no_tape;
    mount_media(coco, in, filename);
    free(in);

    coco_state_changed(coco);
    printf("State loaded from '%s'\n", filename);
    fflush(stdout);
    return true;
}
