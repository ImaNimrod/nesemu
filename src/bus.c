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
}

uint8_t bus_read(struct bus* bus, uint16_t addr) {
    if (addr < RAM_SIZE) {
        return bus->ram[addr];
    } else if (addr < 0x4000) {
        assert("ppu read not implemented");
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
    if (addr < RAM_SIZE) {
        bus->ram[addr] = data;
        return;
    } else if (addr < 0x4000) {
        assert("ppu write not implemented");
    } else if (addr == 0x4016) {
        input_write(&bus->input1, data);
        input_write(&bus->input2, data);
    } else if (addr < 0x6000) {
        return;
    } else {
        mapper_write(bus->mapper, addr, data);
    }
}
