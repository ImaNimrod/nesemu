#ifndef _PPU_H
#define _PPU_H

#include <stdint.h>

#include "mapper.h"

#define FB_WIDTH        256
#define FB_HEIGHT       240


#define MASK_GREYSCALE  (1 << 0)
#define MASK_SHOW_BG_L  (1 << 1)   // show bg in leftmost 8 px
#define MASK_SHOW_SPR   (1 << 2)   // show sprites in left 8 px
#define MASK_BG         (1 << 3)
#define MASK_SPRITES    (1 << 4)
#define PPUCTRL_SPRITE_SIZE (1 << 5)   // 1 = 8x16 sprites
#define PPUCTRL_NMI (1 << 7)
#define PPUCTRL_BG_TABLE    (1 << 4)
#define PPUSTATUS_SPRITE0   (1 << 6)
#define PPUSTATUS_OVERFLOW  (1 << 5)
#define PPUSTATUS_VBLANK  (1 << 7)

struct sprite_unit {
    uint8_t x;          // screen X
    uint8_t attr;
    uint8_t lo, hi;     // fetched pattern row (already flip-corrected)
    bool is_sprite0;
};


struct ppu {
    uint8_t name_table[2048];
    uint8_t palette_table[32];

    uint8_t oam_addr;
    uint8_t oam_data[64 * 4];

    uint8_t ctrl;
    uint8_t mask;
    uint8_t status;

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

    uint16_t bg_lo_shift, bg_hi_shift;      /* pattern shift registers      */
    uint16_t bg_alo_shift, bg_ahi_shift;    /* attribute-plane shifters     */
    uint8_t  bg_nt_latch, bg_alo_latch, bg_ahi_latch;
    uint8_t  bg_at_latch;                   /* 2-bit palette selector       */
    /* sprites (rendered with a one-line delay) */
    struct sprite_unit sprites[8];
    uint8_t  sprite_count;
    uint8_t  frame;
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
