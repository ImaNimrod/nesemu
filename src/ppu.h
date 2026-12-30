#ifndef _PPU_H
#define _PPU_H

#include <stdint.h>

#include "mapper.h"

#define FB_WIDTH    256
#define FB_HEIGHT   240

#define MASK_GREYSCALE          (1 << 0)
#define MASK_SHOW_BG_L          (1 << 1)
#define MASK_SHOW_SPR           (1 << 2)
#define MASK_BG                 (1 << 3)
#define MASK_SPRITES            (1 << 4)

#define PPUCTRL_SPRITE_TABLE    (1 << 3)
#define PPUCTRL_BG_TABLE        (1 << 4)
#define PPUCTRL_SPRITE_SIZE     (1 << 5)
#define PPUCTRL_NMI             (1 << 7)

#define PPUSTATUS_OVERFLOW      (1 << 5)
#define PPUSTATUS_SPRITE0       (1 << 6)
#define PPUSTATUS_VBLANK        (1 << 7)

struct sprite_unit {
    uint8_t x;
    uint8_t attr;
    uint8_t lo;
    uint8_t hi;
    bool is_sprite0;
};

struct ppu {
    uint8_t name_table[4096];
    uint8_t palette_table[32];

    uint8_t oam_addr;
    uint8_t oam_data[64 * 4];

    uint8_t ctrl;
    uint8_t mask;
    uint8_t status;
    uint8_t io_bus;

    uint8_t data_buffer;

    uint16_t v;
    uint16_t t;
    uint8_t x;
    bool w;

    int scanline;
    int cycle;

    bool frame_ready;
    bool nmi;

    struct mapper* mapper;

    uint32_t framebuffer[FB_WIDTH * FB_HEIGHT];

    uint8_t bg_lo_latch;
    uint8_t bg_hi_latch;

    uint16_t bg_lo_shift;
    uint16_t bg_hi_shift;
    uint16_t bg_alo_shift;
    uint16_t bg_ahi_shift;
    uint8_t bg_nt_latch;
    uint8_t bg_alo_latch;
    uint8_t bg_ahi_latch;
    uint8_t bg_at_latch;

    struct sprite_unit sprites[8];
    uint8_t sprite_count;
    uint8_t frame;
};

void ppu_init(struct ppu* ppu, struct mapper* mapper);
void ppu_tick(struct ppu* ppu);

uint8_t ppu_read_status(struct ppu* ppu);
uint8_t ppu_read_oamdata(struct ppu* ppu);
uint8_t ppu_read_data(struct ppu* ppu);

void ppu_write_ctrl(struct ppu* ppu, uint8_t data);
void ppu_write_mask(struct ppu* ppu, uint8_t data);
void ppu_write_oamaddr(struct ppu* ppu, uint8_t data);
void ppu_write_oamdata(struct ppu* ppu, uint8_t data);
void ppu_write_scroll(struct ppu* ppu, uint8_t data);
void ppu_write_addr(struct ppu* ppu, uint8_t data);
void ppu_write_data(struct ppu* ppu, uint8_t data);

#endif /* _PPU_H */
