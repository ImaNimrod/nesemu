#include <SDL3/SDL.h>

#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bus.h"
#include "cpu.h"
#include "mapper.h"

#define FB_WIDTH        256
#define FB_HEIGHT       240

#define WINDOW_WIDTH    768
#define WINDOW_HEIGHT   720

static uint32_t framebuffer[FB_WIDTH * FB_HEIGHT];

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

    for (size_t i = 0; i < FB_WIDTH * FB_HEIGHT; i++) {
        framebuffer[i] = 0xff0000ff;
    }

    for (;;) {
        // Run an instruction on the CPU (and step the bus with it)
        cpu_run_instruction(&cpu, &bus);

        // TODO: tick PPU 3x for every 1 CPU cycle. This means cpu_run_instruction will need to return number of cycles used for an instruction

        // Render the frame
        if (!SDL_UpdateTexture(texture, NULL, framebuffer, FB_WIDTH * sizeof(uint32_t))) {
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
                        if (pressed) {
                            bus.input1.state |= BUTTON_A;
                        } else {
                            bus.input1.state &= ~BUTTON_A;
                        }
                        break;
                    case SDL_SCANCODE_Z:
                        if (pressed) {
                            bus.input1.state |= BUTTON_B;
                        } else {
                            bus.input1.state &= ~BUTTON_B;
                        }
                        break;
                    case SDL_SCANCODE_A:
                        if (pressed) {
                            bus.input1.state |= BUTTON_SELECT;
                        } else {
                            bus.input1.state &= ~BUTTON_SELECT;
                        }
                        break;
                    case SDL_SCANCODE_S:
                        if (pressed) {
                            bus.input1.state |= BUTTON_START;
                        } else {
                            bus.input1.state &= ~BUTTON_START;
                        }
                        break;
                    case SDL_SCANCODE_UP:
                        if (pressed) {
                            bus.input1.state |= BUTTON_UP;
                        } else {
                            bus.input1.state &= ~BUTTON_UP;
                        }
                        break;
                    case SDL_SCANCODE_DOWN:
                        if (pressed) {
                            bus.input1.state |= BUTTON_DOWN;
                        } else {
                            bus.input1.state &= ~BUTTON_DOWN;
                        }
                        break;
                    case SDL_SCANCODE_LEFT:
                        if (pressed) {
                            bus.input1.state |= BUTTON_LEFT;
                        } else {
                            bus.input1.state &= ~BUTTON_LEFT;
                        }
                        break;
                    case SDL_SCANCODE_RIGHT:
                        if (pressed) {
                            bus.input1.state |= BUTTON_RIGHT;
                        } else {
                            bus.input1.state &= ~BUTTON_RIGHT;
                        }
                        break;
                    default:
                        break;
                }
            }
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
