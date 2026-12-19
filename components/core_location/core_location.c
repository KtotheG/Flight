#include "core_location.h"

#include <math.h>
#include <string.h>

#define PI_ 3.14159265358979323846
#define DEG2RAD (PI_ / 180.0)

/* ------------------------------------------------------------------ utils */

uint32_t core_crc32(const uint8_t *p, size_t n)
{
    uint32_t c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int j = 0; j < 8; j++) {
            c = (c >> 1) ^ ((c & 1u) ? 0xedb88320u : 0u);
        }
    }
    return ~c;
}

static void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

static uint32_t get32(const uint8_t *p)
{
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        v |= (uint32_t)p[i] << (8 * i);
    }
    return v;
}

bool core_geo_valid(core_geo_t g)
{
    return isfinite(g.lat) && isfinite(g.lon) && fabs(g.lat) <= 90.0 && fabs(g.lon) <= 180.0;
}

bool core_geo_quantize(core_geo_t g, int32_t *lat_e6, int32_t *lon_e6)
{
    if (!lat_e6 || !lon_e6 || !core_geo_valid(g)) {
        return false;
    }
    *lat_e6 = (int32_t)llround(g.lat * 1e6);
    *lon_e6 = (int32_t)llround(g.lon * 1e6);
    return true;
}

double core_geo_distance_m(core_geo_t a, core_geo_t b)
{
    if (!core_geo_valid(a) || !core_geo_valid(b)) {
        return NAN;
    }
    double p = (b.lat - a.lat) * DEG2RAD;
    double l = (b.lon - a.lon) * DEG2RAD;
    double s1 = sin(p / 2.0), s2 = sin(l / 2.0);
    double h = s1 * s1 + cos(a.lat * DEG2RAD) * cos(b.lat * DEG2RAD) * s2 * s2;
    if (h < 0.0) h = 0.0;
    if (h > 1.0) h = 1.0;
    return 2.0 * CORE_EARTH_RADIUS_M * asin(sqrt(h));
}

static core_geo_t rec_geo(const core_record_t *r)
{
    return (core_geo_t){ (double)r->lat_e6 / 1e6, (double)r->lon_e6 / 1e6 };
}

/* ------------------------------------------------------------------ codec */

core_rec_rc_t core_record_encode(const core_record_t *rec, uint8_t out[CORE_LOC_RECORD_SIZE])
{
    if (!rec || !out) return CORE_REC_NULL;
    if (rec->generation == 0) return CORE_REC_BAD_GENERATION;
    if (rec->lat_e6 < -90000000 || rec->lat_e6 > 90000000 ||
        rec->lon_e6 < -180000000 || rec->lon_e6 > 180000000) {
        return CORE_REC_BAD_RANGE;
    }
    memset(out, 0, CORE_LOC_RECORD_SIZE);
    memcpy(out, "AIR", 3);
    out[3] = (uint8_t)('0' + CORE_LOC_RECORD_VERSION);
    put32(out + 4, (uint32_t)rec->lat_e6);
    put32(out + 8, (uint32_t)rec->lon_e6);
    put32(out + 12, rec->generation);
    /* bytes 16..19 reserved, zero */
    put32(out + 20, core_crc32(out, 20));
    return CORE_REC_OK;
}

core_rec_rc_t core_record_decode(const uint8_t in[CORE_LOC_RECORD_SIZE], core_record_t *out)
{
    if (!in || !out) return CORE_REC_NULL;
    if (memcmp(in, "AIR", 3) != 0) return CORE_REC_BAD_MAGIC;
    if (get32(in + 20) != core_crc32(in, 20)) return CORE_REC_BAD_CRC;
    /* Check version only after CRC so random garbage reports BAD_CRC/BAD_MAGIC,
     * while an intact record of another version is reported as such. */
    if (in[3] != (uint8_t)('0' + CORE_LOC_RECORD_VERSION)) return CORE_REC_BAD_VERSION;
    if (get32(in + 16) != 0) return CORE_REC_BAD_RESERVED;
    core_record_t r;
    r.lat_e6 = (int32_t)get32(in + 4);
    r.lon_e6 = (int32_t)get32(in + 8);
    r.generation = get32(in + 12);
    if (r.lat_e6 < -90000000 || r.lat_e6 > 90000000 ||
        r.lon_e6 < -180000000 || r.lon_e6 > 180000000) {
        return CORE_REC_BAD_RANGE;
    }
    if (r.generation == 0) return CORE_REC_BAD_GENERATION;
    *out = r;
    return CORE_REC_OK;
}

/* ------------------------------------------------------------- storage scan */

/* Classify storage and pick the newest valid record. Never writes. */
static core_boot_t scan(const core_store_ops_t *st, core_record_t *best, unsigned *best_slot)
{
    if (!st || !st->read) return CORE_BOOT_ERROR;
    uint8_t raw[CORE_LOC_RECORD_SIZE];
    core_record_t rec[CORE_LOC_SLOTS];
    bool valid[CORE_LOC_SLOTS] = { false, false };
    unsigned not_found = 0;

    for (unsigned i = 0; i < CORE_LOC_SLOTS; i++) {
        memset(raw, 0, sizeof raw);
        core_store_rc_t rc = st->read(st->ctx, i, raw);
        if (rc == CORE_STORE_IO_ERROR) return CORE_BOOT_ERROR;
        if (rc == CORE_STORE_NOT_FOUND) {
            not_found++;
            continue;
        }
        if (rc == CORE_STORE_OK) {
            valid[i] = core_record_decode(raw, &rec[i]) == CORE_REC_OK;
        } /* BAD_SIZE: present but invalid */
    }
    if (not_found == CORE_LOC_SLOTS) return CORE_BOOT_EMPTY;
    if (!valid[0] && !valid[1]) return CORE_BOOT_CORRUPT;
    if (valid[0] && valid[1] && rec[0].generation == rec[1].generation &&
        (rec[0].lat_e6 != rec[1].lat_e6 || rec[0].lon_e6 != rec[1].lon_e6)) {
        return CORE_BOOT_CORRUPT; /* ambiguous: same generation, different data */
    }
    unsigned s = (valid[1] && (!valid[0] || rec[1].generation > rec[0].generation)) ? 1u : 0u;
    if (best) *best = rec[s];
    if (best_slot) *best_slot = s;
    return CORE_BOOT_READY;
}

core_boot_t core_loc_reload(core_loc_t *loc)
{
    if (!loc) return CORE_BOOT_ERROR;
    core_record_t r;
    unsigned s = 0;
    core_boot_t b = scan(&loc->store, &r, &s);
    loc->boot = b;
    loc->have_home = (b == CORE_BOOT_READY);
    if (loc->have_home) {
        loc->home = r;
        loc->slot = s;
    } else {
        memset(&loc->home, 0, sizeof loc->home);
        loc->slot = 1; /* first write goes to slot 0, same as baseline v0.3 */
    }
    loc->needs_reload = (b == CORE_BOOT_ERROR);
    loc->streak = 0;
    return b;
}

core_boot_t core_loc_init(core_loc_t *loc, core_store_ops_t store)
{
    if (!loc) return CORE_BOOT_ERROR;
    memset(loc, 0, sizeof *loc);
    loc->store = store;
    return core_loc_reload(loc);
}

bool core_loc_get_home(const core_loc_t *loc, core_geo_t *out, uint32_t *generation)
{
    if (!loc || !loc->have_home) return false;
    if (out) *out = rec_geo(&loc->home);
    if (generation) *generation = loc->home.generation;
    return true;
}

/* ------------------------------------------------------------- write path */

/* Bring memory in line with storage if a previous write was uncertain. */
static bool ensure_fresh(core_loc_t *loc)
{
    if (loc->needs_reload) {
        core_boot_t b = core_loc_reload(loc);
        if (b == CORE_BOOT_ERROR) return false;
    }
    return true;
}

static core_fix_result_t commit_home(core_loc_t *loc, int32_t lat_e6, int32_t lon_e6)
{
    if (!loc->store.write || !loc->store.read) return CORE_FIX_STORE_ERROR;

    /* Stale-writer guard: storage must still match what we hold in memory. */
    core_record_t disk;
    unsigned disk_slot = 0;
    core_boot_t b = scan(&loc->store, &disk, &disk_slot);
    if (b == CORE_BOOT_ERROR) {
        loc->needs_reload = true;
        return CORE_FIX_STORE_ERROR;
    }
    if (loc->have_home) {
        if (b != CORE_BOOT_READY || disk_slot != loc->slot || disk.generation != loc->home.generation ||
            disk.lat_e6 != loc->home.lat_e6 || disk.lon_e6 != loc->home.lon_e6) {
            loc->needs_reload = true;
            return CORE_FIX_STALE;
        }
    } else if (b != CORE_BOOT_EMPTY) {
        loc->needs_reload = true;
        return CORE_FIX_STALE;
    }

    uint32_t gen = loc->have_home ? loc->home.generation : 0u;
    if (gen == UINT32_MAX) return CORE_FIX_GENERATION_EXHAUSTED;

    core_record_t next = { lat_e6, lon_e6, gen + 1u };
    uint8_t raw[CORE_LOC_RECORD_SIZE], check[CORE_LOC_RECORD_SIZE];
    if (core_record_encode(&next, raw) != CORE_REC_OK) return CORE_FIX_STORE_ERROR;

    unsigned target = loc->slot ^ 1u; /* never overwrite the live slot */
    if (!loc->store.write(loc->store.ctx, target, raw)) {
        loc->needs_reload = true; /* durability uncertain */
        return CORE_FIX_STORE_ERROR;
    }
    if (loc->store.read(loc->store.ctx, target, check) != CORE_STORE_OK ||
        memcmp(raw, check, CORE_LOC_RECORD_SIZE) != 0) {
        loc->needs_reload = true;
        return CORE_FIX_STORE_ERROR;
    }
    loc->home = next;
    loc->slot = target;
    loc->have_home = true;
    loc->boot = CORE_BOOT_READY;
    loc->streak = 0;
    return CORE_FIX_RELOCATED; /* caller maps to SETUP_DONE if appropriate */
}

/* ------------------------------------------------------------ public ops */

core_fix_result_t core_loc_setup(core_loc_t *loc, core_fix_t fix)
{
    if (!loc) return CORE_FIX_NOT_ALLOWED;
    if (!fix.confirmed) return CORE_FIX_IGNORED_UNCONFIRMED;
    int32_t la, lo;
    if (!core_geo_quantize(fix.pos, &la, &lo)) return CORE_FIX_IGNORED_INVALID;
    if (!ensure_fresh(loc)) return CORE_FIX_STORE_ERROR;
    if (loc->boot != CORE_BOOT_EMPTY || loc->have_home) return CORE_FIX_NOT_ALLOWED;
    core_fix_result_t r = commit_home(loc, la, lo);
    return r == CORE_FIX_RELOCATED ? CORE_FIX_SETUP_DONE : r;
}

core_fix_result_t core_loc_relocate_explicit(core_loc_t *loc, core_fix_t fix)
{
    if (!loc) return CORE_FIX_NOT_ALLOWED;
    if (!fix.confirmed) return CORE_FIX_IGNORED_UNCONFIRMED;
    int32_t la, lo;
    if (!core_geo_quantize(fix.pos, &la, &lo)) return CORE_FIX_IGNORED_INVALID;
    if (!ensure_fresh(loc)) return CORE_FIX_STORE_ERROR;
    if (!loc->have_home) return CORE_FIX_NOT_ALLOWED;
    if (la == loc->home.lat_e6 && lo == loc->home.lon_e6) {
        /* Same stored point: the user reaffirmed home. A 1 µ° explicit move
         * clears the streak via commit_home; this path must too, or the next
         * single far fix can finish a passive relocation the user just declined. */
        loc->streak = 0;
        return CORE_FIX_UNCHANGED;
    }
    return commit_home(loc, la, lo);
}

core_fix_result_t core_loc_observe(core_loc_t *loc, core_fix_t fix)
{
    if (!loc) return CORE_FIX_NOT_ALLOWED;
    if (!fix.confirmed) return CORE_FIX_IGNORED_UNCONFIRMED;
    int32_t la, lo;
    if (!core_geo_quantize(fix.pos, &la, &lo)) return CORE_FIX_IGNORED_INVALID;
    if (!isfinite(fix.accuracy_m) || fix.accuracy_m <= 0.0 || fix.accuracy_m > CORE_LOC_MAX_ACCURACY_M) {
        return CORE_FIX_IGNORED_LOW_ACCURACY;
    }
    if (loc->needs_reload && !ensure_fresh(loc)) return CORE_FIX_STORE_ERROR;
    if (!loc->have_home) return CORE_FIX_NO_HOME;

    core_geo_t q = { (double)la / 1e6, (double)lo / 1e6 };
    double d = core_geo_distance_m(rec_geo(&loc->home), q);
    if (!(d > CORE_LOC_RELOCATE_THRESHOLD_M)) {
        loc->streak = 0; /* back near home: any far streak was not consecutive */
        return CORE_FIX_WITHIN_THRESHOLD;
    }

    if (loc->streak == 0 || core_geo_distance_m(loc->streak_anchor, q) > CORE_LOC_STREAK_CLUSTER_M) {
        loc->streak_anchor = q;
        loc->streak = 1;
    } else {
        loc->streak++;
    }
    if (loc->streak < CORE_LOC_RELOCATE_CONSECUTIVE) return CORE_FIX_PENDING;

    core_fix_result_t r = commit_home(loc, la, lo);
    if (r != CORE_FIX_RELOCATED) loc->streak = 0;
    return r;
}

const char *core_fix_result_name(core_fix_result_t r)
{
    switch (r) {
    case CORE_FIX_IGNORED_UNCONFIRMED: return "IGNORED_UNCONFIRMED";
    case CORE_FIX_IGNORED_INVALID: return "IGNORED_INVALID";
    case CORE_FIX_IGNORED_LOW_ACCURACY: return "IGNORED_LOW_ACCURACY";
    case CORE_FIX_NO_HOME: return "NO_HOME";
    case CORE_FIX_WITHIN_THRESHOLD: return "WITHIN_THRESHOLD";
    case CORE_FIX_PENDING: return "PENDING";
    case CORE_FIX_RELOCATED: return "RELOCATED";
    case CORE_FIX_UNCHANGED: return "UNCHANGED";
    case CORE_FIX_SETUP_DONE: return "SETUP_DONE";
    case CORE_FIX_NOT_ALLOWED: return "NOT_ALLOWED";
    case CORE_FIX_STORE_ERROR: return "STORE_ERROR";
    case CORE_FIX_STALE: return "STALE";
    case CORE_FIX_GENERATION_EXHAUSTED: return "GENERATION_EXHAUSTED";
    }
    return "?";
}

const char *core_boot_name(core_boot_t b)
{
    switch (b) {
    case CORE_BOOT_ERROR: return "ERROR";
    case CORE_BOOT_EMPTY: return "EMPTY";
    case CORE_BOOT_READY: return "READY";
    case CORE_BOOT_CORRUPT: return "CORRUPT";
    }
    return "?";
}
