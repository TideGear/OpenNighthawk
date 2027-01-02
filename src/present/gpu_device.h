/* gpu_device.h - the graphics card's device and its programs, one place for every system (docs/porting.md).
 *
 * The programs (the .hlsl files of src/present/gpu) come from the same source for all three: DXIL for Direct3D 12, SPIR-V for Vulkan and Metal's own
 * language (tools/make_metal.py). Which one is loaded follows from the device. Windows uses Direct3D 12, macOS Metal, every other system Vulkan. SDL's own SDL_GPU_DRIVER=vulkan chooses Vulkan on
 * Windows too, where a build with the SPIR-V programs beside it has them (F117R_SPIRV): that is how the two are compared picture by picture. */
#ifndef F117R_GPU_DEVICE_H
#define F117R_GPU_DEVICE_H
#include <stddef.h>
#include <SDL3/SDL.h>

/* 1 when this run uses Vulkan. */
int gpu_device_vulkan(void);
/* A device for the compositor and SDL's renderer, or NULL (SDL_GetError says why). */
SDL_GPUDevice *gpu_device_open(void);
/* The device to hand to SDL_CreateGPURenderer: NULL for Direct3D 12 and Metal, where SDL's renderer opens its own as it always did.
 * *failed is set when a device was needed and could not be opened. */
SDL_GPUDevice *gpu_device_for_renderer(int *failed);
/* 1 when the device is no card but the system's stand-in, which draws with the processor (stand_in.h): the compositor leaves it alone. F117_GPU_STAND_IN=1 (test) uses it. */
int gpu_device_stand_in(SDL_GPUDevice *dev);
/* Loads DIR/NAME.dxil, .spv or .msl, whichever the device takes; free it with SDL_free. NULL when it is missing. */
void *gpu_program_load(SDL_GPUDevice *dev, const char *dir, const char *name, size_t *size, SDL_GPUShaderFormat *format);
/* A program's starting function as that format names it: "main" is not a name Metal allows. */
const char *gpu_program_entry(SDL_GPUShaderFormat format, const char *entry);

#endif
