#ifndef _BUS_H
#define _BUS_H

#include <stdint.h>

#include "input.h"
#include "mapper.h"
#include "ppu.h"

#define RAM_SIZE 2048

struct bus {
    uint8_t ram[RAM_SIZE];

    struct mapper* mapper;

    struct ppu ppu;

    struct input input1;
    struct input input2;

    uint8_t dma_page;
    bool dma_pending;
    uint64_t cpu_cycles;

    // TODO: apu
};

void bus_init(struct bus* bus, struct mapper* mapper);
void bus_tick(struct bus* bus);

uint8_t bus_read(struct bus* bus, uint16_t addr);
void bus_write(struct bus* bus, uint16_t addr, uint8_t data);

#endif /* _BUS_H */
