#ifndef HM_FILES_H
#define HM_FILES_H

#include <stddef.h>
#include <stdint.h>

/*
 * The game's files, read whole: from the disk, or, where a path begins with HM_BAKED, from those built into the program itself
 * (`tools/pack.mjs`), each a raw deflate stream (RFC 1951) opened as it is asked for. A host with files built in says so once, before
 * the first is read (`hm_files_bake`).
 */
#define HM_BAKED "baked:"

typedef struct {
    const char    *name;   /* e.g. "slopes/g2.json" */
    const uint8_t *packed;
    uint32_t       packed_len;
    uint32_t       len;
    uint32_t       crc;    /* of the file as it was (CRC-32) */
} hm_baked_file;

void hm_files_bake(const hm_baked_file *files, int count);

/* All of a file, with a nothing after its last byte so that it may be read as text; to be freed. NULL where it is not, or is spoilt. */
uint8_t *hm_file_read(const char *path, size_t *out_len);

#endif
