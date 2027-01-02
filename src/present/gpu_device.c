/* gpu_device.c - see gpu_device.h. */
#include "gpu_device.h"
#include "stand_in.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int gpu_device_vulkan(void)
{
    const char *name = SDL_GetHint(SDL_HINT_GPU_DRIVER);        /* also the environment variable SDL_GPU_DRIVER */
#if defined(_WIN32) || defined(__APPLE__)
    return name && !SDL_strcasecmp(name, "vulkan");
#else
    return !name || !SDL_strcasecmp(name, "vulkan");
#endif
}

/* VkPhysicalDeviceFeatures: 55 switches of 32 bits whose order the Vulkan specification fixes. The exact programs work in 64-bit whole numbers and
 * doubles, which a Vulkan device has only when they are asked for. */
enum { VK_FEATURES = 55, VK_SHADER_FLOAT64 = 39, VK_SHADER_INT64 = 40 };

static SDL_GPUDevice *open_vulkan(int int64, int float64)
{
    uint32_t features[VK_FEATURES];
    memset(features, 0, sizeof features);
    features[VK_SHADER_INT64] = (uint32_t)int64;
    features[VK_SHADER_FLOAT64] = (uint32_t)float64;
    SDL_GPUVulkanOptions options;
    memset(&options, 0, sizeof options);
    options.vulkan_api_version = 1u << 22;                      /* VK_API_VERSION_1_0, what SDL itself asks for */
    options.vulkan_10_physical_device_features = features;
    const SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetStringProperty(p, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, "vulkan");
    SDL_SetBooleanProperty(p, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, SDL_GetHintBoolean(SDL_HINT_RENDER_GPU_DEBUG, false));
    /* features nothing here uses, as SDL's own renderer leaves them out; clamping the depth is used (hw_init) */
    SDL_SetBooleanProperty(p, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN, false);
    SDL_SetBooleanProperty(p, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_INDIRECT_DRAW_FIRST_INSTANCE_BOOLEAN, false);
    SDL_SetBooleanProperty(p, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_ANISOTROPY_BOOLEAN, false);
    SDL_SetPointerProperty(p, SDL_PROP_GPU_DEVICE_CREATE_VULKAN_OPTIONS_POINTER, &options);
    SDL_GPUDevice *dev = SDL_CreateGPUDeviceWithProperties(p);
    SDL_DestroyProperties(p);
    return dev;
}

SDL_GPUDevice *gpu_device_open(void)
{
    if (!gpu_device_vulkan()) return SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL, false, NULL);
    SDL_GPUDevice *dev = open_vulkan(1, 1);
    if (dev) return dev;
    dev = open_vulkan(1, 0);                                    /* some cards have no doubles: hardware drawing does not need them */
    if (dev) { fprintf(stderr, "[gpu] this card has no 64-bit fractions: hardware drawing only\n"); return dev; }
    dev = open_vulkan(0, 0);
    if (dev) fprintf(stderr, "[gpu] this card has no 64-bit numbers: hardware drawing only\n");
    else fprintf(stderr, "[gpu] Vulkan does not work here: %s\n", SDL_GetError());
    return dev;
}

SDL_GPUDevice *gpu_device_for_renderer(int *failed)
{
    *failed = 0;
    if (!gpu_device_vulkan()) return NULL;
    SDL_GPUDevice *dev = gpu_device_open();
    *failed = dev == NULL;
    return dev;
}

int gpu_device_stand_in(SDL_GPUDevice *dev)
{
    const char *use = getenv("F117_GPU_STAND_IN"), *name = dev ? SDL_GetStringProperty(SDL_GetGPUDeviceProperties(dev), SDL_PROP_GPU_DEVICE_NAME_STRING, NULL) : NULL;
    if (!stand_in_name(name) || (use && atoi(use))) return 0;
    fprintf(stderr, "[gpu] \"%s\" is no graphics card: the processor draws the picture\n", name);
    return 1;
}

void *gpu_program_load(SDL_GPUDevice *dev, const char *dir, const char *name, size_t *size, SDL_GPUShaderFormat *format)
{
    const SDL_GPUShaderFormat takes = SDL_GetGPUShaderFormats(dev);
    *format = takes & SDL_GPU_SHADERFORMAT_DXIL ? SDL_GPU_SHADERFORMAT_DXIL : takes & SDL_GPU_SHADERFORMAT_MSL ? SDL_GPU_SHADERFORMAT_MSL : SDL_GPU_SHADERFORMAT_SPIRV;
    char path[1024];
    snprintf(path, sizeof path, "%s/%s.%s", dir ? dir : ".", name, *format == SDL_GPU_SHADERFORMAT_DXIL ? "dxil" : *format == SDL_GPU_SHADERFORMAT_MSL ? "msl" : "spv");
    return SDL_LoadFile(path, size);
}

const char *gpu_program_entry(SDL_GPUShaderFormat format, const char *entry)
{
    return format == SDL_GPU_SHADERFORMAT_MSL && !strcmp(entry, "main") ? "main0" : entry;
}
