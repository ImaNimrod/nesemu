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
    if (mapper_type != MAPPER_MMC0 || prg_rom_blocks == 0 || prg_rom_blocks > 2) {
        warnx("unsupported iNES mapper or PRG ROM size");
        return false;
    }

    struct mapper* mapper = calloc(1, sizeof(struct mapper));
    if (!mapper) {
        errx(EXIT_FAILURE, "malloc");
    }

    mapper->type = mapper_type;
    mapper->mirroring = mirroring;

    mapper->prg_rom_size = (size_t) prg_rom_blocks * 16384;

    mapper->chr_rom_size = chr_rom_blocks ? (size_t) chr_rom_blocks * 8192 : 8192;
    mapper->chr_is_ram = chr_rom_blocks == 0;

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

    mapper->chr_rom = calloc(1, mapper->chr_rom_size);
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

uint8_t mapper_chr_read(struct mapper* mapper, uint16_t addr) {
    return mapper->chr_rom[addr & 0x1fff];
}

void mapper_chr_write(struct mapper* mapper, uint16_t addr, uint8_t data) {
    if (mapper->chr_is_ram) {
        mapper->chr_rom[addr & 0x1fff] = data;
    }
}

uint8_t mapper_read(struct mapper* mapper, uint16_t addr) {
    if (addr >= 0x6000 && addr < 0x8000) {
        return mapper->prg_ram[addr - 0x6000];
    }

    switch (mapper->type) {
        case MAPPER_MMC0:
            if (addr < 0x8000) {
                return 0;
            }

            uint16_t offset = addr - 0x8000;
            if (mapper->prg_rom_size == 16384) {
                offset &= 0x3fff;
            }

            return mapper->prg_rom[offset];
        default:
            warnx("unsupported mapper read for mapper %u", mapper->type);
            return 0;
    }
}

void mapper_write(struct mapper* mapper, uint16_t addr, uint8_t data) {
    if (addr >= 0x6000 && addr < 0x8000) {
        mapper->prg_ram[addr - 0x6000] = data;
        return;
    }

    (void) addr;
    (void) data;

    switch (mapper->type) {
        case MAPPER_MMC0:
            break;
        default:
            warnx("unsupported mapper write for mapper %u", mapper->type);
            break;
    }
}
