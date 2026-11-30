#include "frame_gen.hpp"

#include <android/log.h>
#include <GLES2/gl2ext.h>

#include <chrono>
#include <cstring>
#include <unistd.h>
#include <vector>
#include <utility>

#include "zerofg/zerofg.h"

#define FG_LOG(...) __android_log_print(ANDROID_LOG_INFO, "FrameGen", __VA_ARGS__)

namespace {

bool HasExtension(const std::vector<VkExtensionProperties> &extensions, const char *name) {
    for (const auto &e : extensions)
        if (!strcmp(e.extensionName, name)) return true;
    return false;
}

bool HasEGLExtension(EGLDisplay display, const char *name) {
    const char *extensions = eglQueryString(display, EGL_EXTENSIONS);
    if (!extensions || !name || !*name) return false;
    const size_t length = strlen(name);
    const char *p = extensions;
    while ((p = strstr(p, name)) != nullptr) {
        const bool left = p == extensions || p[-1] == ' ';
        const char right = p[length];
        if (left && (right == '\0' || right == ' '))
            return true;
        p += length;
    }
    return false;
}

}  // namespace

FrameGen::~FrameGen() {
    destroy();
}

bool FrameGen::initVulkan() {
    auto fail = [this]() { destroy(); return false; };
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Winlator FrameGen";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    if (vkCreateInstance(&ici, nullptr, &instance) != VK_SUCCESS) return fail();
    // Vulkan 1.1 entry points: the libvulkan of the minimum API level does not export them.
    getFeatures2 = (PFN_vkGetPhysicalDeviceFeatures2)vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures2");
    getProperties2 = (PFN_vkGetPhysicalDeviceProperties2)vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties2");
    getImageFormatProperties2 = (PFN_vkGetPhysicalDeviceImageFormatProperties2)vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceImageFormatProperties2");
    PFN_vkGetPhysicalDeviceQueueFamilyProperties2 getQueueFamilyProperties2 =
        (PFN_vkGetPhysicalDeviceQueueFamilyProperties2)vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceQueueFamilyProperties2");
    PFN_vkGetPhysicalDeviceExternalSemaphoreProperties getExternalSemaphoreProperties =
        (PFN_vkGetPhysicalDeviceExternalSemaphoreProperties)vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceExternalSemaphoreProperties");
    if (!getFeatures2 || !getProperties2 || !getImageFormatProperties2) return fail();

    uint32_t count = 0;
    VkResult enumerateResult = vkEnumeratePhysicalDevices(instance, &count, nullptr);
    if (enumerateResult != VK_SUCCESS || count == 0) return fail();
    std::vector<VkPhysicalDevice> devices(count);
    enumerateResult = vkEnumeratePhysicalDevices(instance, &count, devices.data());
    if (enumerateResult != VK_SUCCESS) return fail();
    devices.resize(count);

    VkPhysicalDeviceProperties props{};
    std::vector<VkExtensionProperties> extensions;
    std::vector<VkQueueFamilyProperties> familyProps;
    family = UINT32_MAX;
    int bestScore = -1;
    for (VkPhysicalDevice candidate : devices) {
        VkPhysicalDeviceProperties candidateProps{};
        vkGetPhysicalDeviceProperties(candidate, &candidateProps);
        if (candidateProps.apiVersion < VK_API_VERSION_1_3) continue;

        // ZeroFG's hard floor is more than an API-version check: it requires
        // synchronization2 and shaderStorageImageExtendedFormats to be enabled.
        // Filter candidates here so an incompatible first device cannot hide a
        // later device that can actually run the engine.
        VkPhysicalDeviceVulkan13Features candidate13{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceFeatures2 candidateFeatures{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        candidateFeatures.pNext = &candidate13;
        getFeatures2(candidate, &candidateFeatures);
        if (!candidate13.synchronization2 ||
            !candidateFeatures.features.shaderStorageImageExtendedFormats)
            continue;

        VkFormatProperties r8Properties{};
        vkGetPhysicalDeviceFormatProperties(candidate, VK_FORMAT_R8_UNORM, &r8Properties);
        const VkFormatFeatureFlags r8Required =
            VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        if ((r8Properties.optimalTilingFeatures & r8Required) != r8Required)
            continue;

        VkFormatProperties packedProperties{};
        vkGetPhysicalDeviceFormatProperties(
            candidate, VK_FORMAT_A2B10G10R10_UNORM_PACK32, &packedProperties);
        const VkFormatFeatureFlags packedRequired =
            VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_BLIT_SRC_BIT |
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        if ((packedProperties.optimalTilingFeatures & packedRequired) != packedRequired)
            continue;

        uint32_t candidateExtCount = 0;
        VkResult candidateExtResult = vkEnumerateDeviceExtensionProperties(
            candidate, nullptr, &candidateExtCount, nullptr);
        if (candidateExtResult != VK_SUCCESS) continue;
        std::vector<VkExtensionProperties> candidateExtensions(candidateExtCount);
        candidateExtResult = vkEnumerateDeviceExtensionProperties(
            candidate, nullptr, &candidateExtCount, candidateExtensions.data());
        if (candidateExtResult != VK_SUCCESS ||
            !HasExtension(candidateExtensions, VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME) ||
            !HasExtension(candidateExtensions, VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME))
            continue;

        // The extension alone does not guarantee that this format/usage pair can
        // actually be imported as an AHardwareBuffer-backed Vulkan image.
        auto supportsAhbImport = [&](VkImageUsageFlags usage) {
            VkPhysicalDeviceExternalImageFormatInfo external{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO};
            external.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID;
            VkPhysicalDeviceImageFormatInfo2 imageInfo{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2};
            imageInfo.pNext = &external;
            imageInfo.format = VK_FORMAT_A2B10G10R10_UNORM_PACK32;
            imageInfo.type = VK_IMAGE_TYPE_2D;
            imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
            imageInfo.usage = usage;
            VkAndroidHardwareBufferUsageANDROID ahbUsage{
                VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_USAGE_ANDROID};
            VkExternalImageFormatProperties externalProperties{
                VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
            externalProperties.pNext = &ahbUsage;
            VkImageFormatProperties2 imageProperties{
                VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2};
            imageProperties.pNext = &externalProperties;
            const VkResult queryResult =
                getImageFormatProperties2(candidate, &imageInfo, &imageProperties);
            return queryResult == VK_SUCCESS &&
                   (externalProperties.externalMemoryProperties.externalMemoryFeatures &
                    VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) &&
                   (externalProperties.externalMemoryProperties.compatibleHandleTypes &
                    VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID) &&
                   (ahbUsage.androidHardwareBufferUsage &
                    AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE);
        };
        if (!supportsAhbImport(VK_IMAGE_USAGE_SAMPLED_BIT) ||
            !supportsAhbImport(VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT))
            continue;

        uint32_t candidateFamilyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &candidateFamilyCount, nullptr);
        if (candidateFamilyCount == 0) continue;
        std::vector<VkQueueFamilyProperties> candidateFamilies(candidateFamilyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &candidateFamilyCount, candidateFamilies.data());

        uint32_t candidateQueue = UINT32_MAX;
        int candidateScore = -1;
        for (uint32_t i = 0; i < candidateFamilyCount; i++) {
            if (candidateFamilies[i].queueCount == 0 ||
                !(candidateFamilies[i].queueFlags & VK_QUEUE_COMPUTE_BIT))
                continue;
            const bool computeOnly = !(candidateFamilies[i].queueFlags & VK_QUEUE_GRAPHICS_BIT);
            const int score = computeOnly ? 1 : 0;
            if (score > candidateScore) {
                candidateScore = score;
                candidateQueue = i;
            }
        }
        if (candidateQueue == UINT32_MAX) continue;

        // Prefer a dedicated compute family, then the newest Vulkan API. Keep ties
        // deterministic by preserving the loader's enumeration order.
        const int score = candidateScore * 1000000 + int(candidateProps.apiVersion & 0xFFFF);
        if (score > bestScore) {
            bestScore = score;
            physicalDevice = candidate;
            family = candidateQueue;
            props = candidateProps;
            familyProps = std::move(candidateFamilies);
            extensions = std::move(candidateExtensions);
        }
    }
    if (physicalDevice == VK_NULL_HANDLE) {
        FG_LOG("no Vulkan 1.3 device exposes AHardwareBuffer, FOREIGN ownership and a compute queue");
        return fail();
    }
    FG_LOG("selected Vulkan device %s (API %u.%u, compute family %u)",
           props.deviceName, VK_VERSION_MAJOR(props.apiVersion),
           VK_VERSION_MINOR(props.apiVersion), family);
    std::vector<const char *> enabled;
    if (!HasExtension(extensions, VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME)) return fail();
    enabled.push_back(VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME);
    // Android HardwareBuffer ownership transfers require the FOREIGN family contract.
    // Disable FrameGen cleanly if the device cannot expose that contract; do not substitute
    // EXTERNAL and risk mismatched ownership barriers for imported AHardwareBuffer images.
    if (!HasExtension(extensions, VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME)) return fail();
    enabled.push_back(VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME);
    foreignFamily = VK_QUEUE_FAMILY_FOREIGN_EXT;
    // Request elevated queue priority only when the selected compute family explicitly
    // advertises it. Extension presence alone does not guarantee HIGH is supported by
    // this queue family; avoid making optional scheduling policy a device-init failure.
    bool priority = false;
    if (HasExtension(extensions, VK_KHR_GLOBAL_PRIORITY_EXTENSION_NAME) && getQueueFamilyProperties2) {
        uint32_t queueFamilyCount = static_cast<uint32_t>(familyProps.size());
        std::vector<VkQueueFamilyProperties2> queueProperties2(queueFamilyCount);
        std::vector<VkQueueFamilyGlobalPriorityPropertiesKHR> globalPriorityProperties(queueFamilyCount);
        for (uint32_t i = 0; i < queueFamilyCount; i++) {
            queueProperties2[i] = {VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2};
            globalPriorityProperties[i] = {VK_STRUCTURE_TYPE_QUEUE_FAMILY_GLOBAL_PRIORITY_PROPERTIES_KHR};
            queueProperties2[i].pNext = &globalPriorityProperties[i];
        }
        getQueueFamilyProperties2(physicalDevice, &queueFamilyCount, queueProperties2.data());
        const auto &supported = globalPriorityProperties[family];
        for (uint32_t i = 0; i < supported.priorityCount; i++) {
            if (supported.priorities[i] == VK_QUEUE_GLOBAL_PRIORITY_HIGH_KHR) {
                priority = true;
                break;
            }
        }
        if (priority)
            enabled.push_back(VK_KHR_GLOBAL_PRIORITY_EXTENSION_NAME);
        else
            FG_LOG("HIGH global queue priority unavailable for compute family; using default");
    } else if (HasExtension(extensions, VK_KHR_GLOBAL_PRIORITY_EXTENSION_NAME)) {
        FG_LOG("queue-family-properties2 entry point unavailable; using default GPU priority");
    }
    // GPU-side sync is only enabled when both EGL native-fence/wait-sync capabilities,
    // entry points, and Vulkan sync-FD import/export support are available.
    syncFiles = getExternalSemaphoreProperties &&
                HasExtension(extensions, VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME) &&
                HasEGLExtension(eglDisplay, "EGL_ANDROID_native_fence_sync") &&
                HasEGLExtension(eglDisplay, "EGL_KHR_wait_sync") &&
                eglGetProcAddress("eglCreateSyncKHR") != nullptr &&
                eglGetProcAddress("eglDestroySyncKHR") != nullptr &&
                eglGetProcAddress("eglWaitSyncKHR") != nullptr &&
                eglGetProcAddress("eglDupNativeFenceFDANDROID") != nullptr;
    if (syncFiles) {
        VkPhysicalDeviceExternalSemaphoreInfo externalInfo{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_SEMAPHORE_INFO};
        externalInfo.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
        VkExternalSemaphoreProperties externalProps{
            VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES};
        getExternalSemaphoreProperties(physicalDevice, &externalInfo, &externalProps);
        const VkExternalSemaphoreFeatureFlags supported = externalProps.externalSemaphoreFeatures;
        syncFiles = (supported & VK_EXTERNAL_SEMAPHORE_FEATURE_IMPORTABLE_BIT) &&
                    (supported & VK_EXTERNAL_SEMAPHORE_FEATURE_EXPORTABLE_BIT) &&
                    (externalProps.compatibleHandleTypes &
                     VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT);
    }
    if (syncFiles)
        enabled.push_back(VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME);

    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    f12.pNext = &f13;
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f2.pNext = &f12;
    getFeatures2(physicalDevice, &f2);
    VkPhysicalDeviceVulkan12Features e12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features e13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    e12.pNext = &e13;
    e12.shaderFloat16 = f12.shaderFloat16;
    e13.synchronization2 = f13.synchronization2;
    VkPhysicalDeviceFeatures2 e2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    e2.pNext = &e12;
    e2.features.shaderStorageImageExtendedFormats = f2.features.shaderStorageImageExtendedFormats;

    float queuePriority = 1.0f;
    VkDeviceQueueGlobalPriorityCreateInfoKHR global{VK_STRUCTURE_TYPE_DEVICE_QUEUE_GLOBAL_PRIORITY_CREATE_INFO_KHR};
    global.globalPriority = VK_QUEUE_GLOBAL_PRIORITY_HIGH_KHR;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.pNext = priority ? &global : nullptr;
    qci.queueFamilyIndex = family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &queuePriority;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &e2;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = uint32_t(enabled.size());
    dci.ppEnabledExtensionNames = enabled.data();
    VkResult result = vkCreateDevice(physicalDevice, &dci, nullptr, &device);
    if (result == VK_ERROR_NOT_PERMITTED_KHR && priority) {
        FG_LOG("high GPU priority refused, using the default");
        qci.pNext = nullptr;
        result = vkCreateDevice(physicalDevice, &dci, nullptr, &device);
    }
    if (result != VK_SUCCESS) return fail();
    vkGetDeviceQueue(device, family, 0, &queue);
    getBufferProperties = (PFN_vkGetAndroidHardwareBufferPropertiesANDROID)vkGetDeviceProcAddr(device, "vkGetAndroidHardwareBufferPropertiesANDROID");
    if (!getBufferProperties) return fail();

    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = family;
    if (vkCreateCommandPool(device, &pci, nullptr, &pool) != VK_SUCCESS) return fail();
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = pool;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    if (vkAllocateCommandBuffers(device, &cai, &cmd) != VK_SUCCESS) return fail();
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    if (vkCreateFence(device, &fci, nullptr, &fence) != VK_SUCCESS) return fail();
    if (syncFiles) {
        VkExportSemaphoreCreateInfo exportable{VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO};
        exportable.handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
        VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        sci.pNext = &exportable;
        VkSemaphoreCreateInfo vci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        vci.pNext = &exportable;
        importSemaphoreFd = (PFN_vkImportSemaphoreFdKHR)vkGetDeviceProcAddr(device, "vkImportSemaphoreFdKHR");
        getSemaphoreFd = (PFN_vkGetSemaphoreFdKHR)vkGetDeviceProcAddr(device, "vkGetSemaphoreFdKHR");
        dupNativeFenceFd = (PFNEGLDUPNATIVEFENCEFDANDROIDPROC)eglGetProcAddress("eglDupNativeFenceFDANDROID");
        syncFiles = importSemaphoreFd && getSemaphoreFd && dupNativeFenceFd;
        if (syncFiles && vkCreateSemaphore(device, &sci, nullptr, &glDone) != VK_SUCCESS)
            syncFiles = false;
        if (syncFiles && vkCreateSemaphore(device, &vci, nullptr, &vkDone) != VK_SUCCESS)
            syncFiles = false;
        if (!syncFiles) {
            if (glDone) vkDestroySemaphore(device, glDone, nullptr);
            if (vkDone) vkDestroySemaphore(device, vkDone, nullptr);
            glDone = VK_NULL_HANDLE;
            vkDone = VK_NULL_HANDLE;
            FG_LOG("sync-file semaphores unavailable; using CPU synchronization fallback");
        }
    }
    // Timestamp commands are valid only when the selected queue family exposes
    // timestamp bits and the device supports timestamps on compute queues. Treat GPU
    // timing as optional instrumentation; never make generation depend on it.
    if (props.limits.timestampComputeAndGraphics && familyProps[family].timestampValidBits > 0) {
        VkQueryPoolCreateInfo qpci{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qpci.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qpci.queryCount = 2;
        if (vkCreateQueryPool(device, &qpci, nullptr, &timestamps) != VK_SUCCESS)
            timestamps = VK_NULL_HANDLE;
    } else {
        FG_LOG("compute queue timestamps unavailable; GPU timing disabled");
    }
    timestampPeriod = props.limits.timestampPeriod;

    VkPhysicalDeviceSubgroupProperties subgroup{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &subgroup;
    getProperties2(physicalDevice, &p2);
    zerofg::CreateInfo info;
    info.vulkan.instance = instance;
    info.vulkan.physical_device = physicalDevice;
    info.vulkan.device = device;
    info.vulkan.get_instance_proc_addr = vkGetInstanceProcAddr;
    info.mode = zerofg::Mode::kReallyZero;
    info.backend = zerofg::Backend::kModern;
    info.capabilities.effective_api_version = VK_API_VERSION_1_3;
    info.capabilities.synchronization2_enabled = e13.synchronization2;
    info.capabilities.shader_storage_image_extended_formats_enabled = e2.features.shaderStorageImageExtendedFormats;
    info.capabilities.shader_float16_supported = f12.shaderFloat16;
    info.capabilities.shader_float16_enabled = e12.shaderFloat16;
    info.capabilities.subgroup_size = subgroup.subgroupSize;
    info.capabilities.subgroup_min_size = subgroup.subgroupSize;
    info.capabilities.subgroup_max_size = subgroup.subgroupSize;
    info.capabilities.subgroup_supported_operations = subgroup.supportedOperations;
    info.capabilities.subgroup_supported_stages = subgroup.supportedStages;
    info.frame_context_count = 1;
    engineInfo = info;
    if (!createEngine()) return fail();
    FG_LOG("ready on %s (subgroup %u, high priority %s, GPU sync %s)", props.deviceName, subgroup.subgroupSize, priority ? "yes" : "no", syncFiles ? "yes" : "no");
    return true;
}

// ReallyZero (Balanced) runs two D4 refinement passes, Zero (Quality) four: +0.7 dB at 1280 x 720 and +2.1 dB at 960 x 540
// against the true in-between frame, for ~2.4 ms more at 1280 x 720 on a Mali-G615.
bool FrameGen::createEngine() {
    engineInfo.mode = quality ? zerofg::Mode::kZero : zerofg::Mode::kReallyZero;
    zerofg::Status status;
    engine = zerofg::Interpolator::Create(engineInfo, &status);
    if (!engine) {
        FG_LOG("engine create failed: %d", (int)status);
        return false;
    }
    engineQuality = quality;
    return true;
}

bool FrameGen::createShared(Shared &shared, uint32_t ahbFormat, VkFormat format, bool isOutput) {
    // Keep the image usage independent from the Android allocation usage. Storage is
    // optional: the engine can resolve to an internal image and transfer into this AHB.
    shared.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
    if (isOutput)
        shared.usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;

    VkPhysicalDeviceExternalImageFormatInfo external{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO};
    external.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID;
    VkPhysicalDeviceImageFormatInfo2 query{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2};
    query.pNext = &external;
    query.format = format;
    query.type = VK_IMAGE_TYPE_2D;
    query.tiling = VK_IMAGE_TILING_OPTIMAL;
    query.usage = shared.usage;

    // Ask the driver for the AHardwareBuffer usage corresponding to the exact
    // Vulkan image usage. This can include vendor usage bits needed for a compatible
    // or efficient allocation on an OEM implementation.
    VkAndroidHardwareBufferUsageANDROID baseAhbUsage{
        VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_USAGE_ANDROID};
    VkExternalImageFormatProperties baseExternal{
        VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
    baseExternal.pNext = &baseAhbUsage;
    VkImageFormatProperties2 baseAnswer{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2};
    baseAnswer.pNext = &baseExternal;
    VkResult formatResult = getImageFormatProperties2(physicalDevice, &query, &baseAnswer);
    const VkExternalMemoryFeatureFlags baseFeatures =
        baseExternal.externalMemoryProperties.externalMemoryFeatures;
    const VkImageFormatProperties &baseImageLimits = baseAnswer.imageFormatProperties;
    const uint64_t sampledAhbUsage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE;
    if (formatResult != VK_SUCCESS ||
        !(baseFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) ||
        !(baseExternal.externalMemoryProperties.compatibleHandleTypes &
          VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID) ||
        baseImageLimits.maxExtent.width < uint32_t(width) ||
        baseImageLimits.maxExtent.height < uint32_t(height) ||
        baseImageLimits.maxMipLevels < 1 ||
        baseImageLimits.maxArrayLayers < 1 ||
        !(baseImageLimits.sampleCounts & VK_SAMPLE_COUNT_1_BIT) ||
        !(baseAhbUsage.androidHardwareBufferUsage & sampledAhbUsage)) {
        FG_LOG("AHardwareBuffer base image usage/extent is not importable at %dx%d", width, height);
        return false;
    }

    uint64_t allocationUsage = baseAhbUsage.androidHardwareBufferUsage;
    bool storageSupported = false;
    if (isOutput) {
        // GPU_DATA_BUFFER is the AHardwareBuffer usage-equivalent for Vulkan storage
        // images (including non-BLOB image formats). Do not request it unless the
        // external storage-image query and the driver's returned usage both support it.
        VkAndroidHardwareBufferUsageANDROID storageAhbUsage{
            VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_USAGE_ANDROID};
        VkExternalImageFormatProperties storageExternal{
            VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
        storageExternal.pNext = &storageAhbUsage;
        VkImageFormatProperties2 storageAnswer{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2};
        storageAnswer.pNext = &storageExternal;
        query.usage = shared.usage | VK_IMAGE_USAGE_STORAGE_BIT;
        formatResult = getImageFormatProperties2(physicalDevice, &query, &storageAnswer);
        const VkExternalMemoryFeatureFlags storageFeatures =
            storageExternal.externalMemoryProperties.externalMemoryFeatures;
        const VkImageFormatProperties &storageImageLimits = storageAnswer.imageFormatProperties;
        const uint64_t requiredStorageAhbUsage =
            AHARDWAREBUFFER_USAGE_GPU_DATA_BUFFER | sampledAhbUsage;
        storageSupported = formatResult == VK_SUCCESS &&
            (storageFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) &&
            (storageExternal.externalMemoryProperties.compatibleHandleTypes &
             VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID) &&
            storageImageLimits.maxExtent.width >= uint32_t(width) &&
            storageImageLimits.maxExtent.height >= uint32_t(height) &&
            storageImageLimits.maxMipLevels >= 1 &&
            storageImageLimits.maxArrayLayers >= 1 &&
            (storageImageLimits.sampleCounts & VK_SAMPLE_COUNT_1_BIT) &&
            (storageAhbUsage.androidHardwareBufferUsage & requiredStorageAhbUsage) ==
                requiredStorageAhbUsage;
        if (storageSupported) {
            shared.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
            allocationUsage = storageAhbUsage.androidHardwareBufferUsage;
        }
    }

    AHardwareBuffer_Desc desc{};
    desc.width = uint32_t(width);
    desc.height = uint32_t(height);
    desc.layers = 1;
    desc.format = ahbFormat;
    // The same allocation is written by GL as a framebuffer and sampled by Vulkan.
    // The queried flags retain any vendor-specific usage bits from the Vulkan driver.
    desc.usage = allocationUsage | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                 AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER;
    int allocationResult = AHardwareBuffer_allocate(&desc, &shared.buffer);
    if (allocationResult != 0 && storageSupported) {
        // Some allocators reject the optional storage usage despite the Vulkan query.
        // Retry the mandatory sampled/transfer contract without GPU_DATA_BUFFER.
        if (shared.buffer) {
            AHardwareBuffer_release(shared.buffer);
            shared.buffer = nullptr;
        }
        shared.usage &= ~VK_IMAGE_USAGE_STORAGE_BIT;
        desc.usage = baseAhbUsage.androidHardwareBufferUsage |
                     AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                     AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER;
        allocationResult = AHardwareBuffer_allocate(&desc, &shared.buffer);
        storageSupported = false;
        if (allocationResult == 0)
            FG_LOG("AHardwareBuffer storage allocation unavailable; using transfer fallback");
    }
    if (allocationResult != 0) return false;

    VkAndroidHardwareBufferPropertiesANDROID props{
        VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID};
    VkResult propsResult = getBufferProperties(device, shared.buffer, &props);
    const bool propsValid = propsResult == VK_SUCCESS &&
                            props.memoryTypeBits != 0 && props.allocationSize != 0;
    if (!propsValid && storageSupported) {
        // If the optional storage allocation cannot be imported, retry the base usage.
        AHardwareBuffer_release(shared.buffer);
        shared.buffer = nullptr;
        shared.usage &= ~VK_IMAGE_USAGE_STORAGE_BIT;
        desc.usage = baseAhbUsage.androidHardwareBufferUsage |
                     AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                     AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER;
        if (AHardwareBuffer_allocate(&desc, &shared.buffer) == 0) {
            props = {VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID};
            propsResult = getBufferProperties(device, shared.buffer, &props);
        }
        storageSupported = false;
    }
    if (propsResult != VK_SUCCESS || props.memoryTypeBits == 0 || props.allocationSize == 0) {
        FG_LOG("AHardwareBuffer import returned no compatible memory types or allocation size");
        return false;
    }

    auto destroyVulkanImage = [&]() {
        if (shared.view) vkDestroyImageView(device, shared.view, nullptr);
        if (shared.image) vkDestroyImage(device, shared.image, nullptr);
        if (shared.memory) vkFreeMemory(device, shared.memory, nullptr);
        shared.view = VK_NULL_HANDLE;
        shared.image = VK_NULL_HANDLE;
        shared.memory = VK_NULL_HANDLE;
    };
    auto createVulkanImage = [&]() {
        VkExternalMemoryImageCreateInfo externalImage{
            VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO};
        externalImage.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID;
        VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ici.pNext = &externalImage;
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = format;
        ici.extent = {uint32_t(width), uint32_t(height), 1};
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = shared.usage;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(device, &ici, nullptr, &shared.image) != VK_SUCCESS) {
            destroyVulkanImage();
            return false;
        }

        VkMemoryDedicatedAllocateInfo dedicated{
            VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
        dedicated.image = shared.image;
        VkImportAndroidHardwareBufferInfoANDROID import{
            VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID};
        import.pNext = &dedicated;
        import.buffer = shared.buffer;
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.pNext = &import;
        mai.allocationSize = props.allocationSize;
        mai.memoryTypeIndex = uint32_t(__builtin_ctz(props.memoryTypeBits));
        if (vkAllocateMemory(device, &mai, nullptr, &shared.memory) != VK_SUCCESS) {
            destroyVulkanImage();
            return false;
        }
        if (vkBindImageMemory(device, shared.image, shared.memory, 0) != VK_SUCCESS) {
            destroyVulkanImage();
            return false;
        }

        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = shared.image;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = format;
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(device, &vci, nullptr, &shared.view) != VK_SUCCESS) {
            destroyVulkanImage();
            return false;
        }
        return true;
    };

    auto retryWithoutStorage = [&]() {
        if (!storageSupported) return false;
        FG_LOG("AHardwareBuffer storage path rejected; retrying sampled/transfer fallback");
        if (shared.texture) {
            glDeleteTextures(1, &shared.texture);
            shared.texture = 0;
        }
        if (shared.eglImage != EGL_NO_IMAGE_KHR && eglDisplay != EGL_NO_DISPLAY) {
            eglDestroyImageKHR(eglDisplay, shared.eglImage);
            shared.eglImage = EGL_NO_IMAGE_KHR;
        }
        destroyVulkanImage();
        AHardwareBuffer_release(shared.buffer);
        shared.buffer = nullptr;
        shared.usage &= ~VK_IMAGE_USAGE_STORAGE_BIT;
        storageSupported = false;
        desc.usage = baseAhbUsage.androidHardwareBufferUsage |
                     AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                     AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER;
        if (AHardwareBuffer_allocate(&desc, &shared.buffer) != 0) return false;
        props = {VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID};
        propsResult = getBufferProperties(device, shared.buffer, &props);
        if (propsResult != VK_SUCCESS || props.memoryTypeBits == 0 || props.allocationSize == 0) {
            FG_LOG("AHardwareBuffer transfer fallback import properties unavailable");
            return false;
        }
        return createVulkanImage();
    };

    if (!createVulkanImage() && !retryWithoutStorage()) return false;

    // The GL side imports the same allocation. If the optional storage usage is
    // rejected by EGL/GLES, retry once with the sampled+framebuffer base allocation.
    auto createGlTexture = [&]() {
        const EGLint attribs[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
        shared.eglImage = eglCreateImageKHR(eglDisplay, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID,
                                            eglGetNativeClientBufferANDROID(shared.buffer), attribs);
        if (shared.eglImage == EGL_NO_IMAGE_KHR) {
            FG_LOG("EGL AHardwareBuffer image import failed: 0x%x", static_cast<unsigned int>(eglGetError()));
            return false;
        }
        glGetError();
        glGenTextures(1, &shared.texture);
        glBindTexture(GL_TEXTURE_2D, shared.texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, shared.eglImage);
        glBindTexture(GL_TEXTURE_2D, 0);
        const GLenum textureError = glGetError();
        if (shared.texture == 0 || textureError != GL_NO_ERROR) {
            FG_LOG("GL AHardwareBuffer texture import failed: texture=%u error=0x%x",
                   shared.texture, textureError);
            return false;
        }
        return true;
    };
    if (!createGlTexture() && (!retryWithoutStorage() || !createGlTexture())) return false;

    if (!isOutput) {
        glGenFramebuffers(1, &shared.framebuffer);
        if (shared.framebuffer == 0) {
            FG_LOG("AHardwareBuffer framebuffer allocation failed");
            return false;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, shared.framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, shared.texture, 0);
        const GLenum framebufferStatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (framebufferStatus != GL_FRAMEBUFFER_COMPLETE) {
            FG_LOG("AHardwareBuffer framebuffer incomplete: 0x%x", framebufferStatus);
            return false;
        }
    }
    return true;
}

void FrameGen::destroyShared(Shared &shared, bool contextLost) {
    if (!contextLost) {
        if (shared.framebuffer) glDeleteFramebuffers(1, &shared.framebuffer);
        if (shared.texture) glDeleteTextures(1, &shared.texture);
    }
    if (shared.eglImage != EGL_NO_IMAGE_KHR && eglDisplay != EGL_NO_DISPLAY)
        eglDestroyImageKHR(eglDisplay, shared.eglImage);
    if (device != VK_NULL_HANDLE) {
        if (shared.view) vkDestroyImageView(device, shared.view, nullptr);
        if (shared.image) vkDestroyImage(device, shared.image, nullptr);
        if (shared.memory) vkFreeMemory(device, shared.memory, nullptr);
    }
    if (shared.buffer) AHardwareBuffer_release(shared.buffer);
    shared = Shared{};
}

void FrameGen::destroySized(bool contextLost) {
    if (device != VK_NULL_HANDLE) vkDeviceWaitIdle(device);
    for (auto &slot : slots) destroyShared(slot, contextLost);
    destroyShared(output, contextLost);
    width = height = 0;
    havePrevious = false;
    outputLayoutInitialized = false;
}

bool FrameGen::resize(int w, int h) {
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384) {
        FG_LOG("refusing invalid resize %dx%d", w, h);
        return false;
    }
    destroySized();
    width = w;
    height = h;
    for (auto &slot : slots)
        if (!createShared(slot, AHARDWAREBUFFER_FORMAT_R10G10B10A2_UNORM, VK_FORMAT_A2B10G10R10_UNORM_PACK32, false)) return false;
    if (!createShared(output, AHARDWAREBUFFER_FORMAT_R10G10B10A2_UNORM, VK_FORMAT_A2B10G10R10_UNORM_PACK32, true))
        return false;
    zerofg::Status status = engine->Resize(uint32_t(w), uint32_t(h), VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_A2B10G10R10_UNORM_PACK32);
    if (status != zerofg::Status::kSuccess) {
        FG_LOG("engine resize %dx%d failed: %d", w, h, (int)status);
        return false;
    }
    FG_LOG("generating at %dx%d", w, h);
    return true;
}

bool FrameGen::pushReal(EGLDisplay display, GLuint scene, int w, int h) {
    // A size the engine could not take is not retried, another size is (an in-game resolution change).
    if (deviceBroken || noVulkan) return false;
    if (broken) {
        if (w == failedWidth && h == failedHeight) return false;
        broken = false;
    }
    eglDisplay = display;
    if (!vulkanReady) {
        vulkanReady = true;
        if (!initVulkan()) {
            FG_LOG("unavailable on this device");
            broken = true;
            noVulkan = true;
            return false;
        }
    }
    if (quality != engineQuality) {
        // Another quality: a new engine (its working resources are made by the resize below).
        destroySized();
        engine.reset();
        if (!createEngine()) {
            broken = true;
            noVulkan = true;
            return false;
        }
        FG_LOG("quality: %s", quality ? "Quality (Zero)" : "Balanced (ReallyZero)");
    }
    if (w != width || h != height) {
        if (!resize(w, h)) {
            broken = true;
            failedWidth = w;
            failedHeight = h;
            destroySized();
            return false;
        }
    }

    // The scene into the next slot (the older of the two: the frame before the previous one is no longer needed).
    current = havePrevious ? 1 - current : current;
    if (!readFramebuffer) glGenFramebuffers(1, &readFramebuffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, readFramebuffer);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, scene, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, slots[current].framebuffer);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    slots[current].sequence = ++sequence;
    // GL orders this blit with later work in the same context. generate() performs
    // the CPU wait or imports the native fence immediately before Vulkan reads it.
    bool pair = havePrevious;
    havePrevious = true;
    return pair;
}

bool FrameGen::generate(float phase) {
    if (broken) return false;
    // The last generation is done before its command buffer and the engine's descriptors are reused (a frame ago at 2x:
    // no wait in practice), and its GPU time is read.
    if (vkWaitForFences(device, 1, &fence, VK_TRUE, 200ull * 1000 * 1000) != VK_SUCCESS) {
        broken = true;

        deviceBroken = true;
        return false;
    }
    if (timestamps != VK_NULL_HANDLE && timestampsWritten) {
        uint64_t ts[2] = {};
        if (vkGetQueryPoolResults(device, timestamps, 0, 2, sizeof(ts), ts, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
            lastGenerateMs = float(double(ts[1] - ts[0]) * timestampPeriod / 1e6);
    }
    VkSemaphore wait = VK_NULL_HANDLE;
    if (syncFiles) {
        // Vulkan waits on the GPU for GL: the copy of the real frame and every read of the last generated frame.
        EGLSyncKHR sync = eglCreateSyncKHR(eglDisplay, EGL_SYNC_NATIVE_FENCE_ANDROID, nullptr);
        glFlush();
        int fd = sync != EGL_NO_SYNC_KHR ? dupNativeFenceFd(eglDisplay, sync) : -1;
        if (sync != EGL_NO_SYNC_KHR) eglDestroySyncKHR(eglDisplay, sync);
        if (fd >= 0) {
            VkImportSemaphoreFdInfoKHR import{VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR};
            import.semaphore = glDone;
            import.flags = VK_SEMAPHORE_IMPORT_TEMPORARY_BIT;
            import.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
            import.fd = fd;
            if (importSemaphoreFd(device, &import) == VK_SUCCESS) wait = glDone;
            else {
                close(fd);
                glFinish();
            }
        } else {
            glFinish();
        }
    } else {
        glFinish();
    }
    if (!record(phase, wait)) {
        FG_LOG("generation failed");
        broken = true;

        deviceBroken = true;
        return false;
    }
    if (syncFiles) {
        // GL waits on the GPU for Vulkan before it samples the generated frame.
        int fd = -1;
        VkSemaphoreGetFdInfoKHR info{VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR};
        info.semaphore = vkDone;
        info.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
        if (getSemaphoreFd(device, &info, &fd) == VK_SUCCESS && fd >= 0) {
            const EGLint attribs[] = {EGL_SYNC_NATIVE_FENCE_FD_ANDROID, fd, EGL_NONE};
            EGLSyncKHR sync = eglCreateSyncKHR(eglDisplay, EGL_SYNC_NATIVE_FENCE_ANDROID, attribs);
            if (sync != EGL_NO_SYNC_KHR) {
                EGLBoolean waited = eglWaitSyncKHR(eglDisplay, sync, 0);
                eglDestroySyncKHR(eglDisplay, sync);
                if (waited != EGL_TRUE) {
                    FG_LOG("EGL wait-sync failed; waiting on Vulkan fence");
                    if (vkWaitForFences(device, 1, &fence, VK_TRUE, 200ull * 1000 * 1000) != VK_SUCCESS) {
                        broken = true;

                        deviceBroken = true;
                        return false;
                    }
                }
            } else {
                close(fd);
                if (vkWaitForFences(device, 1, &fence, VK_TRUE, 200ull * 1000 * 1000) != VK_SUCCESS) {
                    broken = true;

                    deviceBroken = true;
                    return false;
                }
            }
        } else {
            FG_LOG("Vulkan sync-FD export failed; disabling GPU synchronization fast path");
            if (vkWaitForFences(device, 1, &fence, VK_TRUE, 200ull * 1000 * 1000) != VK_SUCCESS) {
                broken = true;

                deviceBroken = true;
                return false;
            }
            // A failed export can leave vkDone's binary semaphore signaled. Do not
            // signal it again on the next frame; continue with the CPU fence fallback.
            syncFiles = false;
        }
    } else {
        if (vkWaitForFences(device, 1, &fence, VK_TRUE, 200ull * 1000 * 1000) != VK_SUCCESS) {
            broken = true;

            deviceBroken = true;
            return false;
        }
    }
    return true;
}

bool FrameGen::record(float phase, VkSemaphore wait) {
    Shared &previous = slots[1 - current];
    Shared &latest = slots[current];
    VkResult resetCommand = vkResetCommandBuffer(cmd, 0);
    if (resetCommand != VK_SUCCESS) {
        FG_LOG("reset command buffer failed: %d", (int)resetCommand);
        return false;
    }
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VkResult beginResult = vkBeginCommandBuffer(cmd, &begin);
    if (beginResult != VK_SUCCESS) {
        FG_LOG("begin command buffer failed: %d", (int)beginResult);
        return false;
    }
    if (timestamps != VK_NULL_HANDLE) {
        vkCmdResetQueryPool(cmd, timestamps, 0, 2);
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, timestamps, 0);
    }

    // Ownership of the shared buffers comes from GL (the foreign queue) and goes back to it afterwards.
    auto transfer = [&](VkImage image, VkImageLayout from, VkImageLayout to, uint32_t srcFamily, uint32_t dstFamily) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        const bool acquire = srcFamily == foreignFamily;
        // External ownership barriers use acquire/release access-mask semantics: an acquire
        // has no source access, while a release has no destination access. GL is synchronized
        // by the native-fence path (or glFinish fallback), not by these access masks.
        b.srcAccessMask = acquire ? 0 : (VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT);
        b.dstAccessMask = acquire ? (VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT) : 0;
        b.oldLayout = from;
        b.newLayout = to;
        b.srcQueueFamilyIndex = srcFamily;
        b.dstQueueFamilyIndex = dstFamily;
        b.image = image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        const VkPipelineStageFlags srcStage = acquire ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        const VkPipelineStageFlags dstStage = acquire ? VK_PIPELINE_STAGE_ALL_COMMANDS_BIT : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
        vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0,
                             nullptr, 1, &b);
    };
    const VkImageLayout read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    transfer(previous.image, VK_IMAGE_LAYOUT_GENERAL, read, foreignFamily, family);
    transfer(latest.image, VK_IMAGE_LAYOUT_GENERAL, read, foreignFamily, family);
    // The AHardwareBuffer starts with undefined contents, but after the first submitted
    // generation its layout is GENERAL when ownership returns from the foreign queue.
    const VkImageLayout outputOldLayout = outputLayoutInitialized ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED;
    transfer(output.image, outputOldLayout, VK_IMAGE_LAYOUT_GENERAL, foreignFamily, family);

    auto wrap = [&](const Shared &shared, VkImageLayout layout, VkFormat format) {
        zerofg::Image z;
        z.image = shared.image;
        z.view = shared.view;
        z.layout = layout;
        z.format = format;
        z.width = uint32_t(width);
        z.height = uint32_t(height);
        z.usage = shared.usage;
        z.tiling = VK_IMAGE_TILING_OPTIMAL;
        z.creation_facts_known = true;
        z.sequence = shared.sequence;
        return z;
    };
    zerofg::Status status = engine->Interpolate(cmd, 0, wrap(previous, read, VK_FORMAT_A2B10G10R10_UNORM_PACK32),
                                                wrap(latest, read, VK_FORMAT_A2B10G10R10_UNORM_PACK32), phase,
                                                wrap(output, VK_IMAGE_LAYOUT_GENERAL, VK_FORMAT_A2B10G10R10_UNORM_PACK32));

    transfer(previous.image, read, VK_IMAGE_LAYOUT_GENERAL, family, foreignFamily);
    transfer(latest.image, read, VK_IMAGE_LAYOUT_GENERAL, family, foreignFamily);
    transfer(output.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, family, foreignFamily);
    if (timestamps != VK_NULL_HANDLE) {
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamps, 1);
        timestampsWritten = true;
    }
    VkResult endResult = vkEndCommandBuffer(cmd);
    if (endResult != VK_SUCCESS) {
        FG_LOG("end command buffer failed: %d", (int)endResult);
        return false;
    }
    if (status != zerofg::Status::kSuccess) {
        FG_LOG("interpolate: %d", (int)status);
        return false;
    }
    // Reset only once recording and interpolation have succeeded. Resetting earlier leaves
    // an unsignaled fence behind if a recording error prevents submission.
    VkResult resetFence = vkResetFences(device, 1, &fence);
    if (resetFence != VK_SUCCESS) {
        FG_LOG("reset fence failed: %d", (int)resetFence);
        return false;
    }
    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.waitSemaphoreCount = wait != VK_NULL_HANDLE ? 1 : 0;
    si.pWaitSemaphores = &wait;
    si.pWaitDstStageMask = &waitStage;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    si.signalSemaphoreCount = syncFiles ? 1 : 0;
    si.pSignalSemaphores = &vkDone;
    VkResult submitResult = vkQueueSubmit(queue, 1, &si, fence);
    if (submitResult != VK_SUCCESS) {
        FG_LOG("queue submit failed: %d", (int)submitResult);
        return false;
    }
    outputLayoutInitialized = true;
    return true;
}

void FrameGen::destroy(bool contextLost) {
    destroySized(contextLost);
    if (readFramebuffer && !contextLost) glDeleteFramebuffers(1, &readFramebuffer);
    readFramebuffer = 0;
    engine.reset();
    if (device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device);
        if (fence) vkDestroyFence(device, fence, nullptr);
        if (glDone) vkDestroySemaphore(device, glDone, nullptr);
        if (vkDone) vkDestroySemaphore(device, vkDone, nullptr);
        vkDone = VK_NULL_HANDLE;
        if (timestamps) vkDestroyQueryPool(device, timestamps, nullptr);
        glDone = VK_NULL_HANDLE;
        timestamps = VK_NULL_HANDLE;
        timestampsWritten = false;
        if (pool) vkDestroyCommandPool(device, pool, nullptr);
        vkDestroyDevice(device, nullptr);
    }
    if (instance != VK_NULL_HANDLE) vkDestroyInstance(instance, nullptr);
    fence = VK_NULL_HANDLE;
    pool = VK_NULL_HANDLE;
    cmd = VK_NULL_HANDLE;
    device = VK_NULL_HANDLE;
    instance = VK_NULL_HANDLE;
    vulkanReady = false;
    broken = false;
    deviceBroken = false;
}
