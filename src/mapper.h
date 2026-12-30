#ifndef _MAPPER_H
#define _MAPPER_H

#include <stdio.h>
#include <stdint.h>

typedef enum mapper_type: uint8_t {
    MAPPER_MMC0 = 0,
} mapper_type_t;

typedef enum mirroring {
    MIRROR_HORIZONTAL,
    MIRROR_VERTICAL,
    MIRROR_4WAY,
} mirroring_t;

struct mapper {
    mapper_type_t type;
    mirroring_t mirroring;

    uint8_t* prg_rom;
    size_t prg_rom_size;
    uint8_t prg_ram[0x2000];

    uint8_t* chr_rom;
    size_t chr_rom_size;
    bool chr_is_ram;
};

void mapper_free(struct mapper* mapper);
bool mapper_load_from_rom_file(FILE* fp, struct mapper** out);

uint8_t mapper_chr_read(struct mapper* mapper, uint16_t addr);
void mapper_chr_write(struct mapper* mapper, uint16_t addr, uint8_t data);

uint8_t mapper_read(struct mapper* mapper, uint16_t addr);
void mapper_write(struct mapper* mapper, uint16_t addr, uint8_t data);

#endif /* _MAPPER_H */
