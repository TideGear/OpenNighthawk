// The two things the Vulkan build (dxc -spirv) has to spell differently from the Direct3D 12 one. With Direct3D 12 every macro is the plain declaration.
//  - a picture a compute program writes: its format is named, or dxc assumes 32-bit floats;
//  - a sampled picture and its sampler are one binding.
// A picture a compute program only reads needs nothing: SDL binds it as a sampled image (descriptor type SAMPLED_IMAGE), which is what Texture2D declares.
#ifdef __spirv__
#define WRITTEN_PICTURE [[vk::image_format("rgba8")]]
#define SAMPLED_PAIR(slot) [[vk::combinedImageSampler]] [[vk::binding(slot, 2)]]
#else
#define WRITTEN_PICTURE
#define SAMPLED_PAIR(slot)
#endif
