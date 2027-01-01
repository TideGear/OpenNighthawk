/* OpenNighthawk: what librashader needs to draw inside SDL 3.4.8's Vulkan backend (cmake/SdlBackends.cmake adds this after its types).
 * The game finds the table as the device property "F117.shader.vulkan" and turns RetroArch shaders off when it is missing.
 * Borrowed handles: valid only while the owning device, command buffer or texture lives. No ownership moves. */
static void F117_VulkanDevice(SDL_GPUDevice *device, void *out[5])
{
    VulkanRenderer *r = (VulkanRenderer *)device->driverData;
    out[0] = (void *)r->physicalDevice;
    out[1] = (void *)r->instance;
    out[2] = (void *)r->logicalDevice;
    out[3] = (void *)r->unifiedQueue;
    out[4] = (void *)vkGetInstanceProcAddr;
}
static void *F117_VulkanCommandBuffer(SDL_GPUCommandBuffer *command_buffer)
{
    return (void *)((VulkanCommandBuffer *)command_buffer)->commandBuffer;
}
/* The image now behind a texture (the active one of its cycle). */
static Uint64 F117_VulkanTexture(SDL_GPUTexture *texture)
{
    VulkanTextureContainer *c = (VulkanTextureContainer *)texture;
    return c && c->activeTexture ? (Uint64)c->activeTexture->image : 0;
}
/* A one-level, one-layer texture that SDL keeps ready for sampling: to a colour target and back. */
static void F117_VulkanTarget(SDL_GPUCommandBuffer *command_buffer, SDL_GPUTexture *texture, bool target)
{
    VulkanCommandBuffer *cb = (VulkanCommandBuffer *)command_buffer;
    VulkanTextureContainer *c = (VulkanTextureContainer *)texture;
    if (!c || !c->activeTexture) return;
    VULKAN_INTERNAL_TextureSubresourceMemoryBarrier(cb->renderer, cb,
        target ? VULKAN_TEXTURE_USAGE_MODE_SAMPLER : VULKAN_TEXTURE_USAGE_MODE_COLOR_ATTACHMENT,
        target ? VULKAN_TEXTURE_USAGE_MODE_COLOR_ATTACHMENT : VULKAN_TEXTURE_USAGE_MODE_SAMPLER,
        &c->activeTexture->subresources[0]);
}
static const struct
{
    void (*device)(SDL_GPUDevice *, void *out[5]);
    void *(*command_buffer)(SDL_GPUCommandBuffer *);
    Uint64 (*texture)(SDL_GPUTexture *);
    void (*target)(SDL_GPUCommandBuffer *, SDL_GPUTexture *, bool);
} F117_VulkanBridge = { F117_VulkanDevice, F117_VulkanCommandBuffer, F117_VulkanTexture, F117_VulkanTarget };
