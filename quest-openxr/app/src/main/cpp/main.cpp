#include <android_native_app_glue.h>
#include <android/log.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <array>
#include <vector>
#include <cstring>
#include <algorithm>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "MiniVRQuest", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "MiniVRQuest", __VA_ARGS__)

struct EyeSwapchain {
    XrSwapchain handle{XR_NULL_HANDLE};
    uint32_t width{0}, height{0};
    std::vector<XrSwapchainImageOpenGLESKHR> images;
    std::vector<GLuint> framebuffers;
};

struct App {
    android_app* android{nullptr};
    EGLDisplay display{EGL_NO_DISPLAY};
    EGLConfig config{nullptr};
    EGLContext context{EGL_NO_CONTEXT};
    EGLSurface surface{EGL_NO_SURFACE};
    XrInstance instance{XR_NULL_HANDLE};
    XrSystemId system{XR_NULL_SYSTEM_ID};
    XrSession session{XR_NULL_HANDLE};
    XrSpace space{XR_NULL_HANDLE};
    XrSessionState sessionState{XR_SESSION_STATE_UNKNOWN};
    bool running{true};
    bool sessionRunning{false};
    std::vector<XrViewConfigurationView> viewConfig;
    std::vector<EyeSwapchain> eyes;
};

static bool initEgl(App& a) {
    a.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (a.display == EGL_NO_DISPLAY || !eglInitialize(a.display, nullptr, nullptr)) return false;
    const EGLint attrs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLint count = 0;
    if (!eglChooseConfig(a.display, attrs, &a.config, 1, &count) || count < 1) return false;
    const EGLint ctxAttrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    a.context = eglCreateContext(a.display, a.config, EGL_NO_CONTEXT, ctxAttrs);
    const EGLint pbAttrs[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    a.surface = eglCreatePbufferSurface(a.display, a.config, pbAttrs);
    return a.context != EGL_NO_CONTEXT && a.surface != EGL_NO_SURFACE &&
           eglMakeCurrent(a.display, a.surface, a.surface, a.context);
}

static void destroySwapchains(App& a) {
    for (auto& eye : a.eyes) {
        if (!eye.framebuffers.empty()) glDeleteFramebuffers((GLsizei)eye.framebuffers.size(), eye.framebuffers.data());
        if (eye.handle != XR_NULL_HANDLE) xrDestroySwapchain(eye.handle);
    }
    a.eyes.clear();
}

static bool createSwapchains(App& a) {
    uint32_t count = 0;
    if (XR_FAILED(xrEnumerateViewConfigurationViews(a.instance, a.system,
            XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &count, nullptr)) || count < 2) return false;
    a.viewConfig.assign(count, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    if (XR_FAILED(xrEnumerateViewConfigurationViews(a.instance, a.system,
            XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, count, &count, a.viewConfig.data()))) return false;
    int64_t format = GL_RGBA8;
    uint32_t formatCount = 0;
    xrEnumerateSwapchainFormats(a.session, 0, &formatCount, nullptr);
    std::vector<int64_t> formats(formatCount);
    xrEnumerateSwapchainFormats(a.session, formatCount, &formatCount, formats.data());
    if (std::find(formats.begin(), formats.end(), format) == formats.end()) return false;

    for (const auto& v : a.viewConfig) {
        EyeSwapchain eye;
        eye.width = v.recommendedImageRectWidth;
        eye.height = v.recommendedImageRectHeight;
        XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        ci.format = format; ci.sampleCount = v.recommendedSwapchainSampleCount;
        ci.width = eye.width; ci.height = eye.height; ci.faceCount = 1; ci.arraySize = 1; ci.mipCount = 1;
        if (XR_FAILED(xrCreateSwapchain(a.session, &ci, &eye.handle))) return false;
        uint32_t n = 0;
        xrEnumerateSwapchainImages(eye.handle, 0, &n, nullptr);
        eye.images.assign(n, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR});
        xrEnumerateSwapchainImages(eye.handle, n, &n,
            reinterpret_cast<XrSwapchainImageBaseHeader*>(eye.images.data()));
        eye.framebuffers.resize(n);
        glGenFramebuffers((GLsizei)n, eye.framebuffers.data());
        a.eyes.push_back(std::move(eye));
    }
    return true;
}

static bool createSession(App& a) {
    if (!initEgl(a)) return false;
    XrGraphicsBindingOpenGLESAndroidKHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
    binding.display = a.display; binding.config = a.config; binding.context = a.context;
    XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO};
    sci.next = &binding; sci.systemId = a.system;
    if (XR_FAILED(xrCreateSession(a.instance, &sci, &a.session))) return false;
    XrReferenceSpaceCreateInfo ri{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    ri.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    ri.poseInReferenceSpace.orientation.w = 1.0f;
    if (XR_FAILED(xrCreateReferenceSpace(a.session, &ri, &a.space))) return false;
    return createSwapchains(a);
}

static bool initOpenXr(App& a) {
    PFN_xrInitializeLoaderKHR initializeLoader = nullptr;
    if (XR_SUCCEEDED(xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR",
            reinterpret_cast<PFN_xrVoidFunction*>(&initializeLoader))) && initializeLoader) {
        XrLoaderInitInfoAndroidKHR loaderInfo{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
        loaderInfo.applicationVM = a.android->activity->vm;
        loaderInfo.applicationContext = a.android->activity->clazz;
        if (XR_FAILED(initializeLoader(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&loaderInfo)))) return false;
    }

    const char* extensions[] = {XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME,
        XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME};
    XrInstanceCreateInfo ici{XR_TYPE_INSTANCE_CREATE_INFO};
    ici.enabledExtensionCount = 2; ici.enabledExtensionNames = extensions;
    std::strncpy(ici.applicationInfo.applicationName, "MiniVR Quest", XR_MAX_APPLICATION_NAME_SIZE - 1);
    ici.applicationInfo.applicationVersion = 1;
    std::strncpy(ici.applicationInfo.engineName, "MiniVR Native", XR_MAX_ENGINE_NAME_SIZE - 1);
    ici.applicationInfo.engineVersion = 1;
    ici.applicationInfo.apiVersion = XR_CURRENT_API_VERSION;
    XrInstanceCreateInfoAndroidKHR androidInfo{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
    androidInfo.applicationVM = a.android->activity->vm;
    androidInfo.applicationActivity = a.android->activity->clazz;
    ici.next = &androidInfo;
    if (XR_FAILED(xrCreateInstance(&ici, &a.instance))) return false;
    XrSystemGetInfo sgi{XR_TYPE_SYSTEM_GET_INFO};
    sgi.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    if (XR_FAILED(xrGetSystem(a.instance, &sgi, &a.system))) return false;
    return true;
}

static void renderFrame(App& a) {
    XrFrameWaitInfo wi{XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState fs{XR_TYPE_FRAME_STATE};
    if (XR_FAILED(xrWaitFrame(a.session, &wi, &fs))) return;
    XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO};
    if (XR_FAILED(xrBeginFrame(a.session, &bi))) return;

    std::vector<XrView> views(a.eyes.size(), {XR_TYPE_VIEW});
    XrViewState vs{XR_TYPE_VIEW_STATE};
    XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO};
    li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    li.displayTime = fs.predictedDisplayTime; li.space = a.space;
    uint32_t viewCount = 0;
    const XrResult located = xrLocateViews(a.session, &li, &vs,
        (uint32_t)views.size(), &viewCount, views.data());

    std::vector<XrCompositionLayerProjectionView> projectionViews;
    if (XR_SUCCEEDED(located) && viewCount == a.eyes.size()) {
        projectionViews.resize(viewCount);
        for (uint32_t i = 0; i < viewCount; ++i) {
            auto& eye = a.eyes[i];
            uint32_t index = 0;
            XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            if (XR_FAILED(xrAcquireSwapchainImage(eye.handle, &ai, &index))) continue;
            XrSwapchainImageWaitInfo swi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            swi.timeout = XR_INFINITE_DURATION;
            if (XR_FAILED(xrWaitSwapchainImage(eye.handle, &swi))) continue;
            glBindFramebuffer(GL_FRAMEBUFFER, eye.framebuffers[index]);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                eye.images[index].image, 0);
            glViewport(0, 0, (GLsizei)eye.width, (GLsizei)eye.height);
            const float tint = i == 0 ? 0.025f : 0.035f;
            glClearColor(0.005f, tint, 0.065f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            xrReleaseSwapchainImage(eye.handle, &release);

            auto& pv = projectionViews[i];
            pv.type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
            pv.pose = views[i].pose; pv.fov = views[i].fov;
            pv.subImage.swapchain = eye.handle;
            pv.subImage.imageRect.offset = {0, 0};
            pv.subImage.imageRect.extent = {(int32_t)eye.width, (int32_t)eye.height};
            pv.subImage.imageArrayIndex = 0;
        }
    }
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.space = a.space;
    layer.viewCount = (uint32_t)projectionViews.size();
    layer.views = projectionViews.data();
    XrFrameEndInfo ei{XR_TYPE_FRAME_END_INFO};
    ei.displayTime = fs.predictedDisplayTime;
    ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    if (!projectionViews.empty()) { ei.layerCount = 1; const XrCompositionLayerBaseHeader* layers[] = {
        reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer)}; ei.layers = layers; }
    xrEndFrame(a.session, &ei);
}

static void pollEvents(App& a) {
    XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    while (xrPollEvent(a.instance, &event) == XR_SUCCESS) {
        if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            auto* changed = reinterpret_cast<XrEventDataSessionStateChanged*>(&event);
            a.sessionState = changed->state;
            if (changed->state == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
                begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                a.sessionRunning = XR_SUCCEEDED(xrBeginSession(a.session, &begin));
            } else if (changed->state == XR_SESSION_STATE_STOPPING) {
                xrEndSession(a.session); a.sessionRunning = false;
            } else if (changed->state == XR_SESSION_STATE_EXITING ||
                       changed->state == XR_SESSION_STATE_LOSS_PENDING) a.running = false;
        }
        event = {XR_TYPE_EVENT_DATA_BUFFER};
    }
}

static void handleCmd(android_app* app, int32_t cmd) {
    auto* a = static_cast<App*>(app->userData);
    if (!a) return;
    if (cmd == APP_CMD_DESTROY) a->running = false;
}

void android_main(android_app* android) {
    app_dummy();
    App a; a.android = android;
    android->userData = &a; android->onAppCmd = handleCmd;
    if (!initOpenXr(a)) { LOGE("OpenXR initialization failed"); return; }
    if (!createSession(a)) { LOGE("OpenXR session/swapchain creation failed"); return; }
    LOGI("MiniVR Quest OpenXR session initialized");
    while (a.running) {
        int events = 0;
        while (ALooper_pollOnce(a.sessionRunning ? 0 : 100, nullptr, &events, nullptr) >= 0) {
            if (android->destroyRequested) { a.running = false; break; }
        }
        pollEvents(a);
        if (a.sessionRunning) renderFrame(a);
    }
    destroySwapchains(a);
    if (a.space != XR_NULL_HANDLE) xrDestroySpace(a.space);
    if (a.session != XR_NULL_HANDLE) xrDestroySession(a.session);
    if (a.instance != XR_NULL_HANDLE) xrDestroyInstance(a.instance);
    if (a.display != EGL_NO_DISPLAY) {
        eglMakeCurrent(a.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (a.surface != EGL_NO_SURFACE) eglDestroySurface(a.display, a.surface);
        if (a.context != EGL_NO_CONTEXT) eglDestroyContext(a.display, a.context);
        eglTerminate(a.display);
    }
    LOGI("MiniVR Quest shutdown");
}
