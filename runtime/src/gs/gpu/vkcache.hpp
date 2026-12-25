#pragma once
// The driver's finished programs, kept on disk between runs. wgpu-native builds every pipeline without a VkPipelineCache and its C interface
// has no way to give it one, so a phone translated the same programs again at every start (a whole core for some 18 s). On Linux and Android
// the library finds Vulkan through dlsym, which the link wraps (CMakeLists.txt, --wrap=dlsym): vkCreateComputePipelines then gets our cache.
// The driver checks that the data is its own (its version is in the header) and builds as before when it is not.
#include <string>

namespace ps2::gs::gpu::vkcache {
#if defined(PS2_VK_CACHE)
void open(const std::string &path);  // before the device is made; empty: no cache
void save();                         // writes the file if programs were added; any thread
#else
inline void open(const std::string &) {}
inline void save() {}
#endif
}  // namespace ps2::gs::gpu::vkcache
