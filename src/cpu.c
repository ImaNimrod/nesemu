#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu.h"

#define FLAG_C          (1 << 0)
#define FLAG_Z          (1 << 1)
#define FLAG_I          (1 << 2)
#define FLAG_D          (1 << 3)
#define FLAG_B          (1 << 4)
#define FLAG_UNUSED     (1 << 5)
#define FLAG_V          (1 << 6)
#define FLAG_N          (1 << 7)

#define STACK_BASE      ((uint16_t) 0x100)

#define NMI_VECTOR      ((uint16_t) 0xfffa)
#define RESET_VECTOR    ((uint16_t) 0xfffc)
#define IRQ_VECTOR      ((uint16_t) 0xfffe)

#define SET_ZERO_FLAG(value) do {       \
    uint8_t v = (uint8_t)(value);       \
    if (v == 0) {                       \
        cpu->p |= FLAG_Z;               \
    } else {                            \
        cpu->p &= (uint8_t)~FLAG_Z;     \
    }                                   \
} while (0)

#define SET_NEGATIVE_FLAG(value) do {   \
    uint8_t v = (uint8_t)(value);       \
    if (v & (UINT8_C(1) << 7)) {        \
        cpu->p |= FLAG_N;               \
    } else {                            \
        cpu->p &= (uint8_t)~FLAG_N;     \
    }                                   \
} while (0)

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
    return bus_read(bus, cpu->pc++);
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
    uint8_t value = bus_read(bus, addr);

    bus_write(bus, addr, value);

    uint8_t result = value - 1;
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
    uint8_t value = bus_read(bus, addr);

    bus_write(bus, addr, value);

    uint8_t result = value + 1;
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

static void cpu_enter_interrupt(struct cpu* cpu, struct bus* bus, uint16_t vector) {
    bus_write(bus, STACK_BASE + cpu->sp--, (uint8_t) (cpu->pc >> 8));
    bus_write(bus, STACK_BASE + cpu->sp--, (uint8_t) cpu->pc);

    bus_write(bus, STACK_BASE + cpu->sp--, (cpu->p & ~FLAG_B) | FLAG_UNUSED);

    cpu->p |= FLAG_I;

    uint8_t lo = bus_read(bus, vector);
    uint8_t hi = bus_read(bus, vector + 1);

    cpu->pc = (uint16_t) (lo | ((uint16_t) hi << 8));
}

void cpu_irq(struct cpu* cpu, struct bus* bus) {
    (void) bus;
    cpu->irq_pending = true;
}

void cpu_nmi(struct cpu* cpu, struct bus* bus) {
    (void) bus;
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
    memset(cpu, 0, sizeof(struct cpu));

    cpu->sp = 0xfd;
    cpu->p = FLAG_I | FLAG_UNUSED;

    uint8_t lo = bus_read(bus, RESET_VECTOR);
    uint8_t hi = bus_read(bus, RESET_VECTOR + 1);

    cpu->pc = (uint16_t)(lo | ((uint16_t)hi << 8));

}

size_t cpu_run_instruction(struct cpu* cpu, struct bus* bus) {
    if (cpu->nmi_pending) {
        cpu->nmi_pending = false;
        cpu_enter_interrupt(cpu, bus, NMI_VECTOR);
        return 7;
    }

    if (cpu->irq_pending && !(cpu->p & FLAG_I)) {
        cpu->irq_pending = false;
        cpu_enter_interrupt(cpu, bus, IRQ_VECTOR);
        return 7;
    }

    bool crossed = false;
    size_t cycles;

    uint16_t opcode_addr = cpu->pc;
    uint8_t opcode = bus_read(bus, cpu->pc++);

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
        case 0x6d: // ADC absolute
            adc(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0x7d: // ADC absolute,X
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
        case 0x2d: // AND absolute
            and(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0x3d: // AND absolute,X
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
        case 0x0a: // ASL accumulator
            cpu->a = asl(cpu, cpu->a);
            cycles = 2;
            break;
        case 0x06: { // ASL ZP
            uint16_t addr = zero_page(cpu, bus);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, asl(cpu, value));
            cycles = 5;
            break;
        }
        case 0x16: { // ASL ZP,X
            uint16_t addr = zero_page_x(cpu, bus);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, asl(cpu, value));
            cycles = 6;
            break;
        }
        case 0x0e: { // ASL absolute
            uint16_t addr = absolute(cpu, bus);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, asl(cpu, value));
            cycles = 6;
            break;
        }
        case 0x1e: { // ASL absolute,X
            uint16_t addr = absolute_x(cpu, bus, NULL);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, asl(cpu, value));
            cycles = 7;
            break;
        }
        case 0x90: // BCC relative
            cycles = branch(cpu, bus, FLAG_C, false);
            break;
        case 0xb0: // BCS relative
            cycles = branch(cpu, bus, FLAG_C, true);
            break;
        case 0xf0: // BEQ relative
            cycles = branch(cpu, bus, FLAG_Z, true);
            break;
        case 0x24: // BIT ZP
            bit(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0x2c: // BIT absolute
            bit(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0x30: // BMI relative
            cycles = branch(cpu, bus, FLAG_N, true);
            break;
        case 0xd0: // BNE relative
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
        case 0xd8: // CLD
            cpu->p &= ~FLAG_D;
            cycles = 2;
            break;
        case 0x58: // CLI
            cpu->p &= ~FLAG_I;
            cycles = 2;
            break;
        case 0xb8: // CLV
            cpu->p &= ~FLAG_V;
            cycles = 2;
            break;
        case 0xc9: // CMP immediate
            cmp(cpu, bus_read(bus, cpu->pc++));
            cycles = 2;
            break;
        case 0xc5: // CMP ZP
            cmp(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0xd5: // CMP ZP,X
            cmp(cpu, bus_read(bus, zero_page_x(cpu, bus)));
            cycles = 4;
            break;
        case 0xcd: // CMP absolute
            cmp(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0xdd: // CMP absolute,X
            cmp(cpu, bus_read(bus, absolute_x(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xd9: // CMP absolute,Y
            cmp(cpu, bus_read(bus, absolute_y(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xc1: // CMP (indirect,X)
            cmp(cpu, bus_read(bus, indexed_indirect(cpu, bus)));
            cycles = 6;
            break;
        case 0xd1: // CMP (indirect),Y
            cmp(cpu, bus_read(bus, indirect_indexed(cpu, bus, &crossed)));
            cycles = 5 + (crossed ? 1 : 0);
            break;
        case 0xe0: // CPX immediate
            cpx(cpu, bus_read(bus, cpu->pc++));
            cycles = 2;
            break;
        case 0xe4: // CPX ZP
            cpx(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0xec: // CPX absolute
            cpx(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0xc0: // CPY immediate
            cpy(cpu, bus_read(bus, cpu->pc++));
            cycles = 2;
            break;
        case 0xc4: // CPY ZP
            cpy(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0xcc: // CPY absolute
            cpy(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0xc6: // DEC ZP
            dec(cpu, bus, zero_page(cpu, bus));
            cycles = 5;
            break;
        case 0xd6: // DEC ZP,X
            dec(cpu, bus, zero_page_x(cpu, bus));
            cycles = 6;
            break;
        case 0xce: // DEC absolute
            dec(cpu, bus, absolute(cpu, bus));
            cycles = 6;
            break;
        case 0xde: // DEC absolute,x
            dec(cpu, bus, absolute_x(cpu, bus, NULL));
            cycles = 7;
            break;
        case 0xca: // DEX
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
        case 0x4d: // EOR absolute
            eor(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0x5d: // EOR absolute,X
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
        case 0xe6: // INC ZP
            inc(cpu, bus, zero_page(cpu, bus));
            cycles = 5;
            break;
        case 0xf6: // INC ZP,X
            inc(cpu, bus, zero_page_x(cpu, bus));
            cycles = 6;
            break;
        case 0xee: // INC absolute
            inc(cpu, bus, absolute(cpu, bus));
            cycles = 6;
            break;
        case 0xfe: // INC absolute,x
            inc(cpu, bus, absolute_x(cpu, bus, NULL));
            cycles = 7;
            break;
        case 0xe8: // INX
            cpu->x++;
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 2;
            break;
        case 0xc8: // INY
            cpu->y++;
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 2;
            break;
        case 0x4c: // JMP absolute
            cpu->pc = absolute(cpu, bus);
            cycles = 3;
            break;
        case 0x6c: { // JMP indirect
            uint16_t ptr = bus_read(bus, cpu->pc++);
            ptr |= (uint16_t)bus_read(bus, cpu->pc++) << 8;

            uint8_t lo = bus_read(bus, ptr);

            uint16_t hi_addr;
            if ((ptr & 0x00ff) == 0x00ff) {
                hi_addr = ptr & 0xff00;
            } else {
                hi_addr = ptr + 1;
            }

            uint8_t hi = bus_read(bus, hi_addr);

            cpu->pc = (uint16_t) lo | ((uint16_t) hi << 8);
            cycles = 5;
            break;
        }
        case 0x20: { // JSR absolute
            uint16_t target = absolute(cpu, bus);

            uint16_t return_addr = cpu->pc - 1;
            bus_write(bus, STACK_BASE + cpu->sp--, return_addr >> 8);
            bus_write(bus, STACK_BASE + cpu->sp--, return_addr & 0xff);

            cpu->pc = target;
            cycles = 6;
            break;
        }
        case 0xa9: // LDA immediate
            cpu->a = bus_read(bus, cpu->pc++);
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 2;
            break;
        case 0xa5: // LDA ZP
            cpu->a = bus_read(bus, zero_page(cpu, bus));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 3;
            break;
        case 0xb5: // LDA ZP
            cpu->a = bus_read(bus, zero_page_x(cpu, bus));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 4;
            break;
        case 0xad: // LDA absolute
            cpu->a = bus_read(bus, absolute(cpu, bus));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 4;
            break;
        case 0xbd: // LDA absolute,X
            cpu->a = bus_read(bus, absolute_x(cpu, bus, &crossed));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xb9: // LDA absolute,Y
            cpu->a = bus_read(bus, absolute_y(cpu, bus, &crossed));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xa1: // LDA (indirect,X)
            cpu->a = bus_read(bus, indexed_indirect(cpu, bus));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 6;
            break;
        case 0xb1: // LDA (indirect), Y
            cpu->a = bus_read(bus, indirect_indexed(cpu, bus, &crossed));
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 5 + (crossed ? 1 : 0);
            break;
        case 0xa2: // LDX immediate
            cpu->x = bus_read(bus, cpu->pc++);
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 2;
            break;
        case 0xa6: // LDX ZP
            cpu->x = bus_read(bus, zero_page(cpu, bus));
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 3;
            break;
        case 0xb6: // LDX ZP,Y
            cpu->x = bus_read(bus, zero_page_y(cpu, bus));
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 4;
            break;
        case 0xae: // LDX absolute
            cpu->x = bus_read(bus, absolute(cpu, bus));
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 4;
            break;
        case 0xbe: // LDX absolute,y
            cpu->x = bus_read(bus, absolute_y(cpu, bus, &crossed));
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xa0: // LDY immediate
            cpu->y = bus_read(bus, cpu->pc++);
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 2;
            break;
        case 0xa4: // LDY ZP
            cpu->y = bus_read(bus, zero_page(cpu, bus));
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 3;
            break;
        case 0xb4: // LDY ZP,X
            cpu->y = bus_read(bus, zero_page_x(cpu, bus));
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 4;
            break;
        case 0xac: // LDY absolute
            cpu->y = bus_read(bus, absolute(cpu, bus));
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 4;
            break;
        case 0xbc: // LDY absolute,X
            cpu->y = bus_read(bus, absolute_x(cpu, bus, &crossed));
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0x4a: // LSR accumulator
            cpu->a = lsr(cpu, cpu->a);
            cycles = 2;
            break;
        case 0x46: { // LSR ZP
            uint16_t addr = zero_page(cpu, bus);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, lsr(cpu, value));
            cycles = 5;
            break;
        }
        case 0x56: { // LSR ZP,X
            uint16_t addr = zero_page_x(cpu, bus);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, lsr(cpu, value));
            cycles = 6;
            break;
        }
        case 0x4e: { // LSR absolute
            uint16_t addr = absolute(cpu, bus);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, lsr(cpu, value));
            cycles = 6;
            break;
        }
        case 0x5e: { // LSR absolute,X
            uint16_t addr = absolute_x(cpu, bus, NULL);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, lsr(cpu, value));
            cycles = 7;
            break;
        }
        // Implied NOPs
        case 0x1a:
        case 0x3a:
        case 0x5a:
        case 0x7a:
        case 0xda:
        case 0xea:
        case 0xfa:
            cycles = 2;
            break;
        // Immediate NOPs
        case 0x80:
        case 0x82:
        case 0x89:
        case 0xc2:
        case 0xe2:
            (void) bus_read(bus, cpu->pc++);
            cycles = 2;
            break;
        // Zero-page,X NOPs
        case 0x14:
        case 0x34:
        case 0x54:
        case 0x74:
        case 0xd4:
        case 0xf4: {
            uint16_t addr = zero_page_x(cpu, bus);
            (void) bus_read(bus, addr);
            cycles = 4;
            break;
        }
        // Zero-page NOPs
        case 0x04:
        case 0x44:
        case 0x64: {
            uint16_t addr = zero_page(cpu, bus);
            (void) bus_read(bus, addr);
            cycles = 3;
            break;
        }
        // Absolute NOP
        case 0x0c: {
            uint16_t addr = absolute(cpu, bus);
            (void)bus_read(bus, addr);
            cycles = 4;
            break;
        }
        // Absolute,X NOPs
        case 0x1c:
        case 0x3c:
        case 0x5c:
        case 0x7c:
        case 0xdc:
        case 0xfc: {
            uint16_t addr = absolute_x(cpu, bus, &crossed);
            (void) bus_read(bus, addr);
            cycles = 4 + (crossed ? 1 : 0);
            break;
        }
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
        case 0x0d: // ORA absolute
            ora(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0x1d: // ORA absolute,X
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
        case 0x26: { // ROL ZP
            uint16_t addr = zero_page(cpu, bus);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, rol(cpu, value));
            cycles = 5;
            break;
        }
        case 0x36: { // ROL ZP,X
            uint16_t addr = zero_page_x(cpu, bus);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, rol(cpu, value));
            cycles = 6;
            break;
        }
        case 0x2e: { // ROL absolute
            uint16_t addr = absolute(cpu, bus);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, rol(cpu, value));
            cycles = 6;
            break;
        }
        case 0x3e: { // ROL absolute,X
            uint16_t addr = absolute_x(cpu, bus, NULL);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, rol(cpu, value));
            cycles = 7;
            break;
        }
        case 0x6a: // ROR
            cpu->a = ror(cpu, cpu->a);
            cycles = 2;
            break;
        case 0x66: { // ROR ZP
            uint16_t addr = zero_page(cpu, bus);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, ror(cpu, value));
            cycles = 5;
            break;
        }
        case 0x76: { // ROR ZP,X
            uint16_t addr = zero_page_x(cpu, bus);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, ror(cpu, value));
            cycles = 6;
            break;
        }
        case 0x6e: { // ROR absolute
            uint16_t addr = absolute(cpu, bus);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, ror(cpu, value));
            cycles = 6;
            break;
        }
        case 0x7e: { // ROR absolute,X
            uint16_t addr = absolute_x(cpu, bus, NULL);
            uint8_t value = bus_read(bus, addr);
            bus_write(bus, addr, ror(cpu, value));
            cycles = 7;
            break;
        }
        case 0x40: { // RTI
            uint8_t status = bus_read(bus, STACK_BASE + ++cpu->sp);
            uint8_t lo = bus_read(bus, STACK_BASE + ++cpu->sp);
            uint8_t hi = bus_read(bus, STACK_BASE + ++cpu->sp);

            cpu->p = (status & ~FLAG_B) | FLAG_UNUSED;
            cpu->pc = (uint16_t)(lo | ((uint16_t)hi << 8));

            cycles = 6;
            break;
        }
        case 0x60: // RTS
            uint8_t rts_lo = bus_read(bus, STACK_BASE + ++cpu->sp);
            uint8_t rts_hi = bus_read(bus, STACK_BASE + ++cpu->sp);

            cpu->pc = ((uint16_t) rts_lo | ((uint16_t) rts_hi << 8)) + 1;
            cycles = 6;
            break;
        case 0xe9: // SBC immediate
            sbc(cpu, bus_read(bus, cpu->pc++));
            cycles = 2;
            break;
        case 0xe5: // SBC ZP
            sbc(cpu, bus_read(bus, zero_page(cpu, bus)));
            cycles = 3;
            break;
        case 0xf5: // SBC ZP,X
            sbc(cpu, bus_read(bus, zero_page_x(cpu, bus)));
            cycles = 4;
            break;
        case 0xed: // SBC absolute
            sbc(cpu, bus_read(bus, absolute(cpu, bus)));
            cycles = 4;
            break;
        case 0xfd: // SBC absolute,X
            sbc(cpu, bus_read(bus, absolute_x(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xf9: // SBC absolute,Y
            sbc(cpu, bus_read(bus, absolute_y(cpu, bus, &crossed)));
            cycles = 4 + (crossed ? 1 : 0);
            break;
        case 0xe1: // SBC (indirect,X)
            sbc(cpu, bus_read(bus, indexed_indirect(cpu, bus)));
            cycles = 6;
            break;
        case 0xf1: // SBC (indirect),Y
            sbc(cpu, bus_read(bus, indirect_indexed(cpu, bus, &crossed)));
            cycles = 5 + (crossed ? 1 : 0);
            break;
        case 0x38: // SEC
            cpu->p |= FLAG_C;
            cycles = 2;
            break;
        case 0xf8: // SED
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
        case 0x8d: // STA absolute
            bus_write(bus, absolute(cpu, bus), cpu->a);
            cycles = 4;
            break;
        case 0x9d: // STA absolute,X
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
        case 0x8e: // STX absolute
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
        case 0x8c: // STY absolute
            bus_write(bus, absolute(cpu, bus), cpu->y);
            cycles = 4;
            break;
        case 0xaa: // TAX
            cpu->x = cpu->a;
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 2;
            break;
        case 0xa8: // TAY
            cpu->y = cpu->a;
            SET_ZERO_FLAG(cpu->y);
            SET_NEGATIVE_FLAG(cpu->y);
            cycles = 2;
            break;
        case 0xba: // TSX
            cpu->x = cpu->sp;
            SET_ZERO_FLAG(cpu->x);
            SET_NEGATIVE_FLAG(cpu->x);
            cycles = 2;
            break;
        case 0x8a: // TXA
            cpu->a = cpu->x;
            SET_ZERO_FLAG(cpu->a);
            SET_NEGATIVE_FLAG(cpu->a);
            cycles = 2;
            break;
        case 0x9a: // TXS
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
            errx(EXIT_FAILURE, "unknown opcode 0x%02x at PC $%04x", opcode, opcode_addr);
    }

    return cycles;
}
