#include <vulkan/vulkan.h>

#include <jni.h>
#include <dlfcn.h>
#include <android/log.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <fcntl.h>
#include <pthread.h>
#include <android/api-level.h>
#include "../adrenotools/include/adrenotools/driver.h"

#define LOG_TAG "WinlatorVulkan"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

static VkInstance instance = VK_NULL_HANDLE;
static VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
static PFN_vkGetPhysicalDeviceProperties getPhysicalDeviceProperties;
static PFN_vkEnumerateDeviceExtensionProperties enumerateDeviceExtensionProperties;
static PFN_vkEnumeratePhysicalDevices enumeratePhysicalDevices;
static PFN_vkDestroyInstance destroyInstance;
static void *vulkan_handle;
static pthread_mutex_t vulkan_mutex = PTHREAD_MUTEX_INITIALIZER;

static void clear_jni_exception(JNIEnv *env) {
    if ((*env)->ExceptionCheck(env))
        (*env)->ExceptionClear(env);
}

static char *copy_jstring(JNIEnv *env, jstring value) {
    if (!value)
        return NULL;

    const char *utf = (*env)->GetStringUTFChars(env, value, NULL);
    if (!utf) {
        clear_jni_exception(env);
        return NULL;
    }

    char *copy = strdup(utf);
    (*env)->ReleaseStringUTFChars(env, value, utf);
    return copy;
}

static char *get_native_library_dir(JNIEnv *env, jobject context) {
    if (!context)
        return NULL;

    jclass appUtils = (*env)->FindClass(env, "com/winlator/cmod/core/AppUtils");
    if (!appUtils || (*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        return NULL;
    }

    jmethodID method = (*env)->GetStaticMethodID(
        env, appUtils, "getNativeLibDir",
        "(Landroid/content/Context;)Ljava/lang/String;");
    if (!method || (*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        (*env)->DeleteLocalRef(env, appUtils);
        return NULL;
    }

    jstring value = (jstring)(*env)->CallStaticObjectMethod(env, appUtils, method, context);
    char *path = NULL;
    if (!(*env)->ExceptionCheck(env))
        path = copy_jstring(env, value);
    else
        clear_jni_exception(env);

    if (value)
        (*env)->DeleteLocalRef(env, value);
    (*env)->DeleteLocalRef(env, appUtils);
    return path;
}

static char *get_driver_path(JNIEnv *env, jobject context, const char *driver_name) {
    if (!context || !driver_name)
        return NULL;

    jclass contextClass = (*env)->GetObjectClass(env, context);
    if (!contextClass || (*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        return NULL;
    }

    jmethodID getFilesDir = (*env)->GetMethodID(
        env, contextClass, "getFilesDir", "()Ljava/io/File;");
    if (!getFilesDir || (*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        (*env)->DeleteLocalRef(env, contextClass);
        return NULL;
    }

    jobject filesDir = (*env)->CallObjectMethod(env, context, getFilesDir);
    if (!filesDir || (*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        (*env)->DeleteLocalRef(env, contextClass);
        return NULL;
    }

    jclass fileClass = (*env)->GetObjectClass(env, filesDir);
    jmethodID getAbsolutePath = fileClass ? (*env)->GetMethodID(
        env, fileClass, "getAbsolutePath", "()Ljava/lang/String;") : NULL;
    if (!getAbsolutePath || (*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        if (fileClass)
            (*env)->DeleteLocalRef(env, fileClass);
        (*env)->DeleteLocalRef(env, filesDir);
        (*env)->DeleteLocalRef(env, contextClass);
        return NULL;
    }

    jstring absolutePath = (jstring)(*env)->CallObjectMethod(env, filesDir, getAbsolutePath);
    char *basePath = NULL;
    if (absolutePath && !(*env)->ExceptionCheck(env))
        basePath = copy_jstring(env, absolutePath);
    else
        clear_jni_exception(env);

    char *driverPath = NULL;
    if (basePath && asprintf(&driverPath, "%s/contents/adrenotools/%s/",
                             basePath, driver_name) < 0)
        driverPath = NULL;

    free(basePath);
    if (absolutePath)
        (*env)->DeleteLocalRef(env, absolutePath);
    (*env)->DeleteLocalRef(env, fileClass);
    (*env)->DeleteLocalRef(env, filesDir);
    (*env)->DeleteLocalRef(env, contextClass);
    return driverPath;
}

static char *get_library_name(JNIEnv *env, jobject context, const char *driver_name) {
    if (!context || !driver_name)
        return NULL;

    jclass managerClass = (*env)->FindClass(
        env, "com/winlator/cmod/contents/AdrenotoolsManager");
    if (!managerClass || (*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        return NULL;
    }

    jmethodID constructor = (*env)->GetMethodID(
        env, managerClass, "<init>", "(Landroid/content/Context;)V");
    if (!constructor || (*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        (*env)->DeleteLocalRef(env, managerClass);
        return NULL;
    }

    jmethodID getLibraryName = (*env)->GetMethodID(
        env, managerClass, "getLibraryName", "(Ljava/lang/String;)Ljava/lang/String;");
    if (!getLibraryName || (*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        (*env)->DeleteLocalRef(env, managerClass);
        return NULL;
    }

    jobject manager = (*env)->NewObject(env, managerClass, constructor, context);
    if (!manager || (*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        if (manager)
            (*env)->DeleteLocalRef(env, manager);
        (*env)->DeleteLocalRef(env, managerClass);
        return NULL;
    }

    jstring driverName = (*env)->NewStringUTF(env, driver_name);
    if (!driverName || (*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        if (driverName)
            (*env)->DeleteLocalRef(env, driverName);
        (*env)->DeleteLocalRef(env, manager);
        (*env)->DeleteLocalRef(env, managerClass);
        return NULL;
    }

    jstring libraryName = (jstring)(*env)->CallObjectMethod(
        env, manager, getLibraryName, driverName);
    char *name = NULL;
    if (libraryName && !(*env)->ExceptionCheck(env))
        name = copy_jstring(env, libraryName);
    else
        clear_jni_exception(env);

    if (libraryName)
        (*env)->DeleteLocalRef(env, libraryName);
    (*env)->DeleteLocalRef(env, driverName);
    (*env)->DeleteLocalRef(env, manager);
    (*env)->DeleteLocalRef(env, managerClass);
    return name;
}

static void destroy_vulkan_state(void) {
    if (instance != VK_NULL_HANDLE && destroyInstance)
        destroyInstance(instance, NULL);

    instance = VK_NULL_HANDLE;
    physicalDevice = VK_NULL_HANDLE;
    getPhysicalDeviceProperties = NULL;
    enumerateDeviceExtensionProperties = NULL;
    enumeratePhysicalDevices = NULL;
    destroyInstance = NULL;

    if (vulkan_handle)
        dlclose(vulkan_handle);
    vulkan_handle = NULL;
}

static void init_original_vulkan(void) {
    vulkan_handle = dlopen("/system/lib64/libvulkan.so", RTLD_LOCAL | RTLD_NOW);
}

static void init_vulkan(JNIEnv *env, jobject context, const char *driver_name) {
    char *driver_path = get_driver_path(env, context, driver_name);
    char *library_name = NULL;
    char *native_library_dir = NULL;
    char *tmpdir = NULL;

    if (driver_path && access(driver_path, F_OK) == 0) {
        library_name = get_library_name(env, context, driver_name);
        native_library_dir = get_native_library_dir(env, context);

        if (library_name && native_library_dir &&
            asprintf(&tmpdir, "%s%s", driver_path, "temp") >= 0) {
            if (mkdir(tmpdir, S_IRWXU | S_IRWXG) != 0 && access(tmpdir, F_OK) != 0) {
                free(tmpdir);
                tmpdir = NULL;
            }
        }
    }

    if (driver_path && library_name && native_library_dir && tmpdir) {
        vulkan_handle = adrenotools_open_libvulkan(
            RTLD_LOCAL | RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM,
            tmpdir, native_library_dir, driver_path, library_name, NULL, NULL);
    }

    if (!vulkan_handle) {
        LOGE("Custom Vulkan loader unavailable for '%s'; falling back to system loader",
             driver_name ? driver_name : "(null)");
        init_original_vulkan();
    }

    free(tmpdir);
    free(native_library_dir);
    free(library_name);
    free(driver_path);
}

static VkResult create_instance(jstring driverName, JNIEnv *env, jobject context) {
    char *driver_name = copy_jstring(env, driverName);
    if ((*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        free(driver_name);
        driver_name = NULL;
    }

    if (driver_name && strcmp(driver_name, "System") != 0)
        init_vulkan(env, context, driver_name);
    else
        init_original_vulkan();
    free(driver_name);

    if (!vulkan_handle)
        return VK_ERROR_INITIALIZATION_FAILED;

    PFN_vkGetInstanceProcAddr gip =
        (PFN_vkGetInstanceProcAddr)dlsym(vulkan_handle, "vkGetInstanceProcAddr");
    PFN_vkCreateInstance createInstance =
        (PFN_vkCreateInstance)dlsym(vulkan_handle, "vkCreateInstance");
    PFN_vkEnumerateInstanceVersion enumerateInstanceVersion =
        (PFN_vkEnumerateInstanceVersion)dlsym(vulkan_handle, "vkEnumerateInstanceVersion");

    if (!gip || !createInstance) {
        LOGE("Vulkan loader is missing required entry points");
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    VkApplicationInfo appInfo = {};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "Winlator";
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName = "Winlator";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = VK_API_VERSION_1_0;

    // This probe only needs Vulkan 1.0 instance functionality. Do not request
    // the loader's maximum version: that can exceed the headers/API contract
    // expected by this Winlator build and is unnecessary for physical-device
    // properties and extension enumeration.

    VkInstanceCreateInfo createInfo = {};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &appInfo;

    VkResult result = createInstance(&createInfo, NULL, &instance);
    if (result != VK_SUCCESS) {
        instance = VK_NULL_HANDLE;
        return result;
    }

    getPhysicalDeviceProperties = (PFN_vkGetPhysicalDeviceProperties)
        gip(instance, "vkGetPhysicalDeviceProperties");
    destroyInstance = (PFN_vkDestroyInstance)gip(instance, "vkDestroyInstance");
    enumerateDeviceExtensionProperties = (PFN_vkEnumerateDeviceExtensionProperties)
        gip(instance, "vkEnumerateDeviceExtensionProperties");
    enumeratePhysicalDevices = (PFN_vkEnumeratePhysicalDevices)
        gip(instance, "vkEnumeratePhysicalDevices");

    if (!getPhysicalDeviceProperties || !destroyInstance ||
        !enumerateDeviceExtensionProperties || !enumeratePhysicalDevices) {
        LOGE("Vulkan instance is missing required physical-device entry points");
        if (destroyInstance)
            destroyInstance(instance, NULL);
        instance = VK_NULL_HANDLE;
        destroyInstance = NULL;
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    return VK_SUCCESS;
}

static VkResult enumerate_physical_devices(void) {
    uint32_t deviceCount = 0;
    VkResult result = enumeratePhysicalDevices(instance, &deviceCount, NULL);
    if (result != VK_SUCCESS)
        return result;
    if (deviceCount == 0)
        return VK_ERROR_INITIALIZATION_FAILED;

    VkPhysicalDevice *devices = calloc(deviceCount, sizeof(VkPhysicalDevice));
    if (!devices)
        return VK_ERROR_OUT_OF_HOST_MEMORY;

    result = enumeratePhysicalDevices(instance, &deviceCount, devices);
    if (result == VK_SUCCESS && deviceCount > 0)
        physicalDevice = devices[0];
    free(devices);

    if (result != VK_SUCCESS)
        return result;
    return physicalDevice != VK_NULL_HANDLE ? VK_SUCCESS : VK_ERROR_INITIALIZATION_FAILED;
}

static jobjectArray empty_string_array(JNIEnv *env) {
    jclass stringClass = (*env)->FindClass(env, "java/lang/String");
    if (!stringClass || (*env)->ExceptionCheck(env)) {
        clear_jni_exception(env);
        return NULL;
    }
    jobjectArray array = (*env)->NewObjectArray(env, 0, stringClass, NULL);
    (*env)->DeleteLocalRef(env, stringClass);
    return array;
}

JNIEXPORT jstring JNICALL
Java_com_winlator_cmod_core_GPUInformation_getVulkanVersion(
    JNIEnv *env, jclass obj, jstring driverName, jobject context) {
    (void)obj;
    char version[32] = "Unknown";
    VkPhysicalDeviceProperties props = {};

    pthread_mutex_lock(&vulkan_mutex);
    destroy_vulkan_state();
    VkResult result = create_instance(driverName, env, context);
    if (result == VK_SUCCESS)
        result = enumerate_physical_devices();
    if (result == VK_SUCCESS) {
        getPhysicalDeviceProperties(physicalDevice, &props);
        snprintf(version, sizeof(version), "%u.%u.%u",
                 VK_VERSION_MAJOR(props.apiVersion),
                 VK_VERSION_MINOR(props.apiVersion),
                 VK_VERSION_PATCH(props.apiVersion));
    } else {
        LOGE("Unable to query Vulkan version: VkResult %d", result);
    }
    destroy_vulkan_state();
    pthread_mutex_unlock(&vulkan_mutex);
    return (*env)->NewStringUTF(env, version);
}

JNIEXPORT jint JNICALL
Java_com_winlator_cmod_core_GPUInformation_getVendorID(
    JNIEnv *env, jclass obj, jstring driverName, jobject context) {
    (void)obj;
    uint32_t vendorID = 0;
    VkPhysicalDeviceProperties props = {};

    pthread_mutex_lock(&vulkan_mutex);
    destroy_vulkan_state();
    VkResult result = create_instance(driverName, env, context);
    if (result == VK_SUCCESS)
        result = enumerate_physical_devices();
    if (result == VK_SUCCESS) {
        getPhysicalDeviceProperties(physicalDevice, &props);
        vendorID = props.vendorID;
    } else {
        LOGE("Unable to query Vulkan vendor: VkResult %d", result);
    }
    destroy_vulkan_state();
    pthread_mutex_unlock(&vulkan_mutex);
    return (jint)vendorID;
}

JNIEXPORT jstring JNICALL
Java_com_winlator_cmod_core_GPUInformation_getRenderer(
    JNIEnv *env, jclass obj, jstring driverName, jobject context) {
    (void)obj;
    char renderer[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE + 1] = "Unknown";
    VkPhysicalDeviceProperties props = {};

    pthread_mutex_lock(&vulkan_mutex);
    destroy_vulkan_state();
    VkResult result = create_instance(driverName, env, context);
    if (result == VK_SUCCESS)
        result = enumerate_physical_devices();
    if (result == VK_SUCCESS) {
        getPhysicalDeviceProperties(physicalDevice, &props);
        memcpy(renderer, props.deviceName, VK_MAX_PHYSICAL_DEVICE_NAME_SIZE);
        renderer[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE] = '\0';
    } else {
        LOGE("Unable to query Vulkan renderer: VkResult %d", result);
    }
    destroy_vulkan_state();
    pthread_mutex_unlock(&vulkan_mutex);
    return (*env)->NewStringUTF(env, renderer);
}

JNIEXPORT jobjectArray JNICALL
Java_com_winlator_cmod_core_GPUInformation_enumerateExtensions(
    JNIEnv *env, jclass obj, jstring driverName, jobject context) {
    (void)obj;
    jobjectArray extensions = NULL;
    VkExtensionProperties *properties = NULL;
    uint32_t extensionCount = 0;

    pthread_mutex_lock(&vulkan_mutex);
    destroy_vulkan_state();
    VkResult result = create_instance(driverName, env, context);
    if (result == VK_SUCCESS)
        result = enumerate_physical_devices();
    if (result == VK_SUCCESS)
        result = enumerateDeviceExtensionProperties(physicalDevice, NULL,
                                                      &extensionCount, NULL);

    if (result == VK_SUCCESS && extensionCount > 0) {
        properties = calloc(extensionCount, sizeof(VkExtensionProperties));
        if (!properties)
            result = VK_ERROR_OUT_OF_HOST_MEMORY;
    }

    if (result == VK_SUCCESS && extensionCount > 0)
        result = enumerateDeviceExtensionProperties(physicalDevice, NULL,
                                                      &extensionCount, properties);

    if (result == VK_SUCCESS) {
        jclass stringClass = (*env)->FindClass(env, "java/lang/String");
        if (stringClass && !(*env)->ExceptionCheck(env)) {
            if (extensionCount > (uint32_t)INT_MAX) {
                result = VK_ERROR_OUT_OF_HOST_MEMORY;
            } else {
                extensions = (*env)->NewObjectArray(env, (jsize)extensionCount,
                                                     stringClass, NULL);
                if (!extensions || (*env)->ExceptionCheck(env))
                    clear_jni_exception(env);
            }
            (*env)->DeleteLocalRef(env, stringClass);
            if (extensions) {
                for (uint32_t i = 0; i < extensionCount; i++) {
                    jstring name = (*env)->NewStringUTF(env, properties[i].extensionName);
                    if (!name || (*env)->ExceptionCheck(env)) {
                        clear_jni_exception(env);
                        extensions = NULL;
                        break;
                    }
                    (*env)->SetObjectArrayElement(env, extensions, (jsize)i, name);
                    (*env)->DeleteLocalRef(env, name);
                    if ((*env)->ExceptionCheck(env)) {
                        clear_jni_exception(env);
                        extensions = NULL;
                        break;
                    }
                }
            }
        } else {
            clear_jni_exception(env);
        }
    } else {
        LOGE("Unable to enumerate Vulkan extensions: VkResult %d", result);
    }

    free(properties);
    destroy_vulkan_state();
    pthread_mutex_unlock(&vulkan_mutex);

    if (!extensions)
        extensions = empty_string_array(env);
    return extensions;
}
