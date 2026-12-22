#pragma once
#include <stdint.h>

// Decodes one 16-byte block into bw*bh RGBA pixels. Returns 0 if it is invalid.
int astc_block(const uint8_t *d, int bw, int bh, uint8_t *px);
