#include <assert.h>
#include <err.h>
#include <stdlib.h>
#include <string.h>

#include "bus.h"

void bus_init(struct bus* bus, struct mapper* mapper) {
    memset(bus->ram, 0, RAM_SIZE);

    bus->mapper = mapper;

    memset(&bus->input1, 0, sizeof(struct input));
    memset(&bus->input2, 0, sizeof(struct input));

    ppu_init(&bus->ppu, mapper);
}

void bus_tick(struct bus* bus) {
    ppu_tick(&bus->ppu);
}

uint8_t bus_read(struct bus* bus, uint16_t addr) {
    if (addr <= 0x1fff) {
        return bus->ram[addr & (RAM_SIZE - 1)];
    } else if (addr < 0x4000) {
        switch (addr & 0x07) {
            case 0:
                warnx("invalid read of PPUCTRL register");
                return 0;
            case 1:
                warnx("invalid read of PPUMASK register");
                return 0;
            case 2:
                return ppu_read_status(&bus->ppu);
            case 3:
                warnx("invalid read of OAMADDR register");
                return 0;
            case 4:
                return ppu_read_oamdata(&bus->ppu);
            case 5:
                warnx("invalid read of PPUSCROLL register");
                return 0;
            case 6:
                warnx("invalid read of PPUADDR register");
                return 0;
            case 7:
                return ppu_read_data(&bus->ppu);
            default:
                __builtin_unreachable();
        }
    } else if (addr == 0x4014) {
        warnx("invalid read of OAMDMA register");
        return 0;
    } else if (addr == 0x4016) {
        return input_read(&bus->input1);
    } else if (addr == 0x4017) {
        return input_read(&bus->input2);
    } else if (addr < 0x6000) {
        return 0;
    }

    return mapper_read(bus->mapper, addr);
}

void bus_write(struct bus* bus, uint16_t addr, uint8_t data) {
    if (addr <= 0x1fff) {
        bus->ram[addr & (RAM_SIZE - 1)] = data;
        return;
    } else if (addr < 0x4000) {
        switch (addr & 0x07) {
            case 0:
                ppu_write_ctrl(&bus->ppu, data);
                break;
            case 1:
                ppu_write_mask(&bus->ppu, data);
                break;
            case 2:
                warnx("invalid write of PPUSTATUS register");
                break;
            case 3:
                ppu_write_oamaddr(&bus->ppu, data);
                break;
            case 4:
                ppu_write_oamdata(&bus->ppu, data);
                break;
            case 5:
                ppu_write_scroll(&bus->ppu, data);
                break;
            case 6:
                ppu_write_addr(&bus->ppu, data);
                break;
            case 7:
                ppu_write_data(&bus->ppu, data);
                break;
            default:
                __builtin_unreachable();
        }
    } else if (addr == 0x4014) {
        // ppu_write_oamdma()
    } else if (addr == 0x4016) {
        input_write(&bus->input1, data);
        input_write(&bus->input2, data);
    } else if (addr < 0x6000) {
        return;
    } else {
        mapper_write(bus->mapper, addr, data);
    }
}
