#include <err.h>
#include <string.h>

#include "ppu.h"

static const uint32_t NES_PALETTE[64] = {
    0x666666ff, 0x002a88ff, 0x1412a7ff, 0x3b00a4ff,
    0x5c007eff, 0x6e0040ff, 0x6c0700ff, 0x561d00ff,
    0x333500ff, 0x0b4800ff, 0x005200ff, 0x004f08ff,
    0x00404dff, 0x000000ff, 0x000000ff, 0x000000ff,

    0xadadadff, 0x155fd9ff, 0x4240ffff, 0x7527feff,
    0xa01accff, 0xb71e7cff, 0xb52d00ff, 0x994f00ff,
    0x6b6d00ff, 0x218900ff, 0x009a00ff, 0x00973bff,
    0x00878fff, 0x000000ff, 0x000000ff, 0x000000ff,

    0xfffeffff, 0x64b0ffff, 0x9290ffff, 0xc46cffff,
    0xf360ffff, 0xf568b1ff, 0xf57b59ff, 0xea9e22ff,
    0xb6b400ff, 0x69d84fff, 0x52e252ff, 0x5ae2b9ff,
    0x4fe3ffff, 0x4f4f4fff, 0x000000ff, 0x000000ff,

    0xfffeffff, 0xc0dfffff, 0xd0cfffff,  0xe8b7ffff,
    0xf3b3ffff, 0xf3b3dfff, 0xf3b3b3ff, 0xebc39fff,
    0xd8d88fff, 0xb7e49fff, 0xa8e8a8ff, 0xa8e8c8ff,
    0xa8e8ffff, 0xa8a8a8ff, 0x000000ff, 0x000000ff
};

static uint16_t nametable_addr(struct ppu* ppu, uint16_t addr) {
    uint16_t offset = (addr - 0x2000) & 0x0fff;
    uint8_t table = offset >> 10;

    offset &= 0x03ff;

    if (ppu->mapper->mirroring == MIRROR_4WAY) {
        return (table << 10) | offset;
    } else if (ppu->mapper->mirroring == MIRROR_VERTICAL) {
        table &= 1;
    } else if (ppu->mapper->mirroring == MIRROR_HORIZONTAL) {
        table >>= 1;
    }

    return (table << 10) | offset;
}

static uint8_t palette_index(uint16_t addr) {
    uint8_t index = addr & 0x1f;
    if ((index & 0x13) == 0x10) {
        index &= 0x0f;
    }
    if ((index & 0x03) == 0) {
        index = 0;
    }
    return index;
}

static uint8_t ppu_read(struct ppu* ppu, uint16_t addr) {
    addr &= 0x3fff;
    if (addr >= 0x3000 && addr <= 0x3eff) {
        addr -= 0x1000;
    }

    if (addr <= 0x1fff) {
        return mapper_chr_read(ppu->mapper, addr);
    } else if (addr <= 0x2fff) {
        return ppu->name_table[nametable_addr(ppu, addr)];
    } else if (addr >= 0x3f00 && addr <= 0x3fff) {
        return ppu->palette_table[palette_index(addr)];
    } else {
        warnx("weird unimplemented PPU read from 0x%04x", addr);
        return 0;
    }
}

static void ppu_write(struct ppu* ppu, uint16_t addr, uint8_t data) {
    addr &= 0x3fff;
    if (addr >= 0x3000 && addr <= 0x3eff) {
        addr -= 0x1000;
    }

    if (addr <= 0x1fff) {
        mapper_chr_write(ppu->mapper, addr, data);
    } else if (addr <= 0x2fff) {
        ppu->name_table[nametable_addr(ppu, addr)] = data;
    } else if (addr >= 0x3f00 && addr <= 0x3fff) {
        ppu->palette_table[palette_index(addr)] = data & 0x3f;
    } else {
        warnx("weird unimplemented PPU write to 0x%04x", addr);
    }
}

static void inc_horiz_vram(struct ppu* ppu) {
    if ((ppu->v & 0x001f) == 31) {
        ppu->v &= ~0x001f;
        ppu->v ^= 0x0400;
    } else {
        ppu->v++;
    }
}

static void inc_vert_v(struct ppu* ppu) {
    if ((ppu->v & 0x7000) != 0x7000) {
        ppu->v += 0x1000;
    } else {
        ppu->v &= ~0x7000;
        uint8_t y = (ppu->v & 0x03e0) >> 5;
        if (y == 29)      { y = 0; ppu->v ^= 0x0800; }
        else if (y == 31) { y = 0; }                 /* attribute padding row */
        else                y++;
        ppu->v = (ppu->v & ~0x03e0) | (y << 5);
    }
}

static void copy_horizontal(struct ppu* ppu) {   /* dot 257 of every line */
    ppu->v = (ppu->v & ~0x041f) | (ppu->t & 0x041f);
}

static void copy_vertical(struct ppu* ppu) {     /* pre-render, dots 280-304 */
    ppu->v = (ppu->v & ~0x7be0) | (ppu->t & 0x7be0);
}

static void fetch_tile(struct ppu* ppu) {
    ppu->bg_nt_latch = ppu_read(ppu, 0x2000 | (ppu->v & 0x0fff));

    uint16_t aa = 0x23c0 | (ppu->v & 0x0c00) | ((ppu->v >> 4) & 0x38) | ((ppu->v >> 2) & 0x07);
    uint8_t attr = ppu_read(ppu, aa);

    uint8_t shift = ((ppu->v >> 4) & 4) | (ppu->v & 2);
    uint8_t pal = (attr >> shift) & 3;

    ppu->bg_alo_latch = (pal & 1) ? 0xff : 0x00;
    ppu->bg_ahi_latch = (pal & 2) ? 0xff : 0x00;

    uint16_t tile = ((ppu->ctrl & 0x10) ? 0x1000 : 0x0000) | ((uint16_t)ppu->bg_nt_latch << 4) | ((ppu->v >> 12) & 7);

    ppu->bg_lo_latch = mapper_chr_read(ppu->mapper, tile);
    ppu->bg_hi_latch = mapper_chr_read(ppu->mapper, tile + 8);
}

static void reload_shifters(struct ppu* ppu) {
    ppu->bg_lo_shift = (ppu->bg_lo_shift & 0xff00) | ppu->bg_lo_latch;
    ppu->bg_hi_shift = (ppu->bg_hi_shift & 0xff00) | ppu->bg_hi_latch;
    ppu->bg_alo_shift = (ppu->bg_alo_shift & 0xff00) | ppu->bg_alo_latch;
    ppu->bg_ahi_shift = (ppu->bg_ahi_shift & 0xff00) | ppu->bg_ahi_latch;
}

static void eval_and_load_sprites(struct ppu* ppu, int line) {
    bool tall = ppu->ctrl & PPUCTRL_SPRITE_SIZE;
    int height = tall ? 16 : 8;

    ppu->sprite_count = 0;

    for (int i = 0; i < 64; i++) {
        const uint8_t* o = &ppu->oam_data[i * 4];

        int row = line - (int) o[0] - 1;
        if (row < 0) {
            row += 256;
        }
        if (row >= height) {
            continue;
        }

        if (ppu->sprite_count == 8) {
            ppu->status |= PPUSTATUS_OVERFLOW;
            break;
        }

        struct sprite_unit* s = &ppu->sprites[ppu->sprite_count++];
        s->x = o[3];
        s->attr = o[2];
        s->is_sprite0 = (i == 0);

        int y = row, tile_i = o[1];
        if (tall) {
            if (o[2] & 0x80) y = 15 - row;               /* vertical flip  */
            tile_i = (o[1] & 0xfe) | (y >= 8);           /* lower/upper tile */
            y &= 7;
        } else if (o[2] & 0x80) {
            y = 7 - row;
        }

        uint16_t base = tall ? ((uint16_t)(o[1] & 1) << 12)
                             : ((ppu->ctrl & PPUCTRL_SPRITE_TABLE) ? 0x1000 : 0x0000);
        uint16_t addr = base + tile_i * 16 + y;

        s->lo = mapper_chr_read(ppu->mapper, addr);
        s->hi = mapper_chr_read(ppu->mapper, addr + 8);
    }
}

static void emit_pixel(struct ppu* ppu) {
    int x = ppu->cycle - 1;

    uint8_t bg_col = ((ppu->bg_lo_shift & (0x8000 >> ppu->x)) ? 1 : 0)
                   | ((ppu->bg_hi_shift & (0x8000 >> ppu->x)) ? 2 : 0);
    uint8_t bg_pal = ((ppu->bg_alo_shift & (0x8000 >> ppu->x)) ? 1 : 0)
                   | ((ppu->bg_ahi_shift & (0x8000 >> ppu->x)) ? 2 : 0);

    bool show_bg   = ppu->mask & MASK_BG;
    bool show_spr  = ppu->mask & MASK_SPRITES;
    if (!(ppu->mask & (MASK_BG | MASK_SPRITES))) bg_col = bg_pal = 0;
    if (x < 8 && !(ppu->mask & MASK_SHOW_BG_L)) {
        bg_col = bg_pal = 0;
    }

    /* topmost opaque sprite wins; iterate backwards, overwrite on opaque */
    uint8_t sp_col = 0, sp_pal = 0;
    bool sp_front = false;
    bool sprite_zero_opaque = false;
    if (show_spr && (x >= 8 || (ppu->mask & MASK_SHOW_SPR))) {
        for (uint8_t i = 0; i < ppu->sprite_count; i++) {
            struct sprite_unit* s = &ppu->sprites[i];
            int dx = x - s->x;
            if (dx < 0 || dx > 7) continue;
            if (s->attr & 0x40) dx = 7 - dx;
            uint8_t c = ((s->lo >> (7 - dx)) & 1) | (((s->hi >> (7 - dx)) & 1) << 1);
            if (s->is_sprite0 && c != 0) {
                sprite_zero_opaque = true;
            }
            if (c != 0 && sp_col == 0) {
                sp_col = c;
                sp_pal = s->attr & 3;
                sp_front = s->attr & 0x20;
            }
        }
    }

    bool bg_opaque = show_bg && bg_col != 0;
    bool sp_opaque = show_spr && sp_col != 0;

    if (sprite_zero_opaque && bg_opaque && x != 255) {
        ppu->status |= PPUSTATUS_SPRITE0;
    }

    uint8_t col, pal;
    if (sp_opaque && (!bg_opaque || !sp_front)) {
        col = sp_col; pal = 0x10 + sp_pal * 4;
    } else if (bg_opaque) {
        col = bg_col; pal = bg_pal * 4;
    } else {
        col = 0; pal = 0;                                 /* universal backdrop */
    }

    uint8_t nes = ppu_read(ppu, 0x3f00 + pal + col) & 0x3f;
    if (ppu->mask & MASK_GREYSCALE) nes &= 0x30;
    ppu->framebuffer[ppu->scanline * 256 + x] = NES_PALETTE[nes];
}



void ppu_tick(struct ppu* ppu) {
    bool rendering = ppu->mask & (MASK_BG | MASK_SPRITES);

    bool pre_render = ppu->scanline == -1;
    bool visible    = ppu->scanline >= 0 && ppu->scanline < 240;
    bool fetch_line = visible || pre_render;

    if (pre_render && ppu->cycle == 1) {
        ppu->status &= ~(PPUSTATUS_VBLANK | PPUSTATUS_SPRITE0 | PPUSTATUS_OVERFLOW);
    }

    if (visible && ppu->cycle >= 1 && ppu->cycle <= 256) {
        emit_pixel(ppu);
    }

    /* background fetch pipeline: dots 1-256 and prefetch 321-336 */
    if (fetch_line && rendering) {
        if ((ppu->cycle >= 1 && ppu->cycle <= 256) || (ppu->cycle >= 321 && ppu->cycle <= 336)) {
            if (ppu->cycle % 8 == 1) fetch_tile(ppu);
            ppu->bg_lo_shift <<= 1;  ppu->bg_hi_shift <<= 1;
            ppu->bg_alo_shift <<= 1; ppu->bg_ahi_shift <<= 1;
            if (ppu->cycle % 8 == 0) {
                reload_shifters(ppu);
                inc_horiz_vram(ppu);
            }
        }
        if (ppu->cycle == 256)        inc_vert_v(ppu);
        if (ppu->cycle == 257)        copy_horizontal(ppu);
        if (pre_render && ppu->cycle >= 280 && ppu->cycle <= 304) copy_vertical(ppu);
        if (ppu->cycle == 257 && ppu->scanline != 239) {
            eval_and_load_sprites(ppu, ppu->scanline + 1);
        }
    }

    if (ppu->scanline == 241 && ppu->cycle == 1) {
        ppu->status |= PPUSTATUS_VBLANK;
        if (ppu->ctrl & PPUCTRL_NMI) ppu->nmi = true;
    }

    bool skip_odd_frame_dot = pre_render && ppu->cycle == 339 &&
                              (ppu->frame & 1) && rendering;
    if (skip_odd_frame_dot) {
        ppu->cycle = 0;
        ppu->scanline = 0;
    } else if (++ppu->cycle >= 341) {
        ppu->cycle = 0;
        ppu->scanline++;
        if (ppu->scanline > 260) {            /* 261 == pre-render, wraps to -1 */
            ppu->scanline = -1;
            ppu->frame++;
            ppu->frame_ready = true;
        }
    }
}

void ppu_init(struct ppu* ppu, struct mapper* mapper) {
    memset(ppu, 0, sizeof(struct ppu));

    ppu->scanline = -1;

    ppu->mapper = mapper;
}

uint8_t ppu_read_status(struct ppu* ppu) {
    uint8_t status = (ppu->status & 0xe0) | (ppu->io_bus & 0x1f);

    ppu->status &= ~PPUSTATUS_VBLANK;
    ppu->w = false;
    ppu->io_bus = status;

    return status;
}

uint8_t ppu_read_oamdata(struct ppu* ppu) {
    ppu->io_bus = ppu->oam_data[ppu->oam_addr];
    return ppu->io_bus;
}

uint8_t ppu_read_data(struct ppu* ppu) {
    uint16_t addr = ppu->v;
    uint8_t result;

    if (addr < 0x3f00) {
        result = ppu->data_buffer;
        ppu->data_buffer = ppu_read(ppu, addr);
    } else {
        result = (ppu_read(ppu, addr) & 0x3f) | (ppu->io_bus & 0xc0);
        ppu->data_buffer = ppu_read(ppu, addr - 0x1000);
    }

    ppu->v += (ppu->ctrl & 0x04) ? 32 : 1;
    ppu->v &= 0x3fff;
    ppu->io_bus = result;

    return result;
}

void ppu_write_ctrl(struct ppu* ppu, uint8_t data) {
    bool old_nmi = ppu->ctrl & PPUCTRL_NMI;
    bool new_nmi = data & PPUCTRL_NMI;

    ppu->ctrl = data;
    ppu->io_bus = data;

    ppu->t &= ~(uint16_t)0x0c00;
    ppu->t |= (uint16_t)(data & 0x03) << 10;

    if (!old_nmi && new_nmi && (ppu->status & PPUSTATUS_VBLANK)) {
        ppu->nmi = true;
    }
}

void ppu_write_mask(struct ppu* ppu, uint8_t data) {
    ppu->mask = data;
    ppu->io_bus = data;
}

void ppu_write_oamaddr(struct ppu* ppu, uint8_t data) {
    ppu->oam_addr = data;
    ppu->io_bus = data;
}

void ppu_write_oamdata(struct ppu* ppu, uint8_t data) {
    ppu->oam_data[ppu->oam_addr++] = data;
    ppu->io_bus = data;
}

void ppu_write_scroll(struct ppu* ppu, uint8_t data) {
    ppu->io_bus = data;
    if (!ppu->w) {
        ppu->t &= ~0x001f;
        ppu->t |= data >> 3;

        ppu->x = data & 0x07;

        ppu->w = true;
    } else {
        ppu->t &= ~0x73e0;

        ppu->t |= ((uint16_t)(data & 0x07) << 12);
        ppu->t |= ((uint16_t)(data & 0xf8) << 2);

        ppu->w = false;
    }
}

void ppu_write_addr(struct ppu* ppu, uint8_t data) {
    ppu->io_bus = data;
    if (!ppu->w) {
        ppu->t &= 0x00ff;
        ppu->t |= ((uint16_t)(data & 0x3f) << 8);

        ppu->w = true;
    } else {
        ppu->t &= 0xff00;
        ppu->t |= data;

        ppu->v = ppu->t;

        ppu->w = false;
    }
}

void ppu_write_data(struct ppu* ppu, uint8_t data) {
    ppu->io_bus = data;
    ppu_write(ppu, ppu->v, data);

    ppu->v += (ppu->ctrl & 0x04) ? 32 : 1;
    ppu->v &= 0x3fff;
}
