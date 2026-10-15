#ifndef _CPU_H
#define _CPU_H

#include <stddef.h>
#include <stdint.h>

#include "bus.h"

struct cpu {
    uint16_t pc;
    uint8_t a;
    uint8_t x;
    uint8_t y;
    uint8_t sp;
    uint8_t p;

    bool irq_pending;
    bool nmi_pending;
};

void cpu_irq(struct cpu* cpu, struct bus* bus);
void cpu_nmi(struct cpu* cpu, struct bus* bus);
void cpu_print_status(const struct cpu* cpu);
void cpu_reset(struct cpu* cpu, struct bus* bus);
size_t cpu_run_instruction(struct cpu* cpu, struct bus* bus);

#endif /* _CPU_H */
