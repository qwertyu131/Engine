// Standalone repro of the intermittent Vulkan ICD crash (plan F4 Task 2 review, worklist f04.t02): no engine code.
// Loops vkCreateInstance (validation layer + layer settings + chained messenger, as engine/rhi/vulkan/VkDevice.cpp) ->
// vkCreateDevice -> vkDestroyDevice -> vkDestroyInstance. Run several copies in parallel; a crash prints
// "CRASH AV iteration <i> ..." with the faulting module and exits 99.
//   vkrepro <iterations> <keepalive 0|1> <burn threads> <flags: 1 = no validation layer, 2 = no device>
// keepalive 1 holds one extra bare instance for the whole run (the engine's workaround, VkDevice.cpp keepIcdLoaded).
// Build (not part of the engine build): cmake -S tools/vk_icd_teardown_repro -B <dir> && cmake --build <dir> --config Release
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <vulkan/vulkan.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

static std::atomic<int> g_iter{0};
static LONG CALLBACK veh(EXCEPTION_POINTERS* ep) {
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    HMODULE m = nullptr;
    char path[MAX_PATH] = "?";
    const DWORD64 rip = ep->ContextRecord->Rip;
    const DWORD64 ret = *reinterpret_cast<DWORD64*>(ep->ContextRecord->Rsp);
    const DWORD64 where = rip != 0 ? rip : ret;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(where), &m)) GetModuleFileNameA(m, path, MAX_PATH);
    std::printf("CRASH AV iteration %d pid %lu thread %lu rip 0x%llx (return 0x%llx) module %s +0x%llx\n", g_iter.load(), GetCurrentProcessId(),
                GetCurrentThreadId(), rip, ret, path, m ? where - reinterpret_cast<DWORD64>(m) : 0);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 99);
    return EXCEPTION_CONTINUE_SEARCH;
}

static VkBool32 VKAPI_PTR cb(VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT,
                             const VkDebugUtilsMessengerCallbackDataEXT* d, void*) {
    std::printf("validation: %s\n", d->pMessage);
    return VK_FALSE;
}

static VkInstance makeInstance(bool validation) {
    const char* layers[] = {"VK_LAYER_KHRONOS_validation"};
    const char* exts[] = {VK_EXT_DEBUG_UTILS_EXTENSION_NAME, VK_EXT_LAYER_SETTINGS_EXTENSION_NAME, "VK_KHR_surface",
                          "VK_KHR_win32_surface"};
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    const VkBool32 on = VK_TRUE;
    const VkLayerSettingEXT settings[] = {{layers[0], "validate_sync", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &on},
                                          {layers[0], "validate_core", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &on}};
    VkLayerSettingsCreateInfoEXT ls{VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT};
    ls.settingCount = 2;
    ls.pSettings = settings;
    VkDebugUtilsMessengerCreateInfoEXT mci{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    mci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    mci.messageType = 7;
    mci.pfnUserCallback = cb;
    mci.pNext = &ls;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    if (validation) {
        ci.enabledLayerCount = 1;
        ci.ppEnabledLayerNames = layers;
        ci.enabledExtensionCount = 4;
        ci.ppEnabledExtensionNames = exts;
        ci.pNext = &mci;
    }
    VkInstance inst = VK_NULL_HANDLE;
    const VkResult r = vkCreateInstance(&ci, nullptr, &inst);
    if (r != VK_SUCCESS) {
        std::printf("vkCreateInstance %d\n", r);
        std::exit(2);
    }
    return inst;
}

int main(int argc, char** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    AddVectoredExceptionHandler(1, veh);
    const int iterations = argc > 1 ? std::atoi(argv[1]) : 100;
    const bool keepalive = argc > 2 && std::atoi(argv[2]) != 0;
    const int burn = argc > 3 ? std::atoi(argv[3]) : 0;
    const int flags = argc > 4 ? std::atoi(argv[4]) : 0; // 1 = no validation layer, 2 = no device
    std::atomic<bool> stop{false};
    std::vector<std::thread> burners;
    for (int i = 0; i < burn; ++i) {
        burners.emplace_back([&] { volatile double x = 1; while (!stop) { for (int k = 0; k < 100000; ++k) x = x * 1.0000001 + 1e-9; } });
    }
    VkInstance keep = keepalive ? makeInstance(false) : VK_NULL_HANDLE;
    for (int it = 0; it < iterations; ++it) {
        g_iter = it;
        VkInstance inst = makeInstance((flags & 1) == 0);
        uint32_t n = 0;
        vkEnumeratePhysicalDevices(inst, &n, nullptr);
        std::vector<VkPhysicalDevice> pds(n);
        vkEnumeratePhysicalDevices(inst, &n, pds.data());
        const float prio = 1.0f;
        VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        q.queueCount = 1;
        q.pQueuePriorities = &prio;
        VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &q;
        VkDevice dev = VK_NULL_HANDLE;
        if ((flags & 2) == 0 && n > 0 && vkCreateDevice(pds[0], &dci, nullptr, &dev) == VK_SUCCESS) {
            vkDestroyDevice(dev, nullptr);
        }
        vkDestroyInstance(inst, nullptr);
    }
    if (keep) vkDestroyInstance(keep, nullptr);
    stop = true;
    for (auto& t : burners) t.join();
    std::printf("OK pid %lu: %d iterations, keepalive %d\n", GetCurrentProcessId(), iterations, keepalive ? 1 : 0);
    return 0;
}
