/* OpenNighthawk: one frame in flight that holds (R101 latency, 19 Dec 2026). SDL's GPU renderer asks for one frame in
 * flight, but this backend keeps one fence per swapchain buffer and has at least two buffers, so two frames could still
 * queue. With fewer frames allowed than buffers, also wait for the newest presented frame before taking the next
 * swapchain image. Measured visibly at 4K/60: present to display 49 -> 32 ms. F117_SDL_TWO_FRAMES=1 restores SDL's own. */
static bool D3D12_INTERNAL_WaitNewestFrame(D3D12Renderer *renderer, D3D12WindowData *windowData)
{
    static int two = -1;
    if (two < 0) two = SDL_getenv("F117_SDL_TWO_FRAMES") != NULL;
    if (two || renderer->allowedFramesInFlight >= windowData->swapchainTextureCount) return true;
    Uint32 newest = (windowData->frameCounter + windowData->swapchainTextureCount - 1) % windowData->swapchainTextureCount;
    if (windowData->inFlightFences[newest] == NULL) return true;
    return D3D12_WaitForFences((SDL_GPURenderer *)renderer, true, &windowData->inFlightFences[newest], 1);
}

