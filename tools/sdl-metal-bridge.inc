/* OpenNighthawk: what librashader needs to draw inside SDL 3.4.8's Metal backend (cmake/SdlBackends.cmake adds this after its types).
 * The game finds the table as the device property "F117.shader.metal" and turns RetroArch shaders off when it is missing.
 * Borrowed objects: valid only while the owning device, command buffer or texture lives. No ownership moves. */
static void *F117_MetalQueue(SDL_GPUDevice *device)
{
    return (__bridge void *)((MetalRenderer *)device->driverData)->queue;
}
static void *F117_MetalCommandBuffer(SDL_GPUCommandBuffer *command_buffer)
{
    return (__bridge void *)((MetalCommandBuffer *)command_buffer)->handle;
}
static void *F117_MetalTexture(SDL_GPUTexture *texture)
{
    MetalTextureContainer *c = (MetalTextureContainer *)texture;
    return c && c->activeTexture ? (__bridge void *)c->activeTexture->handle : NULL;
}
static const struct
{
    void *(*queue)(SDL_GPUDevice *);
    void *(*command_buffer)(SDL_GPUCommandBuffer *);
    void *(*texture)(SDL_GPUTexture *);
} F117_MetalBridge = { F117_MetalQueue, F117_MetalCommandBuffer, F117_MetalTexture };

