#include <err.h>
#include <stdio.h>
#include <stdlib.h>

#include "cpu.h"

#define FLAG_C      (1 << 0)
#define FLAG_Z      (1 << 1)
#define FLAG_I      (1 << 2)
#define FLAG_D      (1 << 3)
#define FLAG_B      (1 << 4)
#define FLAG_UNUSED (1 << 5)
#define FLAG_V      (1 << 6)
#define FLAG_N      (1 << 7)

#define STACK_BASE      ((uint16_t) 0x100)

#define NMI_VECTOR      ((uint16_t) 0xFFFA)
#define RESET_VECTOR    ((uint16_t) 0xFFFC)
#define IRQ_VECTOR      ((uint16_t) 0xFFFE)

#define SET_ZERO_FLAG(value) do { \
    if ((value) == 0) {         \
        cpu->p |= FLAG_Z;       \
    } else {                    \
        cpu->p &= ~FLAG_Z;      \
    }                           \
} while (0);

#define SET_NEGATIVE_FLAG(value) do { \
    if ((value) & (1 << 7)) {   \
        cpu->p |= FLAG_N;       \
    } else {                    \
        cpu->p &= ~FLAG_N;      \
    }                           \
} while (0);

static inline bool page_cross(uint16_t old, uint16_t new) {
    return (old & 0xff00) != (new & 0xff00);
}

static uint16_t absolute(struct cpu* cpu, struct bus* bus) {
    uint16_t addr = bus_read(bus, cpu->pc) | ((uint16_t) bus_read(bus, (uint16_t) (cpu->pc + 1)) << 8);
    cpu->pc += 2;
    return addr;
}

static uint16_t absolute_x(struct cpu* cpu, struct bus* bus, bool* crossed) {
    uint16_t addr = bus_read(bus, cpu->pc) | ((uint16_t) bus_read(bus, (uint16_t) (cpu->pc + 1)) << 8);
    cpu->pc += 2;

    uint16_t final_addr = addr + cpu->x;

    if (crossed) {
        *crossed = page_cross(addr, final_addr);
    }

    return final_addr;
}

static uint16_t absolute_y(struct cpu* cpu, struct bus* bus, bool* crossed) {
    uint16_t addr = bus_read(bus, cpu->pc) | ((uint16_t) bus_read(bus, (uint16_t) (cpu->pc + 1)) << 8);
    cpu->pc += 2;

    uint16_t final_addr = addr + cpu->y;

    if (crossed) {
        *crossed = page_cross(addr, final_addr);
    }

    return final_addr;
}

static uint16_t indexed_indirect(struct cpu* cpu, struct bus* bus) {
    uint8_t ptr = bus_read(bus, cpu->pc++) + cpu->x;
    return bus_read(bus, ptr) | ((uint16_t) bus_read(bus, (uint8_t) (ptr + 1)) << 8);
}

static uint16_t indirect_indexed(struct cpu* cpu, struct bus* bus, bool* crossed) {
    uint8_t index = bus_read(bus, cpu->pc++);

    uint16_t addr = bus_read(bus, index) | ((uint16_t) bus_read(bus, (uint8_t) (index + 1)) << 8);
    uint16_t final_addr = addr + cpu->y;

    if (crossed) {
        *crossed = page_cross(addr, final_addr);
    }

    return final_addr;
}

static uint16_t zero_page(struct cpu* cpu, struct bus* bus) {
    return bus_read(bus, (uint8_t) cpu->pc++);
}

static uint16_t zero_page_x(struct cpu* cpu, struct bus* bus) {
    uint8_t addr = bus_read(bus, cpu->pc++);
    return (uint8_t) (addr + cpu->x);
}

static uint16_t zero_page_y(struct cpu* cpu, struct bus* bus) {
    uint8_t addr = bus_read(bus, cpu->pc++);
    return (uint8_t) (addr + cpu->y);
}

static void adc(struct cpu* cpu, uint8_t value) {
    uint16_t sum = (uint16_t) cpu->a + (uint16_t) value + ((cpu->p & FLAG_C) ? 1 : 0);
    uint8_t result = (uint8_t) sum;

    if (sum > 0xff) {
        cpu->p |= FLAG_C;
    } else {
        cpu->p &= ~FLAG_C;
    }

    if ((~(cpu->a ^ value) & (cpu->a ^ result) & (1 << 7))) {
        cpu->p |= FLAG_V;
    } else {
        cpu->p &= ~FLAG_V;
    }

    cpu->a = result;

    SET_ZERO_FLAG(cpu->a);
    SET_NEGATIVE_FLAG(cpu->a);
}

static void and(struct cpu* cpu, uint8_t value) {
    cpu->a &= value;
    SET_ZERO_FLAG(cpu->a);
    SET_NEGATIVE_FLAG(cpu->a);
}

static uint8_t asl(struct cpu* cpu, uint8_t value) {
    uint8_t result = value << 1;

    if (value & 0x80) {
        cpu->p |= FLAG_C;
    } else {
        cpu->p &= ~FLAG_C;
    }

    SET_ZERO_FLAG(result);
    SET_NEGATIVE_FLAG(result);

    return result;
}

static void bit(struct cpu* cpu, uint8_t value) {
    SET_ZERO_FLAG(cpu->a & value);

    if (value & 0x40) {
        cpu->p |= FLAG_V;
    } else {
        cpu->p &= ~FLAG_V;
    }

    if (value & 0x80) {
        cpu->p |= FLAG_N;
    } else {
        cpu->p &= ~FLAG_N;
    }
}

static size_t branch(struct cpu* cpu, struct bus* bus, uint8_t flag, bool set) {
    size_t cycles = 2;
    int8_t offset = bus_read(bus, cpu->pc++);

    if (((cpu->p & flag) != 0) == set) {
        cycles++;

        uint16_t new_pc = cpu->pc + offset;
        if (page_cross(cpu->pc, new_pc)) {
            cycles++;
        }

        cpu->pc = new_pc;
    }

    return cycles;
}

static void cmp(struct cpu* cpu, uint8_t value) {
    uint8_t result = cpu->a - value;

    if (cpu->a >= value) {
        cpu->p |= FLAG_C;
    } else {
        cpu->p &= ~FLAG_C;
    }

    SET_ZERO_FLAG(result);
    SET_NEGATIVE_FLAG(result);
}

static void cpx(struct cpu* cpu, uint8_t value) {
    uint8_t result = cpu->x - value;

    if (cpu->x >= value) {
        cpu->p |= FLAG_C;
    } else {
        cpu->p &= ~FLAG_C;
    }

    SET_ZERO_FLAG(result);
    SET_NEGATIVE_FLAG(result);
}

static void cpy(struct cpu* cpu, uint8_t value) {
    uint8_t result = cpu->y - value;

    if (cpu->y >= value) {
        cpu->p |= FLAG_C;
    } else {
        cpu->p &= ~FLAG_C;
    }

    SET_ZERO_FLAG(result);
    SET_NEGATIVE_FLAG(result);
}

static void dec(struct cpu* cpu, struct bus* bus, uint16_t addr) {
    uint8_t result = bus_read(bus, addr);
    result--;
    bus_write(bus, addr, result);

    SET_ZERO_FLAG(result);
    SET_NEGATIVE_FLAG(result);
}

static void eor(struct cpu* cpu, uint8_t value) {
    cpu->a ^= value;
    SET_ZERO_FLAG(cpu->a);
    SET_NEGATIVE_FLAG(cpu->a);
}

static void inc(struct cpu* cpu, struct bus* bus, uint16_t addr) {
    uint8_t result = bus_read(bus, addr);
    result++;
    bus_write(bus, addr, result);

    SET_ZERO_FLAG(result);
    SET_NEGATIVE_FLAG(result);
}

static uint8_t lsr(struct cpu* cpu, uint8_t value) {
    uint16_t result = ((uint16_t) value) >> 1;

    if (value & (1 << 0)) {
        cpu->p |= FLAG_C;
    } else {
        cpu->p &= ~FLAG_C;
    }

    SET_ZERO_FLAG(result);
    SET_NEGATIVE_FLAG(result);

    return result;
}

static void ora(struct cpu* cpu, uint8_t value) {
    cpu->a |= value;
    SET_ZERO_FLAG(cpu->a);
    SET_NEGATIVE_FLAG(cpu->a);
}

static uint8_t rol(struct cpu* cpu, uint8_t value) {
    bool carry = cpu->p & FLAG_C;
    bool new_carry = value & (1 << 7);

    uint8_t result = (uint8_t) ((value << 1) | (carry ? 1 : 0));

    if (new_carry) {
        cpu->p |= FLAG_C;
    } else {
        cpu->p &= ~FLAG_C;
    }

    SET_ZERO_FLAG(result);
    SET_NEGATIVE_FLAG(result);
    
    return result;
}

static uint8_t ror(struct cpu* cpu, uint8_t value) {
    bool carry = cpu->p & FLAG_C;
    bool new_carry = value & (1 << 0);

    uint8_t result = (uint8_t) ((value >> 1) | (carry ? (1 << 7) : 0));

    if (new_carry) {
        cpu->p |= FLAG_C;
    } else {
        cpu->p &= ~FLAG_C;
    }

    SET_ZERO_FLAG(result);
    SET_NEGATIVE_FLAG(result);

    return result;
}

static void sbc(struct cpu* cpu, uint8_t value) {
    uint16_t borrow = (cpu->p & FLAG_C) ? 0 : 1;
    uint16_t result16 = (uint16_t) cpu->a - value - borrow;

    uint8_t result = (uint8_t) result16;

    if (cpu->a >= (uint16_t) value + borrow) {
        cpu->p |= FLAG_C;
    } else {
        cpu->p &= ~FLAG_C;
    }

    if ((cpu->a ^ result) & (cpu->a ^ value) & 0x80) {
        cpu->p |= FLAG_V;
    } else {
        cpu->p &= ~FLAG_V;
    }

    cpu->a = result;

    SET_ZERO_FLAG(cpu->a);
    SET_NEGATIVE_FLAG(cpu->a);
}

void cpu_irq(struct cpu* cpu, struct bus* bus) {
    cpu->irq_pending = true;
}

void cpu_nmi(struct cpu* cpu, struct bus* bus) {
    cpu->nmi_pending = true;
}

void cpu_print_status(const struct cpu* cpu) {
    printf("CPU status:\n");
    printf("ACC: 0x%02x X: 0x%02x Y: 0x%02x\n", cpu->a, cpu->x, cpu->y);
    printf("PC: 0x%04x SP: 0x%04x\n", cpu->pc, STACK_BASE + cpu->sp);

    printf("Status: ");
    if (cpu->p & FLAG_C) {
        printf("C ");
    }
    if (cpu->p & FLAG_Z) {
        printf("Z ");
    }
    if (cpu->p & FLAG_I) {
        printf("I ");
    }
    if (cpu->p & FLAG_D) {
        printf("D ");
    }
    if (cpu->p & FLAG_B) {
        printf("B ");
    }
    if (cpu->p & FLAG_V) {
        printf("V ");
    }
    if (cpu->p & FLAG_N) {
        printf("N ");
    }

    putchar('\n');
}

void cpu_reset(struct cpu* cpu, struct bus* bus) {
    cpu->a = cpu->x = cpu->y = 0;
    cpu->sp = 0xfd;
    cpu->p = FLAG_I | FLAG_UNUSED;

    cpu->pc = bus_read(bus, RESET_VECTOR) | ((uint16_t) bus_read(bus, RESET_VECTOR + 1) << 8);
}

size_t cpu_run_instruction(struct cpu* cpu, struct bus* bus) {
    if (cpu->nmi_pending) {
        cpu->nmi_pending = false;

        bus_write(bus, STACK_BASE + cpu->sp--, cpu->pc >> 8);
        bus_write(bus, STACK_BASE + cpu->sp--, cpu->pc & 0xff);
        bus_write(bus, STACK_BASE + cpu->sp--, (cpu->p & ~FLAG_B) | FLAG_UNUSED);

        cpu->p |= FLAG_I;

        cpu->pc = bus_read(bus, NMI_VECTOR) | ((uint16_t) bus_read(bus, NMI_VECTOR + 1) << 8);
        return 7;
    } else if (cpu->irq_pending) {
        cpu->irq_pending = false;

        if (!(cpu->p & FLAG_I)) {
            bus_write(bus, STACK_BASE + cpu->sp--, cpu->pc >> 8);
            bus_write(bus, STACK_BASE + cpu->sp--, cpu->pc & 0xff);
            bus_write(bus, STACK_BASE + cpu->sp--, (cpu->p & ~FLAG_B) | FLAG_UNUSED);

            cpu->p |= FLAG_I;

            cpu->pc = bus_read(bus, IRQ_VECTOR) | ((uint16_t) bus_read(bus, IRQ_VECTOR + 1) << 8);
            return 7;
        }

        return 2;
    }

    bool crossed = false;
    size_t cycles;

    uint8_t opcode = bus_read(bus, cpu->pc++);
    printf("executing opcode 0x%02x @ 0x%04x\n", opcode, cpu->pc - 1);

    switch (opcode) {
        case 0x69: // ADC immediate
            adc(cpu, bus_read(bus, cpu->pc++));
            cycles = 2;
            break;
        case 0x65: // ADC ZP
            adc(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0x75: // ADC ZP,X
            adc(cpu, bus_read(bus, zero_page_x(cpu, bus)));
            cycles = 4;
            break;
        case 0x6D: // ADC absolute
            adc(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0x7D: // ADC absolute,X
            adc(cpu, bus_read(bus, absolute_x(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0x79: // ADC absolute,Y
            adc(cpu, bus_read(bus, absolute_y(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0x61: // ADC (indirect,X)
            adc(cpu, bus_read(bus, indexed_indirect(cpu, bus)));
            cycles = 6;
            break;
        case 0x71: // ADC (indirect),Y
            adc(cpu, bus_read(bus, indirect_indexed(cpu, bus, &crossed)));
            cycles = 5 + (crossed ? 1 : 0);
            break;
        case 0x29: // AND immediate
            and(cpu, bus_read(bus, cpu->pc++));
            cycles = 2;
            break;
        case 0x25: // AND ZP
            and(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0x35: // AND ZP,X
            and(cpu, bus_read(bus, zero_page_x(cpu, bus)));
            cycles = 4;
            break;
        case 0x2D: // AND absolute
            and(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0x3D: // AND absolute,X
            and(cpu, bus_read(bus, absolute_x(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0x39: // AND absolute,Y
            and(cpu, bus_read(bus, absolute_y(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0x21: // AND (indirect,X)
            and(cpu, bus_read(bus, indexed_indirect(cpu, bus)));
            cycles = 6;
            break;
        case 0x31: // AND (indirect),Y
            and(cpu, bus_read(bus, indirect_indexed(cpu, bus, &crossed)));
            cycles = 5 + (crossed ? 1 : 0);
            break;
        case 0x0A: // ASL accumulator
            cpu->a = asl(cpu, cpu->a);
            cycles = 2;
            break;
        case 0x06: // ASL ZP
            {
                uint16_t addr = zero_page(cpu, bus);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, asl(cpu, value));
            }
            cycles = 5;
            break;
        case 0x16: // ASL ZP,X
            {
                uint16_t addr = zero_page_x(cpu, bus);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, asl(cpu, value));
            }
            cycles = 6;
            break;
        case 0x0E: // ASL absolute
            {
                uint16_t addr = absolute(cpu, bus);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, asl(cpu, value));
            }
            cycles = 6;
            break;
        case 0x1E: // ASL absolute,X
            {
                uint16_t addr = absolute_x(cpu, bus, NULL);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, asl(cpu, value));
            }
            cycles = 7;
            break;
        case 0x90: // BCC relative
            cycles = branch(cpu, bus, FLAG_C, false);
            break;
        case 0xB0: // BCS relative
            cycles = branch(cpu, bus, FLAG_C, true);
            break;
        case 0xF0: // BEQ relative
            cycles = branch(cpu, bus, FLAG_Z, true);
            break;
        case 0x24: // BIT ZP
            bit(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0x2C: // BIT absolute
            bit(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0x30: // BMI relative
            cycles = branch(cpu, bus, FLAG_N, true);
            break;
        case 0xD0: // BNE relative
            cycles = branch(cpu, bus, FLAG_Z, false);
            break;
        case 0x10: // BPL relative
            cycles = branch(cpu, bus, FLAG_N, false);
            break;
        case 0x50: // BVC relative
            cycles = branch(cpu, bus, FLAG_V, false);
            break;
        case 0x70: // BVS relative
            cycles = branch(cpu, bus, FLAG_V, true);
            break;
        case 0x00: // BRK
            cpu->pc++;

            bus_write(bus, STACK_BASE + cpu->sp--, cpu->pc >> 8);
            bus_write(bus, STACK_BASE + cpu->sp--, cpu->pc & 0xff);

            bus_write(bus, STACK_BASE + cpu->sp--, cpu->p | FLAG_B | FLAG_UNUSED);

            cpu->p |= FLAG_I;

            cpu->pc = bus_read(bus, IRQ_VECTOR) | ((uint16_t) bus_read(bus, IRQ_VECTOR + 1) << 8);
            cycles = 7;
            break;
        case 0x18: // CLC
            cpu->p &= ~FLAG_C;
            cycles = 2;
            break;
        case 0xD8: // CLD
            cpu->p &= ~FLAG_D;
            cycles = 2;
            break;
        case 0x58: // CLI
            cpu->p &= ~FLAG_I;
            cycles = 2;
            break;
        case 0xB8: // CLV
            cpu->p &= ~FLAG_V;
            cycles = 2;
            break;
        case 0xC9: // CMP immediate
            cmp(cpu, bus_read(bus, cpu->pc++));
            cycles = 2;
            break;
        case 0xC5: // CMP ZP
            cmp(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0xD5: // CMP ZP,X
            cmp(cpu, bus_read(bus, zero_page_x(cpu, bus)));
            cycles = 4;
            break;
        case 0xCD: // CMP absolute
            cmp(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0xDD: // CMP absolute,X
            cmp(cpu, bus_read(bus, absolute_x(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xD9: // CMP absolute,Y
            cmp(cpu, bus_read(bus, absolute_y(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xC1: // CMP (indirect,X)
            cmp(cpu, bus_read(bus, indexed_indirect(cpu, bus)));
            cycles = 6;
            break;
        case 0xD1: // CMP (indirect),Y
            cmp(cpu, bus_read(bus, indirect_indexed(cpu, bus, &crossed)));
            cycles = 5 + (crossed ? 1 : 0);
            break;
        case 0xE0: // CPX immediate
            cpx(cpu, bus_read(bus, cpu->pc++));
            cycles = 2;
            break;
        case 0xE4: // CPX ZP
            cpx(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0xEC: // CPX absolute
            cpx(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0xC0: // CPY immediate
            cpy(cpu, bus_read(bus, cpu->pc++));
            cycles = 2;
            break;
        case 0xC4: // CPY ZP
            cpy(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0xCC: // CPY absolute
            cpy(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0xC6: // DEC ZP
            dec(cpu, bus, zero_page(cpu, bus));
            cycles = 5;
            break;
        case 0xD6: // DEC ZP,X
            dec(cpu, bus, zero_page_x(cpu, bus));
            cycles = 6;
            break;
        case 0xCE: // DEC absolute
            dec(cpu, bus, absolute(cpu, bus));
            cycles = 6;
            break;
        case 0xDE: // DEC absolute,x
            dec(cpu, bus, absolute_x(cpu, bus, NULL));
            cycles = 7;
            break;
        case 0xCA: // DEX
            cpu->x--;
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 2;
            break;
        case 0x88: // DEY
            cpu->y--;
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 2;
            break;
        case 0x49: // EOR immediate
            eor(cpu, bus_read(bus, cpu->pc++));
            cycles = 2;
            break;
        case 0x45: // EOR ZP
            eor(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0x55: // EOR ZP,X
            eor(cpu, bus_read(bus, zero_page_x(cpu, bus)));
            cycles = 4;
            break;
        case 0x4D: // EOR absolute
            eor(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0x5D: // EOR absolute,X
            eor(cpu, bus_read(bus, absolute_x(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0x59: // EOR absolute,Y
            eor(cpu, bus_read(bus, absolute_y(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0x41: // EOR (indirect,X)
            eor(cpu, bus_read(bus, indexed_indirect(cpu, bus)));
            cycles = 6;
            break;
        case 0x51: // EOR (indirect),Y
            eor(cpu, bus_read(bus, indirect_indexed(cpu, bus, &crossed)));
            cycles = 5 + (crossed ? 1 : 0);
            break;
        case 0xE6: // INC ZP
            inc(cpu, bus, zero_page(cpu, bus));
            cycles = 5;
            break;
        case 0xF6: // INC ZP,X
            inc(cpu, bus, zero_page_x(cpu, bus));
            cycles = 6;
            break;
        case 0xEE: // INC absolute
            inc(cpu, bus, absolute(cpu, bus));
            cycles = 6;
            break;
        case 0xFE: // INC absolute,x
            inc(cpu, bus, absolute_x(cpu, bus, NULL));
            cycles = 7;
            break;
        case 0xE8: // INX
            cpu->x++;
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 2;
            break;
        case 0xC8: // INY
            cpu->y++;
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 2;
            break;
        case 0x4C: // JMP absolute
            cpu->pc = absolute(cpu, bus);
            cycles = 3;
            break;
        case 0x6C: // JMP indirect
            uint16_t ptr = bus_read(bus, cpu->pc++);
            ptr |= (uint16_t)bus_read(bus, cpu->pc++) << 8;

            uint8_t lo = bus_read(bus, ptr);

            uint16_t hi_addr;
            if ((ptr & 0x00ff) == 0x00ff)
                hi_addr = ptr & 0xff00;       // 6502 page-wrap bug
            else
                hi_addr = ptr + 1;

            uint8_t hi = bus_read(bus, hi_addr);

            cpu->pc = (uint16_t)lo | ((uint16_t)hi << 8);
            cycles = 5;
            break;
        case 0x20: // JSR absolute
            uint16_t target = absolute(cpu, bus);

            uint16_t return_addr = cpu->pc - 1;
            bus_write(bus, STACK_BASE + cpu->sp--, return_addr >> 8);
            bus_write(bus, STACK_BASE + cpu->sp--, return_addr & 0xff);

            cpu->pc = target;
            cycles = 6;
            break;
        case 0xA9: // LDA immediate
            cpu->a = bus_read(bus, cpu->pc++);
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 2;
            break;
        case 0xA5: // LDA ZP
            cpu->a = bus_read(bus, zero_page(cpu, bus));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 3;
            break;
        case 0xB5: // LDA ZP
            cpu->a = bus_read(bus, zero_page_x(cpu, bus));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 4;
            break;
        case 0xAD: // LDA absolute
            cpu->a = bus_read(bus, absolute(cpu, bus));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 4;
            break;
        case 0xBD: // LDA absolute,X
            cpu->a = bus_read(bus, absolute_x(cpu, bus, &crossed));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xB9: // LDA absolute,Y
            cpu->a = bus_read(bus, absolute_y(cpu, bus, &crossed));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xA1: // LDA (indirect,X)
            cpu->a = bus_read(bus, indexed_indirect(cpu, bus));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 6;
            break;
        case 0xB1: // LDA (indirect), Y
            cpu->a = bus_read(bus, indirect_indexed(cpu, bus, &crossed));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 5 + (crossed ? 1 : 0);
            break;
        case 0xA2: // LDX immediate
            cpu->x = bus_read(bus, cpu->pc++);
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 2;
            break;
        case 0xA6: // LDX ZP
            cpu->x = bus_read(bus, zero_page(cpu, bus));
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 3;
            break;
        case 0xB6: // LDX ZP,Y
            cpu->x = bus_read(bus, zero_page_y(cpu, bus));
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 4;
            break;
        case 0xAE: // LDX absolute
            cpu->x = bus_read(bus, absolute(cpu, bus));
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 4;
            break;
        case 0xBE: // LDX absolute,y
            cpu->x = bus_read(bus, absolute_y(cpu, bus, &crossed));
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xA0: // LDY immediate
            cpu->y = bus_read(bus, cpu->pc++);
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 2;
            break;
        case 0xA4: // LDY ZP
            cpu->y = bus_read(bus, zero_page(cpu, bus));
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 3;
            break;
        case 0xB4: // LDY ZP,X
            cpu->y = bus_read(bus, zero_page_x(cpu, bus));
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 4;
            break;
        case 0xAC: // LDY absolute
            cpu->y = bus_read(bus, absolute(cpu, bus));
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 4;
            break;
        case 0xBC: // LDY absolute,X
            cpu->y = bus_read(bus, absolute_x(cpu, bus, &crossed));
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0x4A: // LSR accumulator
            cpu->a = lsr(cpu, cpu->a);
            cycles = 2;
            break;
        case 0x46: // LSR ZP
            {
                uint16_t addr = zero_page(cpu, bus);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, lsr(cpu, value));
            }
            cycles = 5;
            break;
        case 0x56: // LSR ZP,X
            {
                uint16_t addr = zero_page_x(cpu, bus);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, lsr(cpu, value));
            }
            cycles = 6;
            break;
        case 0x4E: // LSR absolute
            {
                uint16_t addr = absolute(cpu, bus);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, lsr(cpu, value));
            }
            cycles = 6;
            break;
        case 0x5E: // LSR absolute,X
            {
                uint16_t addr = absolute_x(cpu, bus, NULL);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, lsr(cpu, value));
            }
            cycles = 7;
            break;
        case 0x1A: // NOP
        case 0x3A: // NOP
        case 0x5A: // NOP
        case 0x7A: // NOP
        case 0xDA: // NOP
        case 0xEA: // NOP
        case 0xFA: // NOP
        case 0x80: // NOP
        case 0x82: // NOP
        case 0x89: // NOP
        case 0xC2: // NOP
        case 0xE2: // NOP
            cycles = 2;
            break;
        case 0x14: // NOP absolute
        case 0x34: // NOP absolute
        case 0x54: // NOP absolute
        case 0x74: // NOP absolute
        case 0xD4: // NOP absolute
        case 0xF4: // NOP absolute
            zero_page(cpu, bus);
            cycles = 4;
            break;
        case 0x0C: // NOP absolute
            absolute(cpu, bus);
            cycles = 4;
            break;
        case 0x1C: // NOP absolute,X
        case 0x3C: // NOP absolute,X
        case 0x5C: // NOP absolute,X
        case 0x7C: // NOP absolute,X
        case 0xDC: // NOP absolute,X
        case 0xFC: // NOP absolute,X
            absolute_x(cpu, bus, &crossed);
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0x09: // ORA immediate
            ora(cpu, bus_read(bus, cpu->pc++));
            cycles = 2;
            break;
        case 0x05: // ORA ZP
            ora(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0x15: // ORA ZP,X
            ora(cpu, bus_read(bus, zero_page_x(cpu, bus)));
            cycles = 4;
            break;
        case 0x0D: // ORA absolute
            ora(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0x1D: // ORA absolute,X
            ora(cpu, bus_read(bus, absolute_x(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0x19: // ORA absolute,Y
            ora(cpu, bus_read(bus, absolute_y(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0x01: // ORA (indirect,X)
            ora(cpu, bus_read(bus, indexed_indirect(cpu, bus)));
            cycles = 6;
            break;
        case 0x11: // ORA (indirect),Y
            ora(cpu, bus_read(bus, indirect_indexed(cpu, bus, &crossed)));
            cycles = 5 + (crossed ? 1 : 0);
            break;
        case 0x48: // PHA
            bus_write(bus, STACK_BASE + cpu->sp--, cpu->a);
            cycles = 3;
            break;
        case 0x08: // PHP
            bus_write(bus, STACK_BASE + cpu->sp--, cpu->p | FLAG_B | FLAG_UNUSED);
            cycles = 3;
            break;
        case 0x68: // PLA
            cpu->a = bus_read(bus, STACK_BASE + ++cpu->sp);
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 4;
            break;
        case 0x28: // PLP
            cpu->p = (bus_read(bus, STACK_BASE + ++cpu->sp) & ~FLAG_B) | FLAG_UNUSED;
            cycles = 4;
            break;
        case 0x2a: // ROL
            cpu->a = rol(cpu, cpu->a);
            cycles = 2;
            break;
        case 0x26: // ROL ZP
            {
                uint16_t addr = zero_page(cpu, bus);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, rol(cpu, value));
            }
            cycles = 5;
            break;
        case 0x36: // ROL ZP,X
            {
                uint16_t addr = zero_page_x(cpu, bus);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, rol(cpu, value));
            }
            cycles = 6;
            break;
        case 0x2e: // ROL absolute
            {
                uint16_t addr = absolute(cpu, bus);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, rol(cpu, value));
            }
            cycles = 6;
            break;
        case 0x3e: // ROL absolute,X
            {
                uint16_t addr = absolute_x(cpu, bus, NULL);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, rol(cpu, value));
            }
            cycles = 7;
            break;
        case 0x6a: // ROR
            cpu->a = ror(cpu, cpu->a);
            cycles = 2;
            break;
        case 0x66: // ROR ZP
            {
                uint16_t addr = zero_page(cpu, bus);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, ror(cpu, value));
            }
            cycles = 5;
            break;
        case 0x76: // ROR ZP,X
            {
                uint16_t addr = zero_page_x(cpu, bus);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, ror(cpu, value));
            }
            cycles = 6;
            break;
        case 0x6e: // ROR absolute
            {
                uint16_t addr = absolute(cpu, bus);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, ror(cpu, value));
            }
            cycles = 6;
            break;
        case 0x7e: // ROR absolute,X
            {
                uint16_t addr = absolute_x(cpu, bus, NULL);
                uint8_t value = bus_read(bus, addr);
                bus_write(bus, addr, ror(cpu, value));
            }
            cycles = 7;
            break;
        case 0x40: // RTI
            cpu->p = (bus_read(bus, STACK_BASE + ++cpu->sp) & ~FLAG_B) | FLAG_UNUSED;

            uint8_t rti_lo = bus_read(bus, STACK_BASE + ++cpu->sp);
            uint8_t rti_hi = bus_read(bus, STACK_BASE + ++cpu->sp);

            cpu->pc = (uint16_t) rti_lo | ((uint16_t) rti_hi << 8);
            cycles = 6;
            break;
        case 0x60: // RTS
            uint8_t rts_lo = bus_read(bus, STACK_BASE + ++cpu->sp);
            uint8_t rts_hi = bus_read(bus, STACK_BASE + ++cpu->sp);

            cpu->pc = ((uint16_t) rts_lo | ((uint16_t) rts_hi << 8)) + 1;
            cycles = 6;
            break;
        case 0xE9: // SBC immediate
            sbc(cpu, bus_read(bus, cpu->pc++));
            cycles = 2;
            break;
        case 0xE5: // SBC ZP
            sbc(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0xF5: // SBC ZP,X
            sbc(cpu, bus_read(bus, zero_page_x(cpu, bus)));
            cycles = 4;
            break;
        case 0xED: // SBC absolute
            sbc(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0xFD: // SBC absolute,X
            sbc(cpu, bus_read(bus, absolute_x(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xF9: // SBC absolute,Y
            sbc(cpu, bus_read(bus, absolute_y(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xE1: // SBC (indirect,X)
            sbc(cpu, bus_read(bus, indexed_indirect(cpu, bus)));
            cycles = 6;
            break;
        case 0xF1: // SBC (indirect),Y
            sbc(cpu, bus_read(bus, indirect_indexed(cpu, bus, &crossed)));
            cycles = 5 + (crossed ? 1 : 0);
            break;
        case 0x38: // SEC
            cpu->p |= FLAG_C;
            cycles = 2;
            break;
        case 0xF8: // SED
            cpu->p |= FLAG_D;
            cycles = 2;
            break;
        case 0x78: // SEI
            cpu->p |= FLAG_I;
            cycles = 2;
            break;
        case 0x85: // STA ZP
            bus_write(bus, zero_page(cpu, bus), cpu->a);
            cycles = 3;
            break;
        case 0x95: // STA ZP,X
            bus_write(bus, zero_page_x(cpu, bus), cpu->a);
            cycles = 4;
            break;
        case 0x8D: // STA absolute
            bus_write(bus, absolute(cpu, bus), cpu->a);
            cycles = 4;
            break;
        case 0x9D: // STA absolute,X
            bus_write(bus, absolute_x(cpu, bus, NULL), cpu->a);
            cycles = 5;
            break;
        case 0x99: // STA absolute,Y
            bus_write(bus, absolute_y(cpu, bus, NULL), cpu->a);
            cycles = 5;
            break;
        case 0x81: // STA (indirect,X)
            bus_write(bus, indexed_indirect(cpu, bus), cpu->a);
            cycles = 6;
            break;
        case 0x91: // STA (indirect),Y
            bus_write(bus, indirect_indexed(cpu, bus, NULL), cpu->a);
            cycles = 6;
            break;
        case 0x86: // STX ZP
            bus_write(bus, zero_page(cpu, bus), cpu->x);
            cycles = 3;
            break;
        case 0x96: // STX ZP,Y
            bus_write(bus, zero_page_y(cpu, bus), cpu->x);
            cycles = 4;
            break;
        case 0x8E: // STX absolute
            bus_write(bus, absolute(cpu, bus), cpu->x);
            cycles = 4;
            break;
        case 0x84: // STY ZP
            bus_write(bus, zero_page(cpu, bus), cpu->y);
            cycles = 3;
            break;
        case 0x94: // STY ZP,X
            bus_write(bus, zero_page_x(cpu, bus), cpu->y);
            cycles = 4;
            break;
        case 0x8C: // STY absolute
            bus_write(bus, absolute(cpu, bus), cpu->y);
            cycles = 4;
            break;
        case 0xAA: // TAX
            cpu->x = cpu->a;
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 2;
            break;
        case 0xA8: // TAY
            cpu->y = cpu->a;
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 2;
            break;
        case 0xBA: // TSX
            cpu->x = cpu->sp;
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 2;
            break;
        case 0x8A: // TXA
            cpu->a = cpu->x;
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 2;
            break;
        case 0x9A: // TXS
            cpu->sp = cpu->x;
            cycles = 2;
            break;
        case 0x98: // TYA
            cpu->a = cpu->y;
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 2;
            break;
        default:
            errx(EXIT_FAILURE, "unknown opcode: 0x%02x", opcode);
    }

    return cycles;
}
