#include <err.h>
#include <stdlib.h>
#include <string.h>

#include "bus.h"

void bus_init(struct bus* bus, struct mapper* mapper) {
    memset(bus, 0, sizeof(*bus));

    bus->mapper = mapper;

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
            case 1:
            case 3:
            case 5:
            case 6:
                return bus->ppu.io_bus;
            case 2:
                return ppu_read_status(&bus->ppu);
            case 4:
                return ppu_read_oamdata(&bus->ppu);
            case 7:
                return ppu_read_data(&bus->ppu);
            default:
                __builtin_unreachable();
        }
    } else if (addr == 0x4014) {
        return bus->ppu.io_bus;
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
        bus->ppu.io_bus = data;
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
        bus->dma_page = data;
        bus->dma_pending = true;
    } else if (addr == 0x4016) {
        input_write(&bus->input1, data);
        input_write(&bus->input2, data);
    } else if (addr < 0x6000) {
        return;
    } else {
        mapper_write(bus->mapper, addr, data);
    }
}
