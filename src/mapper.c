#include <err.h>
#include <stdlib.h>
#include <string.h>

#include "mapper.h"

void mapper_free(struct mapper* mapper) {
    free(mapper->prg_rom);
    free(mapper->chr_rom);
    free(mapper);
}

bool mapper_load_from_rom_file(FILE* fp, struct mapper** ret) {
    uint8_t ines_header[16];
    if (fread(ines_header, 1, sizeof(ines_header), fp) != sizeof(ines_header)) {
        warn("fread");
        return false;
    }

    if (memcmp(ines_header, "NES\x1a", 4) != 0) {
        warnx("invalid INES header");
        return false;
    }

    uint8_t prg_rom_blocks = ines_header[4];
    uint8_t chr_rom_blocks = ines_header[5];

    mirroring_t mirroring = MIRROR_HORIZONTAL;
    if (ines_header[6] & (1 << 3)) {
        mirroring = MIRROR_4WAY;
    } else if (ines_header[6] & (1 << 0)) {
        mirroring = MIRROR_VERTICAL;
    }

    mapper_type_t mapper_type = (ines_header[6] >> 4) | (ines_header[7] & 0xf0);

    struct mapper* mapper = malloc(sizeof(struct mapper));
    if (!mapper) {
        errx(EXIT_FAILURE, "malloc");
    }

    mapper->type = mapper_type;
    mapper->mirroring = mirroring;

    mapper->prg_rom_size = (size_t) prg_rom_blocks * 16384;
    mapper->chr_rom_size = (size_t) chr_rom_blocks * 8192;

    if (ines_header[6] & (1 << 2)) {
        if (fseek(fp, 512, SEEK_CUR) != 0) {
            free(mapper);
            warn("fseek");
            return false;
        }
    }

    mapper->prg_rom = malloc(mapper->prg_rom_size);
    if (!mapper->prg_rom) {
        errx(EXIT_FAILURE, "malloc");
    }

    if (fread(mapper->prg_rom, 16384, prg_rom_blocks, fp) != prg_rom_blocks) {
        free(mapper->prg_rom);
        free(mapper);
        warn("fread");
        return false;
    }

    mapper->chr_rom = malloc(mapper->chr_rom_size);
    if (!mapper->chr_rom) {
        errx(EXIT_FAILURE, "malloc");
    }

    if (fread(mapper->chr_rom, 8192, chr_rom_blocks, fp) != chr_rom_blocks) {
        free(mapper->prg_rom);
        free(mapper->chr_rom);
        free(mapper);
        warn("fread");
        return false;
    }

    *ret = mapper;
    return true;
}

uint8_t mapper_read(struct mapper* mapper, uint16_t addr) {
    switch (mapper->type) {
        case MAPPER_MMC0:
            if (addr < 0x8000) {
                return 0;
            }

            if (mapper->prg_rom_size > 16384) {
                return mapper->prg_rom[(size_t) addr & 0x7fff];
            } else {
                return mapper->prg_rom[(size_t) addr & 0x3fff];
            }
        default:
            __builtin_unreachable();
    }
}

void mapper_write(struct mapper* mapper, uint16_t addr, uint8_t data) {
    switch (mapper->type) {
        case MAPPER_MMC0:
            break;
        default:
            __builtin_unreachable();
    }
}
