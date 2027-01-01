/* OpenNighthawk: one picture in flight that holds, for Vulkan (the Direct3D 12 one is tools/sdl-one-frame.inc). A Vulkan fence says that a picture is
 * drawn, not that it is on the screen, so finished pictures could still queue up behind the display. Where the driver has VK_KHR_present_wait, wait
 * until the last picture is on the screen before the next one is begun. A window that is covered or minimised may never show its picture: the wait
 * ends after 100 ms, and after three such waits it rests for two seconds. F117_SDL_TWO_FRAMES=1 restores SDL's own. */
static bool F117_PresentWaitWanted(void)
{
    static int two = -1;
    if (two < 0) two = SDL_getenv("F117_SDL_TWO_FRAMES") != NULL;
    return !two;
}
static void F117_WaitForPresent(VulkanRenderer *renderer, WindowData *windowData)
{
    const Uint64 id = windowData->f117PresentId;
    windowData->f117PresentId = 0;      /* each picture is waited for once */
    if (!renderer->f117WaitForPresent || !id || windowData->presentMode != SDL_GPU_PRESENTMODE_VSYNC ||
        windowData->swapchain != windowData->f117PresentSwapchain || windowData->needsSwapchainRecreate) {
        return;
    }
    if (SDL_GetTicks() < windowData->f117PresentRest) return;
    if (renderer->f117WaitForPresent(renderer->logicalDevice, windowData->swapchain, id, 100000000ull) != VK_TIMEOUT) {
        windowData->f117PresentLate = 0;
    } else if (++windowData->f117PresentLate >= 3) {
        windowData->f117PresentLate = 0;
        windowData->f117PresentRest = SDL_GetTicks() + 2000;
    }
}
