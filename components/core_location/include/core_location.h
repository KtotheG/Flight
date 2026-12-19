/*
 * core_location — permanent "home" location with drift protection.
 *
 * Portable C11, no ESP-IDF dependency in this header. Storage is abstracted by
 * core_store_ops_t: the NVS backend (core_location_nvs.h) is used on target,
 * an in-memory fake (test/mem_store.h) on host.
 *
 * Policy (see GROK_PROJECT_BRIEF.md, "Mandatory location drift safeguard"):
 *  - The saved location changes only through explicit paths or through an
 *    N-consecutive-confirmed-fix relocation that exceeds 0.5 statute mile.
 *  - Ordinary GPS jitter below the threshold never touches storage.
 *  - Unconfirmed, invalid or low-accuracy fixes are ignored with zero side
 *    effects (no storage access at all).
 *  - Records are versioned (magic "AIR" + version digit), CRC32 protected and
 *    stored in two alternating slots; the existing slot is never overwritten
 *    in place. Record layout is byte-identical to baseline/v0.3 "AIR1".
 *  - A storage read error or corrupt data is never treated as "blank": only
 *    CORE_BOOT_EMPTY authorizes first-time setup, and nothing here erases.
 *
 * Not thread-safe: the caller serializes all access (single application task).
 */
#ifndef CORE_LOCATION_H
#define CORE_LOCATION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CORE_LOC_RECORD_SIZE 24u
#define CORE_LOC_RECORD_VERSION 1u /* magic bytes "AIR1" */
#define CORE_LOC_SLOTS 2u

/* 0.5 statute mile = 804.672 m. Relocation requires distance strictly greater. */
#define CORE_LOC_RELOCATE_THRESHOLD_M 804.672
/* Mean Earth radius (IUGG) used for haversine. */
#define CORE_EARTH_RADIUS_M 6371008.8
/* Passive fixes with worse horizontal accuracy than this are ignored. */
#define CORE_LOC_MAX_ACCURACY_M 100.0
/* Consecutive confirmed far fixes needed before a passive relocation writes. */
#define CORE_LOC_RELOCATE_CONSECUTIVE 3u
/* Consecutive far fixes must agree with the first one of the streak within this. */
#define CORE_LOC_STREAK_CLUSTER_M 200.0

typedef struct {
    double lat; /* degrees, north positive */
    double lon; /* degrees, east positive  */
} core_geo_t;

/* A position report handed to the core by the platform layer. */
typedef struct {
    core_geo_t pos;
    double accuracy_m; /* horizontal accuracy (1-sigma/CEP); NaN/<=0 = unknown */
    bool confirmed;    /* user-confirmed or platform-asserted valid fix        */
} core_fix_t;

/* ---- storage abstraction ------------------------------------------------ */

typedef enum {
    CORE_STORE_OK = 0,
    CORE_STORE_NOT_FOUND, /* slot has never been written                      */
    CORE_STORE_BAD_SIZE,  /* something is stored but not CORE_LOC_RECORD_SIZE */
    CORE_STORE_IO_ERROR   /* could not determine slot content                 */
} core_store_rc_t;

typedef struct {
    void *ctx;
    core_store_rc_t (*read)(void *ctx, unsigned slot, uint8_t buf[CORE_LOC_RECORD_SIZE]);
    /* Must be durable on success. May leave a torn slot on failure. */
    bool (*write)(void *ctx, unsigned slot, const uint8_t buf[CORE_LOC_RECORD_SIZE]);
} core_store_ops_t;

/* ---- record codec ------------------------------------------------------- */

typedef enum {
    CORE_REC_OK = 0,
    CORE_REC_NULL,
    CORE_REC_BAD_MAGIC,
    CORE_REC_BAD_VERSION, /* "AIR" followed by a version we do not know */
    CORE_REC_BAD_CRC,
    CORE_REC_BAD_RANGE, /* lat/lon outside +-90/+-180 */
    CORE_REC_BAD_RESERVED,
    CORE_REC_BAD_GENERATION /* 0 is never valid */
} core_rec_rc_t;

typedef struct {
    int32_t lat_e6; /* micro-degrees */
    int32_t lon_e6;
    uint32_t generation; /* >= 1 */
} core_record_t;

uint32_t core_crc32(const uint8_t *data, size_t len);
/* Quantize to micro-degrees (~0.11 m). False for NaN/inf/out of range. */
bool core_geo_quantize(core_geo_t g, int32_t *lat_e6, int32_t *lon_e6);
bool core_geo_valid(core_geo_t g);
/* Haversine distance in meters; NaN if either point is invalid. */
double core_geo_distance_m(core_geo_t a, core_geo_t b);

core_rec_rc_t core_record_encode(const core_record_t *rec, uint8_t out[CORE_LOC_RECORD_SIZE]);
core_rec_rc_t core_record_decode(const uint8_t in[CORE_LOC_RECORD_SIZE], core_record_t *out);

/* ---- location state machine --------------------------------------------- */

typedef enum {
    CORE_BOOT_ERROR = 0, /* I/O error: retry / explicit recovery, never setup */
    CORE_BOOT_EMPTY,     /* blank install: first-time setup allowed            */
    CORE_BOOT_READY,     /* valid home loaded                                  */
    CORE_BOOT_CORRUPT    /* data present but unusable: explicit recovery only  */
} core_boot_t;

typedef struct {
    core_store_ops_t store;
    core_boot_t boot;
    bool have_home;
    core_record_t home;
    unsigned slot; /* slot holding `home` (valid when have_home) */
    bool needs_reload; /* last write had uncertain durability */
    unsigned streak;   /* consecutive far confirmed fixes (RAM only) */
    core_geo_t streak_anchor;
} core_loc_t;

typedef enum {
    CORE_FIX_IGNORED_UNCONFIRMED = 0,
    CORE_FIX_IGNORED_INVALID,      /* NaN/inf/out of range */
    CORE_FIX_IGNORED_LOW_ACCURACY, /* unknown or worse than CORE_LOC_MAX_ACCURACY_M */
    CORE_FIX_NO_HOME,              /* passive fixes never create a home */
    CORE_FIX_WITHIN_THRESHOLD,     /* drift: no state change, no storage access */
    CORE_FIX_PENDING,              /* far fix counted; not yet enough to relocate */
    CORE_FIX_RELOCATED,            /* new home written and verified */
    CORE_FIX_UNCHANGED,            /* explicit path, same micro-degree position */
    CORE_FIX_SETUP_DONE,           /* first-time home written */
    CORE_FIX_NOT_ALLOWED,          /* boot state/home presence forbids this call */
    CORE_FIX_STORE_ERROR,          /* storage failure; in-memory home unchanged */
    CORE_FIX_STALE,                /* storage differs from memory; reload needed */
    CORE_FIX_GENERATION_EXHAUSTED
} core_fix_result_t;

/* Load from storage. Resets all in-memory state. Never writes. */
core_boot_t core_loc_init(core_loc_t *loc, core_store_ops_t store);
/* Re-read storage (e.g. after an uncertain write). Never writes. */
core_boot_t core_loc_reload(core_loc_t *loc);

bool core_loc_get_home(const core_loc_t *loc, core_geo_t *out, uint32_t *generation);

/* First-time setup. Requires boot==EMPTY, no home, fix.confirmed, valid coords.
 * Accuracy is not checked: this is an explicit user action. */
core_fix_result_t core_loc_setup(core_loc_t *loc, core_fix_t fix);

/* Explicit user-requested relocation (requires a home and fix.confirmed).
 * Writes iff the micro-degree position differs from the saved one. The 0.5 mi
 * threshold intentionally does NOT apply (integration lead clarification in
 * reviews/chatgpt/coordination-2026-12-05.md). A same-position call still
 * reaffirms the saved home: it clears any pending passive-relocation streak
 * so the next far fix cannot finish a move the user just declined. */
core_fix_result_t core_loc_relocate_explicit(core_loc_t *loc, core_fix_t fix);

/* Passive observation of a position report (optional auto-relocation).
 * Writes only after CORE_LOC_RELOCATE_CONSECUTIVE confirmed, accurate fixes in a
 * row that are each > CORE_LOC_RELOCATE_THRESHOLD_M from home and agree with each
 * other. Anything else returns without touching storage. */
core_fix_result_t core_loc_observe(core_loc_t *loc, core_fix_t fix);

const char *core_fix_result_name(core_fix_result_t r);
const char *core_boot_name(core_boot_t b);

#ifdef __cplusplus
}
#endif
#endif /* CORE_LOCATION_H */
