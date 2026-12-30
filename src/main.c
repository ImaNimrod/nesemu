#include <SDL3/SDL.h>

#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bus.h"
#include "cpu.h"
#include "mapper.h"

#define WINDOW_WIDTH    768
#define WINDOW_HEIGHT   720

static void run_cpu_cycles(struct cpu* cpu, struct bus* bus, size_t cycles) {
    while (cycles--) {
        bus_tick(bus);
        bus_tick(bus);
        bus_tick(bus);
        bus->cpu_cycles++;
    }

    if (bus->dma_pending) {
        uint16_t base = (uint16_t)bus->dma_page << 8;
        size_t stall_cycles = 1 + (bus->cpu_cycles & 1);
        bus->dma_pending = false;

        for (size_t i = 0; i < stall_cycles; i++) {
            bus_tick(bus);
            bus_tick(bus);
            bus_tick(bus);
            bus->cpu_cycles++;
        }

        for (uint16_t i = 0; i < 256; i++) {
            ppu_write_oamdata(&bus->ppu, bus_read(bus, base + i));
            for (int cycle = 0; cycle < 2; cycle++) {
                bus_tick(bus);
                bus_tick(bus);
                bus_tick(bus);
                bus->cpu_cycles++;
            }
        }
    }

    if (bus->ppu.nmi) {
        bus->ppu.nmi = false;
        cpu_nmi(cpu, bus);
    }
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        errx(EXIT_FAILURE, "missing rom file");
    }

    const char* rom_file = argv[1];

    FILE* fp = fopen(rom_file, "rb");
    if (!fp) {
        err(EXIT_FAILURE, "%s", rom_file);
    }

    struct mapper* mapper;
    if (!mapper_load_from_rom_file(fp, &mapper)) {
        fclose(fp);
        errx(EXIT_FAILURE, "mapper_load_from_rom_file");
    }

    fclose(fp);

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        errx(EXIT_FAILURE, "SDL_Init: %s", SDL_GetError());
    }

    SDL_Window* window = SDL_CreateWindow("NES Emulator", WINDOW_WIDTH, WINDOW_HEIGHT, 0);
    if (!window) {
        errx(EXIT_FAILURE, "SDL_CreateWindow: %s", SDL_GetError());
    }

    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);
    if (!renderer) {
        errx(EXIT_FAILURE, "SDL_CreateRenderer: %s", SDL_GetError());
    }

    SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_STREAMING, FB_WIDTH, FB_HEIGHT);
    if (!texture) {
        errx(EXIT_FAILURE, "SDL_CreateTexture: %s", SDL_GetError());
    }

    if (!SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST)) {
        errx(EXIT_FAILURE, "SDL_SetTextureScaleMode: %s", SDL_GetError());
    }

    struct bus bus;
    bus_init(&bus, mapper);

    struct cpu cpu;
    cpu_reset(&cpu, &bus);

    const uint64_t freq = SDL_GetPerformanceFrequency();
    uint64_t next_frame = SDL_GetPerformanceCounter();

    for (;;) {
        while (!bus.ppu.frame_ready) {
            size_t cycles = cpu_run_instruction(&cpu, &bus);
            run_cpu_cycles(&cpu, &bus, cycles);
        }

        bus.ppu.frame_ready = false;

        // Render the frame
        if (!SDL_UpdateTexture(texture, NULL, bus.ppu.framebuffer, FB_WIDTH * sizeof(uint32_t))) {
            errx(EXIT_FAILURE, "SDL_UpdateTexture: %s", SDL_GetError());
        }

        if (!SDL_RenderClear(renderer)) {
            errx(EXIT_FAILURE, "SDL_RenderClear: %s", SDL_GetError());
        }

        if (!SDL_RenderTexture(renderer, texture, NULL, NULL)) {
            errx(EXIT_FAILURE, "SDL_RenderTexture: %s", SDL_GetError());
        }

        if (!SDL_RenderPresent(renderer)) {
            errx(EXIT_FAILURE, "SDL_RenderPresent: %s", SDL_GetError());
        }

        // Handle input
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                goto quit;
            }

            if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) {
                goto quit;
            }

            if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) {
                bool pressed = event.type == SDL_EVENT_KEY_DOWN;

                switch (event.key.scancode) {
                    case SDL_SCANCODE_X:
                        input_update(&bus.input1, BUTTON_A, pressed);
                        break;
                    case SDL_SCANCODE_Z:
                        input_update(&bus.input1, BUTTON_B, pressed);
                        break;
                    case SDL_SCANCODE_A:
                        input_update(&bus.input1, BUTTON_SELECT, pressed);
                        break;
                    case SDL_SCANCODE_S:
                        input_update(&bus.input1, BUTTON_START, pressed);
                        break;
                    case SDL_SCANCODE_UP:
                        input_update(&bus.input1, BUTTON_UP, pressed);
                        break;
                    case SDL_SCANCODE_DOWN:
                        input_update(&bus.input1, BUTTON_DOWN, pressed);
                        break;
                    case SDL_SCANCODE_LEFT:
                        input_update(&bus.input1, BUTTON_LEFT, pressed);
                        break;
                    case SDL_SCANCODE_RIGHT:
                        input_update(&bus.input1, BUTTON_RIGHT, pressed);
                        break;
                    default:
                        break;
                }
            }
        }

        next_frame += freq / 60.0988;

        uint64_t now = SDL_GetPerformanceCounter();
        if (now < next_frame) {
            uint64_t remaining = next_frame - now;

            if (remaining > freq / 1000) {
                SDL_Delay((Uint32)((remaining - freq / 1000) * 1000 / freq));
            }

            while (SDL_GetPerformanceCounter() < next_frame) {
                __builtin_ia32_pause();
            };
        } else {
            next_frame = now;
        }
    }

quit:

    mapper_free(mapper);

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();

    return EXIT_SUCCESS;
}
