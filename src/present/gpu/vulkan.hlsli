// The three things the Vulkan build (dxc -spirv) has to spell differently from the Direct3D 12 one. With Direct3D 12 every macro is the plain declaration.
//  - a picture a compute program reads: SDL binds it as a storage image with Vulkan (a texture with Direct3D 12), so it is declared and read as one;
//  - a picture a compute program writes: its format is named, or dxc assumes 32-bit floats;
//  - a sampled picture and its sampler are one binding.
#ifdef __spirv__
#define READ_PICTURE(name, slot) [[vk::binding(slot, 0)]] [[vk::image_format("rgba8")]] RWTexture2D<float4> name
#define READ_PIXEL(name, at) name[at]
#define WRITTEN_PICTURE [[vk::image_format("rgba8")]]
#define SAMPLED_PAIR(slot) [[vk::combinedImageSampler]] [[vk::binding(slot, 2)]]
#else
#define READ_PICTURE(name, slot) Texture2D<float4> name : register(t##slot, space0)
#define READ_PIXEL(name, at) name.Load(int3(at, 0))
#define WRITTEN_PICTURE
#define SAMPLED_PAIR(slot)
#endif
