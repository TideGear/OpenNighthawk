# Extensions to the pinned fetched SDL's Vulkan and Metal backends, as cmake/GpuTimestamps.cmake has them for Direct3D 12:
#  - the RetroArch shader bridge (tools/sdl-vulkan-bridge.inc, tools/sdl-metal-bridge.inc), so librashader can draw with SDL's device;
#  - one picture in flight that holds (tools/sdl-vulkan-wait.inc, tools/sdl-metal-wait.inc; F117_SDL_ONE_FRAME).
# Another SDL source is left as it is: the game then runs without RetroArch shaders and with SDL's own display delay.
function(f117_sdl_replace text anchor with)
  string(FIND "${${text}}" "${anchor}" first)
  string(FIND "${${text}}" "${anchor}" last REVERSE)
  if(first LESS 0 OR NOT first EQUAL last)
    message(FATAL_ERROR "SDL backend source: expected exactly one of:\n${anchor}")
  endif()
  string(REPLACE "${anchor}" "${with}" changed "${${text}}")
  set(${text} "${changed}" PARENT_SCOPE)
endfunction()
function(f117_sdl_read out name)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/tools/${name}")
  file(READ "${CMAKE_SOURCE_DIR}/tools/${name}" t)
  string(REPLACE "\r\n" "\n" t "${t}")
  set(${out} "${t}" PARENT_SCOPE)
endfunction()
# The backend's text in `out` when it is the pinned source and part of SDL3-shared, else empty.
function(f117_sdl_backend out file hash)
  set(${out} "" PARENT_SCOPE)
  get_target_property(sources SDL3-shared SOURCES)
  get_filename_component(name "${file}" NAME)
  if(NOT EXISTS "${file}" OR NOT "${sources}" MATCHES "${name}")
    return()
  endif()
  file(READ "${file}" t)
  string(REPLACE "\r\n" "\n" t "${t}")
  string(SHA256 h "${t}")
  if(NOT h STREQUAL hash)
    message(WARNING "${name} is not SDL 3.4.8's: no RetroArch shaders and a longer display delay with it")
    return()
  endif()
  set(${out} "${t}" PARENT_SCOPE)
endfunction()
function(f117_sdl_use file text)
  get_filename_component(name "${file}" NAME)
  get_filename_component(dir "${file}" DIRECTORY)
  set(generated "${CMAKE_BINARY_DIR}/sdl-backends/${name}")
  set(before "")
  if(EXISTS "${generated}")
    file(READ "${generated}" before)
  endif()
  if(NOT before STREQUAL text)
    file(WRITE "${generated}" "${text}")
  endif()
  get_target_property(sources SDL3-shared SOURCES)
  set(kept "")
  foreach(s IN LISTS sources)
    get_filename_component(n "${s}" NAME)
    if(NOT n STREQUAL name)
      list(APPEND kept "${s}")
    endif()
  endforeach()
  set_property(TARGET SDL3-shared PROPERTY SOURCES "${kept}")
  target_sources(SDL3-shared PRIVATE "${generated}")
  target_include_directories(SDL3-shared PRIVATE "${dir}")
endfunction()

if(TARGET SDL3-shared)
  set(vk_file "${sdl3_SOURCE_DIR}/src/gpu/vulkan/SDL_gpu_vulkan.c")
  f117_sdl_backend(vk "${vk_file}" 16932212381a9977eb71a29df1e3bfe6f03d898614bf23ffbc765f0d57e30bfb)
  if(NOT vk STREQUAL "")
    f117_sdl_read(vk_bridge sdl-vulkan-bridge.inc)
    f117_sdl_replace(vk "static VulkanBufferUsageMode VULKAN_INTERNAL_DefaultBufferUsageMode(\n"
      "${vk_bridge}\nstatic VulkanBufferUsageMode VULKAN_INTERNAL_DefaultBufferUsageMode(\n")
    f117_sdl_replace(vk "    renderer->props = SDL_CreateProperties();\n"
      "    renderer->props = SDL_CreateProperties();\n    SDL_SetPointerProperty(renderer->props, \"F117.shader.vulkan\", (void *)&F117_VulkanBridge);\n")
    if(F117_SDL_ONE_FRAME)
      f117_sdl_read(vk_wait sdl-vulkan-wait.inc)
      f117_sdl_replace(vk "    Uint8 EXT_texture_compression_astc_hdr;\n} VulkanExtensions;\n"
        "    Uint8 EXT_texture_compression_astc_hdr;\n    // OpenNighthawk: to know when a picture is on the screen\n    Uint8 KHR_present_id;\n    Uint8 KHR_present_wait;\n    // and two that a shader library loading into this device allocates its memory with (part of Vulkan 1.1, this device is 1.0)\n    Uint8 KHR_get_memory_requirements2;\n    Uint8 KHR_dedicated_allocation;\n} VulkanExtensions;\n")
      f117_sdl_replace(vk " else CHECK(EXT_texture_compression_astc_hdr)\n" " else CHECK(EXT_texture_compression_astc_hdr) else CHECK(KHR_present_id) else CHECK(KHR_present_wait) else CHECK(KHR_get_memory_requirements2) else CHECK(KHR_dedicated_allocation)\n")
      f117_sdl_replace(vk "        supports->EXT_texture_compression_astc_hdr);\n" "        supports->EXT_texture_compression_astc_hdr +\n        supports->KHR_present_id +\n        supports->KHR_present_wait +\n        supports->KHR_get_memory_requirements2 +\n        supports->KHR_dedicated_allocation);\n")
      f117_sdl_replace(vk "\n    CHECK(EXT_texture_compression_astc_hdr)\n" "\n    CHECK(EXT_texture_compression_astc_hdr)\n    CHECK(KHR_present_id)\n    CHECK(KHR_present_wait)\n    CHECK(KHR_get_memory_requirements2)\n    CHECK(KHR_dedicated_allocation)\n")
      f117_sdl_replace(vk "    SDL_GPUFence *inFlightFences[MAX_FRAMES_IN_FLIGHT];\n\n    Uint32 frameCounter;\n} WindowData;\n"
        "    SDL_GPUFence *inFlightFences[MAX_FRAMES_IN_FLIGHT];\n\n    Uint32 frameCounter;\n\n    Uint64 f117PresentId; // the newest picture not waited for yet, 0 when none\n    Uint64 f117PresentLast;\n    VkSwapchainKHR f117PresentSwapchain;\n    Uint32 f117PresentLate;\n    Uint64 f117PresentRest;\n} WindowData;\n")
      f117_sdl_replace(vk "    bool supportsMultiDrawIndirect;\n" "    bool supportsMultiDrawIndirect;\n    PFN_vkWaitForPresentKHR f117WaitForPresent; // NULL without VK_KHR_present_wait\n")
      # the two features: only when the driver has both
      f117_sdl_replace(vk "    // creating the logical device\n\n    deviceCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;\n" [=[
    // OpenNighthawk: the two features behind waiting for a picture to be on the screen
    VkPhysicalDevicePresentIdFeaturesKHR presentIdFeature = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR };
    VkPhysicalDevicePresentWaitFeaturesKHR presentWaitFeature = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR };
    if (renderer->supports.KHR_present_id && renderer->supports.KHR_present_wait && renderer->supportsPhysicalDeviceProperties2 && F117_PresentWaitWanted()) {
        PFN_vkGetPhysicalDeviceFeatures2KHR getFeatures2 = (PFN_vkGetPhysicalDeviceFeatures2KHR)vkGetInstanceProcAddr(renderer->instance, "vkGetPhysicalDeviceFeatures2KHR");
        VkPhysicalDeviceFeatures2 asked = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
        asked.pNext = &presentIdFeature;
        presentIdFeature.pNext = &presentWaitFeature;
        if (getFeatures2) {
            getFeatures2(renderer->physicalDevice, &asked);
        }
    }
    const bool presentWait = presentIdFeature.presentId && presentWaitFeature.presentWait;
    if (!presentWait) {
        renderer->supports.KHR_present_id = 0;
        renderer->supports.KHR_present_wait = 0;
    }

    // creating the logical device

    deviceCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
]=])
      f117_sdl_replace(vk "    vulkanResult = renderer->vkCreateDevice(\n"
        "    if (presentWait) {\n        presentWaitFeature.pNext = (void *)deviceCreateInfo.pNext;\n        deviceCreateInfo.pNext = &presentIdFeature;\n    }\n\n    vulkanResult = renderer->vkCreateDevice(\n")
      f117_sdl_replace(vk "    renderer->vkGetDeviceQueue(\n"
        "    renderer->f117WaitForPresent = presentWait ? (PFN_vkWaitForPresentKHR)renderer->vkGetDeviceProcAddr(renderer->logicalDevice, \"vkWaitForPresentKHR\") : NULL;\n    SDL_SetBooleanProperty(renderer->props, \"F117.present.wait\", renderer->f117WaitForPresent != NULL);\n\n    renderer->vkGetDeviceQueue(\n")
      f117_sdl_replace(vk "static inline Uint8 CheckDeviceExtensions(\n" "static bool F117_PresentWaitWanted(void);\n\nstatic inline Uint8 CheckDeviceExtensions(\n")
      # the number of each picture, and the wait for the last one
      f117_sdl_replace(vk "        presentInfo.pResults = NULL;\n" [=[
        presentInfo.pResults = NULL;

        VkPresentIdKHR presentId = { VK_STRUCTURE_TYPE_PRESENT_ID_KHR };
        if (renderer->f117WaitForPresent) {
            presentData->windowData->f117PresentLast += 1;
            presentData->windowData->f117PresentId = presentData->windowData->f117PresentLast;
            presentData->windowData->f117PresentSwapchain = presentData->windowData->swapchain;
            presentId.swapchainCount = 1;
            presentId.pPresentIds = &presentData->windowData->f117PresentId;
            presentInfo.pNext = &presentId;
        }
]=])
      f117_sdl_replace(vk "static bool VULKAN_WaitForSwapchain(\n" "${vk_wait}\nstatic bool VULKAN_WaitForSwapchain(\n")
      f117_sdl_replace(vk "        SET_STRING_ERROR_AND_RETURN(\"Cannot wait for a swapchain from an unclaimed window!\", false);\n    }\n"
        "        SET_STRING_ERROR_AND_RETURN(\"Cannot wait for a swapchain from an unclaimed window!\", false);\n    }\n\n    F117_WaitForPresent(renderer, windowData);\n")
      f117_sdl_replace(vk "        if (block) {\n            // If we are blocking, just wait for the fence!\n            if (!VULKAN_WaitForFences(\n"
        "        if (block) {\n            F117_WaitForPresent(renderer, windowData);\n            // If we are blocking, just wait for the fence!\n            if (!VULKAN_WaitForFences(\n")
    endif()
    f117_sdl_use("${vk_file}" "${vk}")
  endif()

  set(mtl_file "${sdl3_SOURCE_DIR}/src/gpu/metal/SDL_gpu_metal.m")
  f117_sdl_backend(mtl "${mtl_file}" 10c151a6f98e6a9f2c6664974e7ff9d8cba712ea84c85103399cdee66aff6a4c)
  if(NOT mtl STREQUAL "")
    f117_sdl_read(mtl_bridge sdl-metal-bridge.inc)
    f117_sdl_replace(mtl "static bool METAL_WaitForSwapchain(\n" "${mtl_bridge}static bool METAL_WaitForSwapchain(\n")
    f117_sdl_replace(mtl "        renderer->props = SDL_CreateProperties();\n"
      "        renderer->props = SDL_CreateProperties();\n        SDL_SetPointerProperty(renderer->props, \"F117.shader.metal\", (void *)&F117_MetalBridge);\n")
    if(F117_SDL_ONE_FRAME)
      f117_sdl_read(mtl_wait sdl-metal-wait.inc)
      f117_sdl_replace(mtl "        renderer->props = SDL_CreateProperties();\n"
        "        renderer->props = SDL_CreateProperties();\n        if (@available(macOS 10.15.4, *)) {\n            SDL_SetBooleanProperty(renderer->props, \"F117.present.wait\", F117_PresentWaitWanted());\n        }\n")
      f117_sdl_replace(mtl "    Uint32 frameCounter;\n} MetalWindowData;\n"
        "    Uint32 frameCounter;\n    // OpenNighthawk: how many pictures are on their way to the screen\n    dispatch_semaphore_t f117Shown;\n    Uint32 f117Queued;\n    Uint32 f117PresentLate;\n    Uint64 f117PresentRest;\n} MetalWindowData;\n")
      f117_sdl_replace(mtl "static bool METAL_WaitForSwapchain(\n" "${mtl_wait}static bool METAL_WaitForSwapchain(\n")
      f117_sdl_replace(mtl "            SET_STRING_ERROR_AND_RETURN(\"Cannot wait for a swapchain from an unclaimed window!\", false);\n        }\n"
        "            SET_STRING_ERROR_AND_RETURN(\"Cannot wait for a swapchain from an unclaimed window!\", false);\n        }\n\n        F117_WaitForPresent(windowData);\n")
      f117_sdl_replace(mtl "            if (block) {\n                // If we are blocking, just wait for the fence!\n"
        "            if (block) {\n                F117_WaitForPresent(windowData);\n                // If we are blocking, just wait for the fence!\n")
      f117_sdl_replace(mtl "            [metalCommandBuffer->handle presentDrawable:windowData->drawable];\n"
        "            F117_NotePresent(windowData);\n            [metalCommandBuffer->handle presentDrawable:windowData->drawable];\n")
      f117_sdl_replace(mtl "        SDL_free(windowData);\n\n        SDL_ClearProperty(" "        windowData->f117Shown = nil;\n        SDL_free(windowData);\n\n        SDL_ClearProperty(")
    endif()
    f117_sdl_use("${mtl_file}" "${mtl}")
  endif()
endif()
