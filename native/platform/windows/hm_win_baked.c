#include "hm_win_baked.h"

#include "hm_files.h"

/* (`#embed` is C23's; clang, which Zig's compiler is, has it for C11 too, and says so.) */
#pragma clang diagnostic ignored "-Wc23-extensions"
static const uint8_t s_baked[] = {
#embed "../../build/baked/baked.bin"
};

static const hm_baked_file s_files[] = {
#include "../../build/baked/baked.inc"
};

void hm_win_bake(void) {
    hm_files_bake(s_files, (int)(sizeof(s_files) / sizeof(s_files[0])));
}
