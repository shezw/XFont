/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XF_SFNT_BYTES_H
#define XF_SFNT_BYTES_H
#include <stdint.h>

/* SFNT fields are big endian and need not be naturally aligned. */
static inline uint16_t read16(const uint8_t *p) {
    return (uint16_t)((unsigned)p[0]<<8 | p[1]);
}
static inline uint32_t read32(const uint8_t *p) {
    return ((uint32_t)read16(p)<<16) | read16(p+2);
}
#endif
