/* RetroArch shader bridge: appended to SDL 3.4.8's Direct3D 12 backend (cmake/GpuTimestamps.cmake), after its types.
 * It hands librashader the native objects behind SDL GPU handles; the game looks the exports up at run time and
 * turns the feature off when they are missing (a system SDL, another SDL version, or a non-D3D12 device).
 * Borrowed pointers: valid only while the owning device, command buffer or texture lives. No ownership moves.
 * The caller must check SDL_GetGPUDeviceDriver(device) is "direct3d12". */
__declspec(dllexport) void *F117_ShaderDevice(SDL_GPUDevice *device)
{
    return device ? ((D3D12Renderer *)device->driverData)->device : NULL;
}
__declspec(dllexport) void *F117_ShaderCommandList(SDL_GPUCommandBuffer *command_buffer)
{
    return command_buffer ? ((D3D12CommandBuffer *)command_buffer)->graphicsCommandList : NULL;
}
/* The resource now behind a texture (the active one of its cycle). */
__declspec(dllexport) void *F117_ShaderTexture(SDL_GPUTexture *texture)
{
    D3D12TextureContainer *c = (D3D12TextureContainer *)texture;
    return c && c->activeTexture ? c->activeTexture->resource : NULL;
}
/* A whole-resource state change recorded on the command buffer's list (states are D3D12_RESOURCE_STATES values). */
__declspec(dllexport) void F117_ShaderBarrier(SDL_GPUCommandBuffer *command_buffer, SDL_GPUTexture *texture, unsigned before, unsigned after)
{
    D3D12TextureContainer *c = (D3D12TextureContainer *)texture;
    if (!command_buffer || !c || !c->activeTexture || before == after) return;
    D3D12_RESOURCE_BARRIER b;
    SDL_zero(b);
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    b.Transition.pResource = c->activeTexture->resource;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = (D3D12_RESOURCE_STATES)before;
    b.Transition.StateAfter = (D3D12_RESOURCE_STATES)after;
    ID3D12GraphicsCommandList_ResourceBarrier(((D3D12CommandBuffer *)command_buffer)->graphicsCommandList, 1, &b);
}
