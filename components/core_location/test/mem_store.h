/* Host in-memory store for core_location with write counting and fault injection. */
#ifndef MEM_STORE_H
#define MEM_STORE_H
#include "core_location.h"
#include <string.h>

typedef struct {
    uint8_t data[CORE_LOC_SLOTS][CORE_LOC_RECORD_SIZE];
    size_t size[CORE_LOC_SLOTS]; /* 0 = never written; otherwise stored length */
    unsigned writes;             /* number of write() calls = flash writes */
    unsigned reads;
    size_t tear_at;              /* if < 24: write persists only this many bytes and fails */
    int fail_write;              /* write fails, nothing persisted */
    int fail_read;               /* read returns IO_ERROR */
    int fail_after_persist;      /* write persists fully but reports failure (uncertain commit) */
    int corrupt_on_write;        /* write reports success but flips a stored bit */
} mem_store_t;

static inline core_store_rc_t mem_read(void *p, unsigned slot, uint8_t buf[CORE_LOC_RECORD_SIZE])
{
    mem_store_t *m = (mem_store_t *)p;
    m->reads++;
    if (m->fail_read) return CORE_STORE_IO_ERROR;
    if (m->size[slot] == 0) return CORE_STORE_NOT_FOUND;
    if (m->size[slot] != CORE_LOC_RECORD_SIZE) return CORE_STORE_BAD_SIZE;
    memcpy(buf, m->data[slot], CORE_LOC_RECORD_SIZE);
    return CORE_STORE_OK;
}

static inline bool mem_write(void *p, unsigned slot, const uint8_t buf[CORE_LOC_RECORD_SIZE])
{
    mem_store_t *m = (mem_store_t *)p;
    m->writes++;
    if (m->fail_write) return false;
    size_t n = m->tear_at < CORE_LOC_RECORD_SIZE ? m->tear_at : CORE_LOC_RECORD_SIZE;
    if (n == 0) return false; /* nothing persisted */
    if (n < CORE_LOC_RECORD_SIZE) {
        /* torn: first n new bytes over the old content, full-length slot */
        if (m->size[slot] != CORE_LOC_RECORD_SIZE) { memset(m->data[slot], 0, CORE_LOC_RECORD_SIZE); }
        memcpy(m->data[slot], buf, n);
        m->size[slot] = CORE_LOC_RECORD_SIZE;
        return false;
    }
    memcpy(m->data[slot], buf, CORE_LOC_RECORD_SIZE);
    m->size[slot] = CORE_LOC_RECORD_SIZE;
    if (m->corrupt_on_write) m->data[slot][5] ^= 0x10;
    return !m->fail_after_persist;
}

static inline core_store_ops_t mem_ops(mem_store_t *m)
{
    core_store_ops_t o = { m, mem_read, mem_write };
    return o;
}
#define MEM_STORE_INIT { .tear_at = CORE_LOC_RECORD_SIZE }
#endif
