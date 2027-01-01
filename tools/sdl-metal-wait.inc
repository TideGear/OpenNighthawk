/* OpenNighthawk: one picture in flight that holds, for Metal (see tools/sdl-vulkan-wait.inc): Metal says when a picture is on the screen, and the next
 * one waits for that. A covered window may never say so: the wait ends after 100 ms, and after three such waits it rests for two seconds. */
static bool F117_PresentWaitWanted(void)
{
    static int two = -1;
    if (two < 0) two = SDL_getenv("F117_SDL_TWO_FRAMES") != NULL;
    return !two;
}
static void F117_NotePresent(MetalWindowData *windowData)
{
#ifdef SDL_PLATFORM_MACOS
    if (windowData->drawable == nil || windowData->presentMode != SDL_GPU_PRESENTMODE_VSYNC || !F117_PresentWaitWanted()) return;
    if (@available(macOS 10.15.4, *)) {
        if (windowData->f117Shown == nil) windowData->f117Shown = dispatch_semaphore_create(0);
        dispatch_semaphore_t shown = windowData->f117Shown;
        [windowData->drawable addPresentedHandler:^(id<MTLDrawable> drawable) {
          (void)drawable;
          dispatch_semaphore_signal(shown);
        }];
        windowData->f117Queued += 1;
    }
#else
    (void)windowData;
#endif
}
static void F117_WaitForPresent(MetalWindowData *windowData)
{
    if (windowData->f117Shown == nil) return;
    const bool rest = SDL_GetTicks() < windowData->f117PresentRest;
    while (windowData->f117Queued > 0) {
        if (dispatch_semaphore_wait(windowData->f117Shown, rest ? DISPATCH_TIME_NOW : dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC)) == 0) {
            windowData->f117Queued -= 1;
            windowData->f117PresentLate = 0;
            continue;
        }
        if (rest) return;
        /* what these pictures still say later goes to the old counter */
        windowData->f117Shown = nil;
        windowData->f117Queued = 0;
        if (++windowData->f117PresentLate >= 3) {
            windowData->f117PresentLate = 0;
            windowData->f117PresentRest = SDL_GetTicks() + 2000;
        }
        return;
    }
}

