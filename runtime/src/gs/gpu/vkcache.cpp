#include "vkcache.hpp"

#if defined(PS2_VK_CACHE)
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

// The few Vulkan declarations needed (the PC build has no Vulkan headers)
namespace {
using Handle = void *;           // VkInstance, VkDevice
using CacheHandle = std::uint64_t;  // VkPipelineCache: a 64-bit handle on every platform built here
using Function = void (*)();
using GetProc = Function (*)(Handle, const char *);
struct CacheInfo {
    std::int32_t type = 17;  // VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO
    const void *next = nullptr;
    std::uint32_t flags = 0;
    std::size_t size = 0;
    const void *data = nullptr;
};
using CreateCache = std::int32_t (*)(Handle, const CacheInfo *, const void *, CacheHandle *);
using GetCacheData = std::int32_t (*)(Handle, CacheHandle, std::size_t *, void *);
using CreateCompute = std::int32_t (*)(Handle, CacheHandle, std::uint32_t, const void *, const void *, CacheHandle *);

constexpr std::size_t kMostBytes = 64u << 20;
constexpr std::uint64_t kMagic = 0x3143504B56323150ull;  // the file: this, the hash of the data, the data

std::mutex g_lock;  // all below but the function pointers
std::string g_path;
Handle g_device = nullptr;
CacheHandle g_cache = 0;
bool g_tried = false;
std::size_t g_saved = 0;
std::atomic<GetProc> g_instance_proc{nullptr}, g_device_proc{nullptr};
std::atomic<CreateCompute> g_create{nullptr}, g_create_graphics{nullptr};  // (vkCreateGraphicsPipelines takes the same arguments)

std::uint64_t hash_of(const std::vector<char> &d) {
    std::uint64_t h = 14695981039346656037ull;
    for (const char c : d) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return h;
}

std::vector<char> read_file() {
    std::vector<char> data;
    std::FILE *f = std::fopen(g_path.c_str(), "rb");
    if (!f) return data;
    std::uint64_t head[2] = {};
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size > 16 && static_cast<std::size_t>(size) <= kMostBytes && std::fread(head, 1, 16, f) == 16 && head[0] == kMagic) {
        data.resize(static_cast<std::size_t>(size) - 16);
        if (std::fread(data.data(), 1, data.size(), f) != data.size() || hash_of(data) != head[1]) data.clear();
    }
    std::fclose(f);
    return data;
}

CacheHandle cache_for(Handle device) {
    std::lock_guard<std::mutex> hold(g_lock);
    if (g_tried) return device == g_device ? g_cache : 0;
    g_tried = true;
    g_device = device;
    const GetProc get = g_device_proc.load();
    const auto create = g_path.empty() || !get ? nullptr : reinterpret_cast<CreateCache>(get(device, "vkCreatePipelineCache"));
    if (!create) return 0;
    const std::vector<char> data = read_file();
    CacheInfo info;
    info.size = data.size();
    info.data = data.empty() ? nullptr : data.data();
    if (create(device, &info, nullptr, &g_cache) != 0) {
        info.size = 0, info.data = nullptr;
        if (create(device, &info, nullptr, &g_cache) != 0) g_cache = 0;
    }
    g_saved = info.size;
    std::fprintf(stderr, "[gpu] programs of earlier runs: %zu KB (%s)\n", info.size / 1024, g_path.c_str());
    return g_cache;
}

std::int32_t create_compute(Handle device, CacheHandle cache, std::uint32_t count, const void *infos, const void *allocator, CacheHandle *out) {
    return g_create.load()(device, cache ? cache : cache_for(device), count, infos, allocator, out);
}

std::int32_t create_graphics(Handle device, CacheHandle cache, std::uint32_t count, const void *infos, const void *allocator, CacheHandle *out) {
    return g_create_graphics.load()(device, cache ? cache : cache_for(device), count, infos, allocator, out);
}

Function device_proc(Handle device, const char *name) {
    const Function f = g_device_proc.load()(device, name);
    if (f && std::strcmp(name, "vkCreateGraphicsPipelines") == 0) {
        g_create_graphics.store(reinterpret_cast<CreateCompute>(f));
        return reinterpret_cast<Function>(&create_graphics);
    }
    if (!f || std::strcmp(name, "vkCreateComputePipelines") != 0) return f;
    g_create.store(reinterpret_cast<CreateCompute>(f));
    return reinterpret_cast<Function>(&create_compute);
}

Function instance_proc(Handle instance, const char *name) {
    const Function f = g_instance_proc.load()(instance, name);
    if (!f || std::strcmp(name, "vkGetDeviceProcAddr") != 0) return f;
    g_device_proc.store(reinterpret_cast<GetProc>(f));
    return reinterpret_cast<Function>(&device_proc);
}
}  // namespace

extern "C" void *__real_dlsym(void *library, const char *name);
extern "C" void *__wrap_dlsym(void *library, const char *name) {
    void *f = __real_dlsym(library, name);
    if (!f || !name || std::strcmp(name, "vkGetInstanceProcAddr") != 0) return f;
    g_instance_proc.store(reinterpret_cast<GetProc>(f));
    return reinterpret_cast<void *>(&instance_proc);
}

namespace ps2::gs::gpu::vkcache {
void open(const std::string &path) {
    std::lock_guard<std::mutex> hold(g_lock);
    g_path = path;
}

void save() {
    std::lock_guard<std::mutex> hold(g_lock);
    if (!g_cache) return;
    const auto get = reinterpret_cast<GetCacheData>(g_device_proc.load()(g_device, "vkGetPipelineCacheData"));
    std::size_t size = 0;
    if (!get || get(g_device, g_cache, &size, nullptr) != 0 || size == g_saved || size == 0 || size > kMostBytes - 16) return;
    std::vector<char> data(size);
    if (get(g_device, g_cache, &size, data.data()) != 0) return;  // it grew in between: the next call writes it
    data.resize(size);
    const std::string part = g_path + ".part";  // a run that ends while writing leaves the old file whole
    std::FILE *f = std::fopen(part.c_str(), "wb");
    if (!f) return;
    const std::uint64_t head[2] = {kMagic, hash_of(data)};
    bool good = std::fwrite(head, 1, 16, f) == 16 && std::fwrite(data.data(), 1, size, f) == size;
    good = std::fclose(f) == 0 && good;
    if (good && std::rename(part.c_str(), g_path.c_str()) == 0) g_saved = size;
    else std::remove(part.c_str());
}
}  // namespace ps2::gs::gpu::vkcache
#endif
