#include <android_native_app_glue.h>
#include <android/log.h>
#include <android/bitmap.h>
#include <jni.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <array>
#include <vector>
#include <cstring>
#include <string>
#include <algorithm>
#include <cmath>
#include <random>
#include <chrono>
#include "depth_brush.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "MiniVRQuest", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "MiniVRQuest", __VA_ARGS__)

struct EyeSwapchain {
    XrSwapchain handle{XR_NULL_HANDLE};
    uint32_t width{0}, height{0};
    std::vector<XrSwapchainImageOpenGLESKHR> images;
    std::vector<GLuint> framebuffers;

};

struct ParticleBatch { std::array<float,22> params{}; GLuint vbo{0}; int count{0}; };
struct App {
    bool editor=false,editorPanel=false,editorSaving=false,editorAimValid=false,editorBrushVisible=false,editorArmed=false;
    int editorMode=1,editorStrength=50; float editorRadius=4.f;
    XrVector3f editorAimDirection{},editorAimPosition{}; XrVector2f editorBrushUV{},editorLastUV{};
    DepthBrush editorDepth;
    GLuint particleProgram{0};
    std::vector<ParticleBatch> particleBatches;
    android_app* android{nullptr};
    EGLDisplay display{EGL_NO_DISPLAY};
    EGLConfig config{nullptr};
    EGLContext context{EGL_NO_CONTEXT};
    EGLSurface surface{EGL_NO_SURFACE};
    XrInstance instance{XR_NULL_HANDLE};
    XrSystemId system{XR_NULL_SYSTEM_ID};
    XrSession session{XR_NULL_HANDLE};
    XrSpace space{XR_NULL_HANDLE};
    XrSpace controllerAimSpace{XR_NULL_HANDLE};
    XrSessionState sessionState{XR_SESSION_STATE_UNKNOWN};
    bool running{true};
    bool sessionRunning{false};
    bool resumed{false};
    bool windowReady{false};
    std::vector<XrViewConfigurationView> viewConfig;
    std::vector<EyeSwapchain> eyes;
    GLuint panoramaProgram{0};
    int parallaxIterations=12;
    int depthRenderMode=0;
    GLuint panoramaTexture{0};
    GLuint motionTextures[4]{};
    std::array<float,12> motionParams{};
    std::array<float,10> chromaParams{};
    int motionMasks[4]{};
    float motionTime{0.f};
    GLuint panoramaVbo{0};



    float depthStrength{.75f};
    float depthMotionGain{1.f},depthRotationGain{1.f},sceneRotationSpeed{0.f};
    float autoRotationPhase{0.f};
    float depthNonlinear{.5f};
    bool progressiveActive{false};
    bool inTour{false};
    bool tourMenu{false};
    int extraPanel{0};
    int activeTourIndex{0};
    float stickX{0.f},stickY{0.f},lookX{0.f},lookY{0.f};
    float lookYaw{0.f},lookPitch{0.f};
    int classroomMode{0},classroomTour{-1},classroomScene{-1};
    bool classroomActive{false},classroomHide{false};
    float classroomStamp{-1.f},classroomViewYaw{0.f},classroomViewPitch{0.f},classroomViewFov{75.f};
    bool classroomViewPending{false},classroomTurning{false};
    float classroomTurnTime{0.f},classroomTurnDuration{1.f},classroomFromYaw{0.f},classroomFromPitch{0.f},classroomToYaw{0.f},classroomToPitch{0.f};
    bool startGazePending{false};
    XrVector2f startGaze{};
    std::vector<float> cameraTrack;
    float trackYaw=0.f,trackPitch=0.f;
    float trackZoomScale=1.f;
    float trackTime=-1.f;
    bool trackWasPlaying=false;
    bool grabActive{false},rayValid{false};
    XrVector3f grabDirection{},rayStart{},rayEnd{},lookMotion{};
    float grabDeltaX{0.f},grabDeltaY{0.f};
    GLuint rayProgram{0};
    XrVector3f virtualOffset{0.f,0.f,0.f};
    std::chrono::steady_clock::time_point sceneStarted=std::chrono::steady_clock::now();
    bool progressiveTour{false};
    bool progressiveDepthApplied{false};
    GLuint depthTexture{0};
    GLuint menuTexture{0};
    GLuint menuUploadTexture{0};
    std::string menuContentStamp;
    GLuint menuProgram{0};
    GLuint menuMesh{0};
    XrQuaternionf menuOrientation{0.f,0.f,0.f,1.f};
    XrVector3f menuCenter{};
    bool menuAnchored{false};
    int menuLayout{0};
    int menuCardCount{0};
    int educationMode{0};
    float menuHover{0.f};
    bool hasDepthMap{false};
    bool hasMenuTexture{false};
    bool menuVisible{true};
    bool browsingTours{false};
    bool mediaPending{false};
    int pendingIndex{0};
    int pendingScene{0};
    float panelScale{1.f};
    bool leftStickHeld{false};
    bool menuDirty{true};
    bool menuToggleHeld{false};
    bool selectHeld{false};
    XrVector3f headOrigin{0.f,0.f,0.f};
    bool headOriginSet{false};
    bool hasPanorama{false};
    XrActionSet actionSet{XR_NULL_HANDLE};
    XrAction thumbstickAction{XR_NULL_HANDLE};
    XrAction menuToggleAction{XR_NULL_HANDLE};
    XrAction selectAction{XR_NULL_HANDLE};
    XrAction controllerAimAction{XR_NULL_HANDLE};
    XrVector2f menuCursor{0.5f,0.5f};
    bool menuCursorValid{false};
    XrPath leftHandPath{XR_NULL_PATH};
    XrPath rightHandPath{XR_NULL_PATH};
    bool thumbstickHeld{false};
    int panoramaIndex{0};
    int selectedPanoramaIndex{0};
    int tourSceneIndex{0};
};

static bool createControllerActions(App& a);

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
    if (std::find(formats.begin(), formats.end(), format) == formats.end()) {
        format = GL_SRGB8_ALPHA8;
        if (std::find(formats.begin(), formats.end(), format) == formats.end()) { LOGE("No compatible swapchain format"); return false; }
    }

    for (const auto& v : a.viewConfig) {
        EyeSwapchain eye;
        eye.width = v.recommendedImageRectWidth;
        eye.height = v.recommendedImageRectHeight;
        XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        ci.format = format; ci.sampleCount = 1;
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
    if (a.actionSet != XR_NULL_HANDLE) {
        XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
        attach.countActionSets = 1; attach.actionSets = &a.actionSet;
        if (XR_FAILED(xrAttachSessionActionSets(a.session, &attach))) LOGE("Could not attach controller actions");
    }
    if (a.controllerAimAction != XR_NULL_HANDLE) {
        XrActionSpaceCreateInfo aimSpaceInfo{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        aimSpaceInfo.action = a.controllerAimAction;
        aimSpaceInfo.subactionPath = a.rightHandPath;
        aimSpaceInfo.poseInActionSpace.orientation.w = 1.f;
        if (XR_FAILED(xrCreateActionSpace(a.session, &aimSpaceInfo, &a.controllerAimSpace)))
            LOGE("Could not create controller aim space");
    }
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
    ici.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    XrInstanceCreateInfoAndroidKHR androidInfo{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
    androidInfo.applicationVM = a.android->activity->vm;
    androidInfo.applicationActivity = a.android->activity->clazz;
    ici.next = &androidInfo;
    if (XR_FAILED(xrCreateInstance(&ici, &a.instance))) return false;
    XrSystemGetInfo sgi{XR_TYPE_SYSTEM_GET_INFO};
    sgi.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    if (XR_FAILED(xrGetSystem(a.instance, &sgi, &a.system))) return false;
    if (!createControllerActions(a)) LOGE("Touch controller action setup failed; gaze-only mode remains available");
    PFN_xrGetOpenGLESGraphicsRequirementsKHR getRequirements = nullptr;
    if (XR_FAILED(xrGetInstanceProcAddr(a.instance, "xrGetOpenGLESGraphicsRequirementsKHR",
            reinterpret_cast<PFN_xrVoidFunction*>(&getRequirements))) || !getRequirements) return false;
    XrGraphicsRequirementsOpenGLESKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};
    if (XR_FAILED(getRequirements(a.instance, a.system, &requirements))) return false;
    if (requirements.minApiVersionSupported > XR_MAKE_VERSION(3, 0, 0)) {
        LOGE("Runtime requires OpenGL ES newer than 3.0");
        return false;
    }
    return true;
}

static GLuint compileShader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0; glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048]{}; glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        LOGE("Panorama shader compile failed: %s", log);
        glDeleteShader(shader); return 0;
    }
    return shader;
}

static bool initPanoramaRenderer(App& a) {
    static const char* vertex = R"(#version 300 es
        precision highp float;
        layout(location=0) in vec2 position;
        out vec2 uv;
        uniform vec4 rectUv, eyeQuat, panelQuat, fov;
        uniform vec3 eyeRelative;
        uniform float scale, relief;
        vec3 rot(vec4 q,vec3 v){return v+2.*cross(q.xyz,cross(q.xyz,v)+q.w*v);}
        void main(){
            vec2 p=position*.5+.5;
            uv=mix(rectUv.xy,rectUv.zw,p);
            float x=(uv.x-.5)*1.9*scale;
            float y=(uv.y-.5)*.95*scale;
            float angle=x/3.5;
            float radius=3.5-relief;
            vec3 local=vec3(radius*sin(angle),y,-2.5+3.5-radius*cos(angle));
            vec3 v=rot(vec4(-eyeQuat.xyz,eyeQuat.w),rot(panelQuat,local)-eyeRelative);
            vec4 t=tan(fov);
            float d=-v.z;
            gl_Position=vec4(2.*(v.x-t.x*d)/(t.y-t.x)-d,2.*(v.y-t.w*d)/(t.z-t.w)-d, d-.02,d);
        }
    )";
    // Tessellated view patch of the equirectangular sphere. Each grid vertex is
    // reconstructed on the depth surface, translated by the tracked eye pose,
    // then projected back into the current eye frustum.
    // Inverse ray mapping fills every pixel, including the longitude seam.
    static const char* panoramaVertex = R"(#version 300 es
        precision highp float;
        layout(location=0) in vec2 position;
        out vec2 screenUv;
        void main(){screenUv=position*.5+.5;gl_Position=vec4(position,0.,1.);}
    )";
    static const char* fragment = R"(#version 300 es
        precision highp float;
        in vec2 screenUv;
        out vec4 color;
        uniform vec4 chromaKey;
        uniform vec3 chromaParams, chromaBackdrop;
        vec3 keyedBackground(vec3 source,vec3 ray){
            if(chromaKey.w<.5)return source;
            vec3 delta=abs(source-chromaKey.rgb);
            float keep=smoothstep(chromaParams.x,chromaParams.x+max(.0001,chromaParams.y),max(max(delta.r,delta.g),delta.b));
            vec3 bg=chromaParams.z>1.5?chromaBackdrop:vec3(0.);
            if(chromaParams.z>.5&&chromaParams.z<1.5){
                vec3 p=normalize(ray)*180.;
                float h=fract(sin(dot(floor(p),vec3(12.9898,78.233,37.719)))*43758.5453);
                bg=vec3(.72,.83,1.)*(1.-smoothstep(.12,.36,length(fract(p)-.5)))*step(.94,h);
            }
            return mix(bg,source,keep);
        }
        uniform int parallaxIterations;
        uniform int depthRenderMode;
        uniform sampler2D panorama,depthMap;
        uniform int editorBrush;
        uniform vec2 editorCenter;
        uniform float editorRadius;
        uniform int hasDepth;
        uniform sampler2D waterMask,foliageMask,riverMask,fallMask;
        uniform ivec4 motionMasks;
        uniform vec4 motionA,motionB,motionC;
        uniform float motionTime;
        uniform vec3 headOffset;
        uniform vec4 viewQuat,fovAngles;
        uniform float depthStrength,depthNonlinear;
        vec3 rot(vec4 q,vec3 v){return v+2.*cross(q.xyz,cross(q.xyz,v)+q.w*v);}
        vec2 uvFor(vec3 v){
            v=normalize(v);
            return vec2(fract(.5+atan(v.x,-v.z)/6.28318530718),clamp(.5-asin(clamp(v.y,-1.,1.))/3.14159265359,0.,1.));
        }
        void main(){
            vec4 f=tan(fovAngles);
            vec3 ray=normalize(rot(viewQuat,normalize(vec3(mix(f.x,f.y,screenUv.x),mix(f.w,f.z,screenUv.y),-1.))));
            vec2 uv=uvFor(ray);
            if(hasDepth==1 && depthStrength>0.001){
                vec3 origin=headOffset*depthStrength;
                float len=length(origin);
                origin*=min(1.,.45/max(len,.0001));
                if(len>.00001){
                    float b=dot(origin,ray),oo=dot(origin,origin);
                    vec2 previousDelta=vec2(0.);
                    vec2 texel=1./vec2(textureSize(depthMap,0));
                    if(depthRenderMode==1){
                        // Intersect the depth-defined radial surface from near to far.
                        // Uniform inverse-radius sampling concentrates work near the camera.
                        float nearT=0.;
                        float farT=0.;
                        bool hit=false;
                        int steps=max(12,parallaxIterations*2);
                        for(int i=0;i<=48;i++){
                            if(i>steps)break;
                            float radius=1./mix(1.25,.045,float(i)/float(steps));
                            float t=-b+sqrt(max(.0001,b*b+radius*radius-oo));
                            vec2 q=uvFor(origin+ray*t);
                            float d=textureLod(depthMap,q,0.).r;
                            d=mix(d,pow(clamp(d,0.,1.),.55),depthNonlinear);
                            float surface=1./mix(.045,1.25,d*d);
                            if(radius>=surface){farT=t;hit=true;break;}
                            nearT=t;
                        }
                        if(hit){
                            for(int j=0;j<5;j++){
                                float t=(nearT+farT)*.5;
                                vec3 point=origin+ray*t;
                                float d=textureLod(depthMap,uvFor(point),0.).r;
                                d=mix(d,pow(clamp(d,0.,1.),.55),depthNonlinear);
                                if(length(point)>=1./mix(.045,1.25,d*d))farT=t;else nearT=t;
                            }
                            uv=uvFor(origin+ray*farT);
                        }
                    }else for(int i=0;i<24;i++){
                        if(i>=parallaxIterations)break;
                        float d=textureLod(depthMap,uv,0.).r;
                        d=mix(d,pow(clamp(d,0.,1.),.55),depthNonlinear);
                        float radius=1./mix(.045,1.25,d*d);
                        float t=-b+sqrt(max(.0001,b*b+radius*radius-oo));
                        vec2 next=uvFor(origin+ray*t);
                        vec2 delta=next-uv;
                        delta.x=fract(delta.x+.5)-.5;
                        // Dampen reversals near depth discontinuities, not normal convergence.
                        float damping=(i>0&&dot(delta,previousDelta)<0.)?.5:1.;
                        uv+=delta*damping;
                        uv=vec2(fract(uv.x),clamp(uv.y,0.,1.));
                        if(all(lessThanEqual(abs(delta),texel*.25)))break;
                        previousDelta=delta;
                    }
                }
            }
            vec2 base=uv;
            float t=motionTime;
            float lon=(base.x-.5)*6.28318530718,lat=(.5-base.y)*3.14159265359;
            vec3 dir=vec3(sin(lon)*cos(lat),sin(lat),-cos(lon)*cos(lat));
            vec3 center=vec3(sin(motionB.x)*cos(motionB.y),sin(motionB.y),-cos(motionB.x)*cos(motionB.y));
            float water=0.,foliage=0.,river=0.,fall=0.;
            if(motionA.x>0.||motionB.w>0.){
                water=motionMasks.x==1?texture(waterMask,base).a:1.-smoothstep(motionB.z*.4,max(.001,motionB.z),acos(clamp(dot(dir,center),-1.,1.)));
                float w=sin(base.x*106.+t*motionA.y*2.1)*cos(base.y*67.-t*motionA.y*1.4);
                uv+=vec2(w,sin(base.y*95.+t*motionA.y*1.9))*.0018*motionA.x*water;
            }
            if(motionA.z>0.&&motionMasks.y==1){
                foliage=texture(foliageMask,base).a;
                uv.x+=foliage*motionA.z*.0013*sin(t*motionA.w*1.5+base.y*49.);
            }
            if(motionC.x>0.&&motionMasks.z==1){
                river=texture(riverMask,base).a;
                uv+=river*motionC.x*.0015*vec2(sin(base.x*120.-t*motionC.y*5.),cos(base.y*100.+t*motionC.y*2.));
            }
            if(motionC.z>0.&&motionMasks.w==1){
                fall=texture(fallMask,base).a;
                uv.y+=fall*motionC.z*.003*sin(base.y*180.-t*motionC.w*8.+base.x*30.);
            }
            color=texture(panorama,vec2(fract(uv.x),clamp(uv.y,0.,1.)));
            color=vec4(keyedBackground(color.rgb,ray),1.);
            if(editorBrush!=0){
                vec2 ll=vec2((base.x-.5)*6.28318530718,(.5-base.y)*3.14159265359);
                vec2 cc=vec2((editorCenter.x-.5)*6.28318530718,(.5-editorCenter.y)*3.14159265359);
                float d=acos(clamp(sin(ll.y)*sin(cc.y)+cos(ll.y)*cos(cc.y)*cos(ll.x-cc.x),-1.,1.));
                float edge=1.-smoothstep(.0015,.004,abs(d-editorRadius*.01745329252));
                color.rgb=mix(color.rgb,editorBrush>0?vec3(.1,1.,.65):vec3(1.,.35,.15),max(edge*.95,1.-smoothstep(.001,.004,d)));
            }
            color.rgb+=vec3(.65,.82,1.)*water*motionB.w*.055*pow(.5+.5*sin(base.x*180.+base.y*120.+t*motionA.y*3.),6.);
            color.rgb+=vec3(.8,.9,1.)*fall*motionC.z*.035*pow(.5+.5*sin(base.y*220.-t*motionC.w*9.),4.);
        }
    )";
    GLuint vs = compileShader(GL_VERTEX_SHADER, panoramaVertex);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fragment);
    if (!vs || !fs) return false;
    a.panoramaProgram = glCreateProgram();
    glAttachShader(a.panoramaProgram, vs); glAttachShader(a.panoramaProgram, fs);
    glLinkProgram(a.panoramaProgram);
    glDeleteShader(vs); glDeleteShader(fs);
    GLint ok = 0; glGetProgramiv(a.panoramaProgram, GL_LINK_STATUS, &ok);
    if (!ok) { char log[2048]{}; glGetProgramInfoLog(a.panoramaProgram, sizeof(log), nullptr, log); LOGE("Panorama program link failed: %s", log); return false; }
    glGenTextures(1, &a.panoramaTexture);
    glBindTexture(GL_TEXTURE_2D, a.panoramaTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenTextures(4,a.motionTextures);
    for(GLuint tex:a.motionTextures){
        glBindTexture(GL_TEXTURE_2D,tex);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        const unsigned char empty[4]={0,0,0,0};
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,empty);
    }
    static const GLfloat quad[] = {-1.f,-1.f, 1.f,-1.f, -1.f,1.f, 1.f,1.f};
    glGenBuffers(1, &a.panoramaVbo);
    glBindBuffer(GL_ARRAY_BUFFER, a.panoramaVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    static const char* menuFragment = R"(#version 300 es
        precision highp float;
        in vec2 uv;
        out vec4 color;
        uniform sampler2D menuImage;
        uniform vec2 cursorUv;
        uniform int showCursor;
        uniform int layerMode;
        uniform vec4 layerTint;
        uniform vec4 rectUv;
        uniform int cutoutCount;
        uniform vec4 cutouts[32];
        void main(){
            if(layerMode==0){
                for(int i=0;i<32;i++){
                    if(i>=cutoutCount)break;
                    vec4 r=cutouts[i];
                    if(all(greaterThanEqual(uv,r.xy))&&all(lessThanEqual(uv,r.zw))){
                        color=vec4(.02,.06,.095,.96);return;
                    }
                }
            }
            vec4 sampleColor = texture(menuImage, vec2(uv.x, 1.0 - uv.y));
            if (showCursor == 1) sampleColor.rgb += vec3(0.1,0.4,0.5)*exp(-distance(uv,cursorUv)*90.);
            if(layerMode==1){color=layerTint;return;}
            if(layerMode==2){
                vec2 q=(uv-rectUv.xy)/(rectUv.zw-rectUv.xy);
                float edge=min(min(q.x,1.-q.x),min(q.y,1.-q.y));
                sampleColor.rgb+=layerTint.rgb*(layerTint.a+exp(-edge*45.)*.14);
            }
            color = sampleColor;
        }
    )";
    GLuint menuVs = compileShader(GL_VERTEX_SHADER, vertex);
    GLuint menuFs = compileShader(GL_FRAGMENT_SHADER, menuFragment);
    if (!menuVs || !menuFs) return false;
    a.menuProgram = glCreateProgram();
    glAttachShader(a.menuProgram, menuVs); glAttachShader(a.menuProgram, menuFs);
    glLinkProgram(a.menuProgram);
    glDeleteShader(menuVs); glDeleteShader(menuFs);
    GLint menuOk = 0; glGetProgramiv(a.menuProgram, GL_LINK_STATUS, &menuOk);
    if (!menuOk) { LOGE("Menu shader link failed"); return false; }
    // A tessellated strip lets every UI surface follow the same curved geometry.
    std::vector<float> menuVertices;
    for(int i=0;i<=24;++i){
        float x=-1.f+2.f*i/24.f;
        menuVertices.insert(menuVertices.end(),{x,-1.f,x,1.f});
    }
    glGenBuffers(1,&a.menuMesh);
    glBindBuffer(GL_ARRAY_BUFFER,a.menuMesh);
    glBufferData(GL_ARRAY_BUFFER,menuVertices.size()*sizeof(float),menuVertices.data(),GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    glGenTextures(1,&a.menuTexture);glGenTextures(1,&a.menuUploadTexture);
    for(GLuint tex:{a.menuTexture,a.menuUploadTexture}){
        glBindTexture(GL_TEXTURE_2D,tex);
        glTexStorage2D(GL_TEXTURE_2D,12,GL_RGBA8,2048,1024);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    }
    a.hasMenuTexture = false; // Transparent placeholder is not a usable menu.
    LOGI("GL resources: panorama=%u menu=%u texture=%u",a.panoramaProgram,a.menuProgram,a.menuTexture);

    glGenTextures(1, &a.depthTexture);
    glBindTexture(GL_TEXTURE_2D, a.depthTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return a.panoramaVbo != 0 && a.depthTexture != 0;
}

static bool loadPanorama(App& a, int requestedIndex) {
    JavaVM* vm = a.android->activity->vm;
    JNIEnv* env = nullptr;
    bool attached = false;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return false;
        attached = true;
    }
    jclass activityClass = env->GetObjectClass(a.android->activity->clazz);
    jmethodID getClassLoader = env->GetMethodID(activityClass, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject classLoader = getClassLoader ? env->CallObjectMethod(a.android->activity->clazz, getClassLoader) : nullptr;
    jclass loaderClass = classLoader ? env->GetObjectClass(classLoader) : nullptr;
    jmethodID loadClass = loaderClass ? env->GetMethodID(loaderClass, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;") : nullptr;
    jstring bridgeName = env->NewStringUTF("ru.specdpo.minivr.quest.QuestBridge");
    jobject bridgeObject = (loadClass && bridgeName) ? env->CallObjectMethod(classLoader, loadClass, bridgeName) : nullptr;
    jclass bridge = bridgeObject ? reinterpret_cast<jclass>(bridgeObject) : nullptr;
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (!bridge) {
        if (bridgeName) env->DeleteLocalRef(bridgeName);
        if (loaderClass) env->DeleteLocalRef(loaderClass);
        if (classLoader) env->DeleteLocalRef(classLoader);
        env->DeleteLocalRef(activityClass);
        if(attached) vm->DetachCurrentThread();
        return false;
    }
    jmethodID countMethod = env->GetStaticMethodID(bridge, "catalogCount", "(Z)I");
    const jint count = countMethod ? env->CallStaticIntMethod(bridge, countMethod,
        (jboolean)(a.browsingTours ? JNI_TRUE : JNI_FALSE)) : 0;
    const int safeIndex = count > 0 ? ((requestedIndex % count) + count) % count : requestedIndex;
    jmethodID method = env->GetStaticMethodID(bridge, "loadCatalogBitmap",
        "(Landroid/content/Context;IIZ)Landroid/graphics/Bitmap;");
    if (!method) { env->ExceptionClear(); env->DeleteLocalRef(bridge); if(attached) vm->DetachCurrentThread(); return false; }
    jobject bitmap = env->CallStaticObjectMethod(bridge, method, a.android->activity->clazz,
        (jint)safeIndex, (jint)a.tourSceneIndex,
        (jboolean)(a.browsingTours ? JNI_TRUE : JNI_FALSE));
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
    bool success = false;
    if (bitmap) {
        AndroidBitmapInfo info{};
        if (AndroidBitmap_getInfo(env, bitmap, &info) == ANDROID_BITMAP_RESULT_SUCCESS &&
            info.format == ANDROID_BITMAP_FORMAT_RGBA_8888 &&
            info.width >= 512 && info.height >= 256 &&
            (float)info.width / (float)info.height > 1.8f &&
            (float)info.width / (float)info.height < 2.2f) {
            void* pixels = nullptr;
            if (AndroidBitmap_lockPixels(env, bitmap, &pixels) == ANDROID_BITMAP_RESULT_SUCCESS) {
                GLint maxTexture = 0; glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexture);
                if ((int)info.width <= maxTexture && (int)info.height <= maxTexture) {
                    glBindTexture(GL_TEXTURE_2D, a.panoramaTexture);
                    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                    glPixelStorei(GL_UNPACK_ROW_LENGTH, (GLint)(info.stride / 4));
                    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)info.width,
                        (GLsizei)info.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
                    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
                    success = glGetError() == GL_NO_ERROR;
                } else LOGE("Panorama exceeds GPU texture limit: %u x %u (max %d)", info.width, info.height, maxTexture);
                AndroidBitmap_unlockPixels(env, bitmap);
            }
        } else LOGE("The first catalog panorama is not a supported 2:1 equirectangular image");
        env->DeleteLocalRef(bitmap);
    }
    env->DeleteLocalRef(bridge);
    if (bridgeName) env->DeleteLocalRef(bridgeName);
    if (loaderClass) env->DeleteLocalRef(loaderClass);
    if (classLoader) env->DeleteLocalRef(classLoader);
    env->DeleteLocalRef(activityClass);
    if (attached) vm->DetachCurrentThread();
    if (success) a.hasPanorama = true;
    if (success) a.panoramaIndex = safeIndex;
    LOGI("Published panorama %d loaded: %s", safeIndex, success ? "yes" : "no");
    return success;
}


static jclass bridgeClass(App& a, JNIEnv* env) {
    jclass activityClass = env->GetObjectClass(a.android->activity->clazz);
    jmethodID getClassLoader = env->GetMethodID(activityClass, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject classLoader = getClassLoader ? env->CallObjectMethod(a.android->activity->clazz, getClassLoader) : nullptr;
    jclass loaderClass = classLoader ? env->GetObjectClass(classLoader) : nullptr;
    jmethodID loadClass = loaderClass ? env->GetMethodID(loaderClass, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;") : nullptr;
    jstring name = env->NewStringUTF("ru.specdpo.minivr.quest.QuestBridge");
    jobject object = (loadClass && name) ? env->CallObjectMethod(classLoader, loadClass, name) : nullptr;
    if (env->ExceptionCheck()) { LOGE("QuestBridge class loader exception"); env->ExceptionDescribe(); env->ExceptionClear(); }
    if(!object) LOGE("QuestBridge class not found");
    jclass result = object ? reinterpret_cast<jclass>(object) : nullptr;
    if (name) env->DeleteLocalRef(name);    if (loaderClass) env->DeleteLocalRef(loaderClass);
    if (classLoader) env->DeleteLocalRef(classLoader);
    env->DeleteLocalRef(activityClass);
    return result;
}

static void educationSceneChanged(App& a,int index,int scene,bool isTour){
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return;attached=true;}
    jclass bridge=bridgeClass(a,env);
    if(bridge){auto m=env->GetStaticMethodID(bridge,"educationSceneChanged","(Landroid/content/Context;IIZ)V");
        if(m)env->CallStaticVoidMethod(bridge,m,a.android->activity->clazz,(jint)index,(jint)scene,(jboolean)isTour);
        if(env->ExceptionCheck()){LOGE("educationSceneChanged JNI exception");env->ExceptionDescribe();env->ExceptionClear();}
        env->DeleteLocalRef(bridge);}
    if(attached)vm->DetachCurrentThread();
}
static void educationGaze(App& a,float yaw,float pitch){
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return;attached=true;}
    jclass bridge=bridgeClass(a,env);
    if(bridge){auto m=env->GetStaticMethodID(bridge,"educationGaze","(FF)V");
        if(m)env->CallStaticVoidMethod(bridge,m,(jfloat)yaw,(jfloat)pitch);
        if(env->ExceptionCheck())env->ExceptionClear();env->DeleteLocalRef(bridge);}
    if(attached)vm->DetachCurrentThread();
}
static void educationStartFinal(App& a,int index,int group){
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return;attached=true;}
    jclass bridge=bridgeClass(a,env);
    if(bridge){auto m=env->GetStaticMethodID(bridge,"educationStartFinal","(Landroid/content/Context;II)V");
        if(m)env->CallStaticVoidMethod(bridge,m,a.android->activity->clazz,(jint)index,(jint)group);
        if(env->ExceptionCheck())env->ExceptionClear();env->DeleteLocalRef(bridge);}
    if(attached)vm->DetachCurrentThread();
}

static void loadEmitters(App& a, JNIEnv* env, jclass bridge, int index) {
    for(auto& b:a.particleBatches)glDeleteBuffers(1,&b.vbo);
    a.particleBatches.clear();
    jmethodID m=env->GetStaticMethodID(bridge,"emitterData","(IIZ)[F");
    if(!m){env->ExceptionClear();return;}
    auto data=(jfloatArray)env->CallStaticObjectMethod(bridge,m,(jint)index,(jint)a.tourSceneIndex,(jboolean)a.browsingTours);
    if(env->ExceptionCheck()){env->ExceptionClear();return;}
    if(!data)return;
    int len=env->GetArrayLength(data);std::vector<float> values(len);env->GetFloatArrayRegion(data,0,len,values.data());env->DeleteLocalRef(data);
    int budget=3000;std::mt19937 rng(12831);std::uniform_real_distribution<float> u(0.f,1.f);
    for(int i=0;i+22<=len&&budget>0;i+=22){
        ParticleBatch b;std::copy_n(values.data()+i,22,b.params.begin());b.count=std::min(budget,std::max(0,(int)b.params[0]));budget-=b.count;if(!b.count)continue;
        std::vector<float> points;points.reserve(b.count*4);
        for(int j=0;j<b.count;j++){float z=u(rng)*2-1,ang=u(rng)*6.2831853f,r=b.params[5]*std::cbrt(u(rng)),q=std::sqrt(std::max(0.f,1-z*z));points.insert(points.end(),{r*q*std::cos(ang),r*z,r*q*std::sin(ang),u(rng)});}
        glGenBuffers(1,&b.vbo);glBindBuffer(GL_ARRAY_BUFFER,b.vbo);glBufferData(GL_ARRAY_BUFFER,points.size()*sizeof(float),points.data(),GL_STATIC_DRAW);a.particleBatches.push_back(b);
    }glBindBuffer(GL_ARRAY_BUFFER,0);
}
static void drawEmitters(App& a,const XrView& view,const XrVector3f& offset,float height){
 if(a.particleBatches.empty())return;
 if(!a.particleProgram){
 const char* vs=R"(#version 300 es
 precision highp float;
 layout(location=0) in vec4 particle;
 uniform vec4 quat,fov,motion;
 uniform vec3 center,offset;
 uniform float clockTime,height,spread;
 uniform int mode;
 out float seed;
 vec3 rot(vec4 q,vec3 v){return v+2.*cross(q.xyz,cross(q.xyz,v)+q.w*v);}
 void main(){seed=particle.w;vec3 p=particle.xyz;float r=motion.x,t=clockTime*motion.y,phase=seed*6.283;
 if(mode==1){float a=t*.3+phase;p.xz=mat2(cos(a),-sin(a),sin(a),cos(a))*p.xz;p.y*=.2;}
 else if(mode==2){p.x=mod(p.x+r+t*2.,2.*r)-r;p.yz*=.35;}
 else if(mode==3)p*=1.+mod(t*.15+seed,1.)*2.;
 else if(mode==4)p*=mod(t*.12+seed,1.);
 else if(mode==6||mode==7){p.y=mod(p.y+r+t*(mode==6?-3.:1.6),2.*r)-r;}
 else{float f=mode==5?2.5:.35;p+=motion.w*vec3(sin(t*f+phase),cos(t*f*1.7+phase*2.),sin(t*f*.8+phase*4.));}
 p+=center;p=vec3(p.z,p.y,-p.x)*.25; p=rot(vec4(-quat.xyz,quat.w),p-offset);
 float d=-p.z;if(d<=.05){gl_Position=vec4(2.,2.,0.,1.);gl_PointSize=1.;return;}
 vec4 q=tan(fov);gl_Position=vec4(2.*(p.x/d-q.x)/(q.y-q.x)-1.,2.*(p.y/d-q.w)/(q.z-q.w)-1.,0.,1.);
 gl_PointSize=clamp(motion.z*.25*height/max(.05,d)/(q.z-q.w)*(.7+seed)*spread,3.,64.);
 })";
 const char* fs=R"(#version 300 es
 precision highp float;
 in float seed;out vec4 color;
 uniform vec3 tint,glowTint;
 uniform vec4 glowParams;
 uniform float opacity,spread,clockTime;
 uniform int shape;
 void main(){vec2 p=gl_PointCoord*2.-1.;if(shape==1)p.y*=2.5;float h=length(p);if(h>1.)discard;float r=h*spread;
 float a=(1.-smoothstep(.65,1.,r))*opacity;float light=.85+.15*(1.-r);
 if(shape==2)light*=.55+.45*smoothstep(.15,.6,r);
 if(shape==3)light*=.8+.2*cos(atan(p.y,p.x)*8.);
 if(shape==4)a*=1.-smoothstep(.55,.8,abs(p.x));
 if(shape==5)a*=1.-smoothstep(.06,.2,abs(p.x));
 if(shape==6)a=(1.-smoothstep(.035,.13,abs(r-.76)))*opacity;
 if(shape==7)a*=1.-smoothstep(.08,.24,abs(p.y-.3*sin(clockTime*6.+seed*6.28)));
 float halo=glowParams.x*(1.-smoothstep(0.,1.,h))*opacity*(1.-glowParams.y*.5+glowParams.y*.5*sin(clockTime*glowParams.z*6.283+seed*6.283));
 float total=a+halo*(1.-a);if(total<.005)discard;color=vec4((tint*max(0.,light)*a+glowTint*halo*(1.-a))/max(total,.0001),total);
 })";
 GLuint v=compileShader(GL_VERTEX_SHADER,vs),f=compileShader(GL_FRAGMENT_SHADER,fs);if(!v||!f){if(v)glDeleteShader(v);if(f)glDeleteShader(f);return;}
 GLuint p=glCreateProgram();glAttachShader(p,v);glAttachShader(p,f);glLinkProgram(p);glDeleteShader(v);glDeleteShader(f);GLint ok=0;glGetProgramiv(p,GL_LINK_STATUS,&ok);if(!ok){glDeleteProgram(p);return;}a.particleProgram=p;
 }
 glUseProgram(a.particleProgram);auto loc=[&](const char* n){return glGetUniformLocation(a.particleProgram,n);};
 auto q=view.pose.orientation;glUniform4f(loc("quat"),q.x,q.y,q.z,q.w);glUniform4f(loc("fov"),view.fov.angleLeft,view.fov.angleRight,view.fov.angleUp,view.fov.angleDown);
 glUniform3f(loc("offset"),offset.x,offset.y,offset.z);glUniform1f(loc("height"),height);
 static auto start=std::chrono::steady_clock::now();float time=std::chrono::duration<float>(std::chrono::steady_clock::now()-start).count();glUniform1f(loc("clockTime"),time);
 glEnable(GL_BLEND);glEnableVertexAttribArray(0);
 for(auto& b:a.particleBatches){auto& p=b.params;float y=p[6]*.0174532925f,lat=p[7]*.0174532925f;
 glUniform3f(loc("center"),p[8]*cosf(lat)*cosf(y),p[8]*sinf(lat),p[8]*cosf(lat)*sinf(y));
 glUniform4f(loc("motion"),p[5],p[3],p[4],p[10]);glUniform1i(loc("mode"),(int)p[1]);glUniform1i(loc("shape"),(int)p[2]);glUniform1f(loc("opacity"),p[9]);glUniform3fv(loc("tint"),1,p.data()+11);glUniform4f(loc("glowParams"),p[14],p[16],p[17],0);glUniform1f(loc("spread"),p[15]);glUniform3fv(loc("glowTint"),1,p.data()+19);
 glBlendFunc(GL_SRC_ALPHA,p[18]>0?GL_ONE:GL_ONE_MINUS_SRC_ALPHA);glBindBuffer(GL_ARRAY_BUFFER,b.vbo);glVertexAttribPointer(0,4,GL_FLOAT,GL_FALSE,0,nullptr);glDrawArrays(GL_POINTS,0,b.count);
 }glDisableVertexAttribArray(0);glBindBuffer(GL_ARRAY_BUFFER,0);glDisable(GL_BLEND);glUseProgram(0);
}

static void audioState(App& a,int state){
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return;attached=true;}
    jclass bridge=bridgeClass(a,env);
    if(bridge){auto m=env->GetStaticMethodID(bridge,"audioState","(I)V");if(m)env->CallStaticVoidMethod(bridge,m,(jint)state);if(env->ExceptionCheck())env->ExceptionClear();env->DeleteLocalRef(bridge);}
    if(attached)vm->DetachCurrentThread();
}
static void loadMotionEffects(App& a,int index){
    a.motionParams.fill(0.f);
    a.chromaParams.fill(0.f);
    std::fill_n(a.motionMasks,4,0);
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return;attached=true;}
    jclass bridge=bridgeClass(a,env);
    if(bridge){
        auto key=env->GetStaticMethodID(bridge,"chromaParams","(IIZ)[F");
        auto keyValues=key?(jfloatArray)env->CallStaticObjectMethod(bridge,key,(jint)index,(jint)a.tourSceneIndex,(jboolean)a.browsingTours):nullptr;
        if(env->ExceptionCheck())env->ExceptionClear();
        if(keyValues){if(env->GetArrayLength(keyValues)==10)env->GetFloatArrayRegion(keyValues,0,10,a.chromaParams.data());env->DeleteLocalRef(keyValues);}
        auto p=env->GetStaticMethodID(bridge,"motionParams","(IIZ)[F");
        auto values=p?(jfloatArray)env->CallStaticObjectMethod(bridge,p,(jint)index,(jint)a.tourSceneIndex,(jboolean)a.browsingTours):nullptr;
        if(env->ExceptionCheck())env->ExceptionClear();
        if(values){if(env->GetArrayLength(values)==12)env->GetFloatArrayRegion(values,0,12,a.motionParams.data());env->DeleteLocalRef(values);}
        auto m=env->GetStaticMethodID(bridge,"motionMask","(IIZI)Landroid/graphics/Bitmap;");
        if(env->ExceptionCheck())env->ExceptionClear();
        for(int i=0;m&&i<4;++i){
            if((i==0&&a.motionParams[0]<=0&&a.motionParams[7]<=0)||(i==1&&a.motionParams[2]<=0)||(i==2&&a.motionParams[8]<=0)||(i==3&&a.motionParams[10]<=0))continue;
            jobject bitmap=env->CallStaticObjectMethod(bridge,m,(jint)index,(jint)a.tourSceneIndex,(jboolean)a.browsingTours,(jint)i);
            if(env->ExceptionCheck()){env->ExceptionClear();continue;}
            if(!bitmap)continue;
            AndroidBitmapInfo info{};void* pixels=nullptr;
            if(AndroidBitmap_getInfo(env,bitmap,&info)==ANDROID_BITMAP_RESULT_SUCCESS&&info.format==ANDROID_BITMAP_FORMAT_RGBA_8888&&AndroidBitmap_lockPixels(env,bitmap,&pixels)==ANDROID_BITMAP_RESULT_SUCCESS){
                glBindTexture(GL_TEXTURE_2D,a.motionTextures[i]);
                glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,(GLint)(info.stride/4));
                glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,info.width,info.height,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
                glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
                a.motionMasks[i]=glGetError()==GL_NO_ERROR?1:0;
                AndroidBitmap_unlockPixels(env,bitmap);
            }
            env->DeleteLocalRef(bitmap);
        }
        env->DeleteLocalRef(bridge);
    }
    if(attached)vm->DetachCurrentThread();
    LOGI("Motion FX water=%f foliage=%f masks=%d/%d/%d/%d",a.motionParams[0],a.motionParams[2],a.motionMasks[0],a.motionMasks[1],a.motionMasks[2],a.motionMasks[3]);
}
static void loadCameraTrack(App& a,int index){
    a.cameraTrack.clear();a.trackYaw=0.f;a.trackPitch=0.f;a.trackZoomScale=1.f;a.trackTime=-1.f;a.trackWasPlaying=false;
    if(!a.browsingTours)return;
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return;attached=true;}
    jclass bridge=bridgeClass(a,env);
    if(bridge){
        auto m=env->GetStaticMethodID(bridge,"cameraTrack","(IIZ)[F");
        auto data=m?(jfloatArray)env->CallStaticObjectMethod(bridge,m,(jint)index,(jint)a.tourSceneIndex,(jboolean)a.browsingTours):nullptr;
        if(env->ExceptionCheck())env->ExceptionClear();
        if(data){
            int n=env->GetArrayLength(data);
            if(n>=8&&n<=2004&&n%4==0){a.cameraTrack.resize(n);env->GetFloatArrayRegion(data,0,n,a.cameraTrack.data());}
            env->DeleteLocalRef(data);
        }
        env->DeleteLocalRef(bridge);
    }
    if(attached)vm->DetachCurrentThread();
}
static float narrationClock(App& a){
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;float result=-1.f;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return result;attached=true;}
    jclass bridge=bridgeClass(a,env);
    if(bridge){
        auto m=env->GetStaticMethodID(bridge,"narrationTime","()F");
        if(m)result=env->CallStaticFloatMethod(bridge,m);
        if(env->ExceptionCheck()){env->ExceptionClear();result=-1.f;}
        env->DeleteLocalRef(bridge);
    }
    if(attached)vm->DetachCurrentThread();return result;
}
static void updateCameraTrack(App& a){
    if(a.cameraTrack.empty()||a.mediaPending||!a.progressiveDepthApplied)return;
    float time=narrationClock(a);
    if(!std::isfinite(time)||time<0.f){a.trackWasPlaying=false;return;}
    const auto& f=a.cameraTrack;
    size_t lo=0,hi=0;
    for(size_t i=4;i<f.size();i+=4){hi=i;if(f[i]>time)break;lo=i;}
    float u=hi==lo||f[hi]<=f[lo]?0.f:std::clamp((time-f[lo])/(f[hi]-f[lo]),0.f,1.f);
    u=u*u*(3.f-2.f*u);
    float yaw=f[lo+1]+std::remainder(f[hi+1]-f[lo+1],360.f)*u;
    float pitch=f[lo+2]+(f[hi+2]-f[lo+2])*u;
    const float authoredFov=std::clamp(f[lo+3]+(f[hi+3]-f[lo+3])*u,30.f,95.f);
    // 75 degrees is the desktop/Android reference view; retain the real XR
    // projection and scale only the virtual panorama sampling frustum.
    constexpr float halfDegToRad=.008726646259971648f;
    a.trackZoomScale=std::tan(authoredFov*halfDegToRad)/std::tan(75.f*halfDegToRad);
    // Apply only the authored delta to the existing manual sphere rotation.
    // Never recenter from the current tracked head pose during playback.
    float y=std::remainder(yaw-f[1],360.f)*.0174532925199433f;
    float p=(pitch-f[2])*.0174532925199433f;
    a.lookYaw+=std::remainder(y-a.trackYaw,6.28318530718f);
    a.lookPitch+=p-a.trackPitch;
    a.trackYaw=y;a.trackPitch=p;a.trackTime=time;a.trackWasPlaying=true;
}
static void loadStartGaze(App& a,int index){
    a.startGazePending=false;
    if(!a.browsingTours)return;
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return;attached=true;}
    jclass bridge=bridgeClass(a,env);
    if(bridge){
        auto m=env->GetStaticMethodID(bridge,"startView","(IIZ)[F");
        auto values=m?(jfloatArray)env->CallStaticObjectMethod(bridge,m,(jint)index,(jint)a.tourSceneIndex,(jboolean)a.browsingTours):nullptr;
        if(env->ExceptionCheck())env->ExceptionClear();
        if(values){
            if(env->GetArrayLength(values)==2){float v[2]{};env->GetFloatArrayRegion(values,0,2,v);a.startGaze={v[0],v[1]};a.startGazePending=true;}
            env->DeleteLocalRef(values);
        }
        env->DeleteLocalRef(bridge);
    }
    if(attached)vm->DetachCurrentThread();
}
static bool updateDepthTexture(App& a, int index) {
    JavaVM* vm = a.android->activity->vm;
    JNIEnv* env = nullptr; bool attached = false;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return false;
        attached = true;
    }
    jclass bridge = bridgeClass(a, env);
    bool success = false;
    if (bridge) {
        loadEmitters(a,env,bridge,index);
        jmethodID method = env->GetStaticMethodID(bridge, "loadCatalogDepthMap",
            "(Landroid/content/Context;IIZ)Landroid/graphics/Bitmap;");
        jobject bitmap = method ? env->CallStaticObjectMethod(bridge, method,
            a.android->activity->clazz, (jint)index, (jint)a.tourSceneIndex,
            (jboolean)(a.browsingTours ? JNI_TRUE : JNI_FALSE)) : nullptr;
        if (env->ExceptionCheck()) { env->ExceptionClear(); }
        if (bitmap) {
            AndroidBitmapInfo info{};
            void* pixels = nullptr;
            if (AndroidBitmap_getInfo(env, bitmap, &info) == ANDROID_BITMAP_RESULT_SUCCESS &&
                info.format == ANDROID_BITMAP_FORMAT_RGBA_8888 &&
                info.width >= 256 && info.height >= 128 &&
                (float)info.width / (float)info.height > 1.9f &&
                (float)info.width / (float)info.height < 2.1f &&
                AndroidBitmap_lockPixels(env, bitmap, &pixels) == ANDROID_BITMAP_RESULT_SUCCESS) {
                glBindTexture(GL_TEXTURE_2D, a.depthTexture);
                glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, (GLint)(info.stride / 4));
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)info.width, (GLsizei)info.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
                success = glGetError() == GL_NO_ERROR;
                if(a.editor&&success)a.editorDepth.load((int)info.width,(int)info.height,(const uint8_t*)pixels,(int)info.stride);
                AndroidBitmap_unlockPixels(env, bitmap);
            }
            env->DeleteLocalRef(bitmap);
        }
        env->DeleteLocalRef(bridge);
    }
    if (attached) vm->DetachCurrentThread();
    a.hasDepthMap = success;
    if(a.editor&&!success)a.editorDepth=DepthBrush{};
    LOGI("Depth map for panorama %d: %s", index, success ? "loaded" : "not available");
    return success;
}

static void startCatalog(App& a) {
    JavaVM* vm=a.android->activity->vm; JNIEnv* env=nullptr; bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return;attached=true;}
    jclass bridge=bridgeClass(a,env);
    if(bridge){auto em=env->GetStaticMethodID(bridge,"editorEnabled","(Landroid/content/Context;)Z");if(em)a.editor=env->CallStaticBooleanMethod(bridge,em,a.android->activity->clazz)==JNI_TRUE;else if(env->ExceptionCheck())env->ExceptionClear();auto m=env->GetStaticMethodID(bridge,"startCatalog","()V");if(m)env->CallStaticVoidMethod(bridge,m);if(env->ExceptionCheck()){env->ExceptionDescribe();env->ExceptionClear();}env->DeleteLocalRef(bridge);}
    if(attached)vm->DetachCurrentThread();
}
static bool updateMenuTexture(App& a) {
    if(!a.menuVisible)return a.hasMenuTexture;
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return false;attached=true;}
    jclass bridge=bridgeClass(a,env);
    if(bridge){
        auto m=env->GetStaticMethodID(bridge,"requestMenuBitmap","(Landroid/content/Context;IZ)V");
        if(m)env->CallStaticVoidMethod(bridge,m,a.android->activity->clazz,(jint)a.selectedPanoramaIndex,(jboolean)a.browsingTours);
        if(env->ExceptionCheck())env->ExceptionClear();
        env->DeleteLocalRef(bridge);
    }
    if(attached)vm->DetachCurrentThread();
    a.menuDirty=false;
    return a.hasMenuTexture;
}
static void pollMenuTexture(App& a){
    if(!a.menuVisible)return;
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return;attached=true;}
    jclass bridge=bridgeClass(a,env);
    bool changed=false;
    if(bridge){
        auto stamp=env->GetStaticMethodID(bridge,"menuContentStamp","()Ljava/lang/String;");
        auto value=stamp?(jstring)env->CallStaticObjectMethod(bridge,stamp):nullptr;
        if(env->ExceptionCheck())env->ExceptionClear();
        if(value){
            const char* chars=env->GetStringUTFChars(value,nullptr);
            if(chars){changed=a.menuContentStamp!=chars;a.menuContentStamp=chars;env->ReleaseStringUTFChars(value,chars);}
            env->DeleteLocalRef(value);
        }
        auto take=env->GetStaticMethodID(bridge,"takeMenuBitmap","()Landroid/graphics/Bitmap;");
        jobject bitmap=take?env->CallStaticObjectMethod(bridge,take):nullptr;
        if(env->ExceptionCheck())env->ExceptionClear();
        if(bitmap){
            AndroidBitmapInfo info{};void* pixels=nullptr;
            if(AndroidBitmap_getInfo(env,bitmap,&info)==ANDROID_BITMAP_RESULT_SUCCESS&&info.format==ANDROID_BITMAP_FORMAT_RGBA_8888&&info.width==2048&&info.height==1024&&AndroidBitmap_lockPixels(env,bitmap,&pixels)==ANDROID_BITMAP_RESULT_SUCCESS){
                for(int n=0;n<16&&glGetError()!=GL_NO_ERROR;++n){}
                glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,a.menuUploadTexture);
                glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,(GLint)(info.stride/4));
                glTexSubImage2D(GL_TEXTURE_2D,0,0,0,2048,1024,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
                glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glGenerateMipmap(GL_TEXTURE_2D);
                GLenum err=glGetError();
                AndroidBitmap_unlockPixels(env,bitmap);
                if(err==GL_NO_ERROR){
                    auto geometry=env->GetStaticMethodID(bridge,"preparedMenuGeometry","()I");
                    int layout=geometry?env->CallStaticIntMethod(bridge,geometry):0;
                    if(!env->ExceptionCheck()){
                        std::swap(a.menuTexture,a.menuUploadTexture);
                        a.menuLayout=layout/100;a.menuCardCount=layout%100;a.hasMenuTexture=true;
                    }else env->ExceptionClear();
                }else LOGE("Menu upload failed %x; retaining previous texture",err);
            }
            jclass cls=env->GetObjectClass(bitmap);
            auto recycle=env->GetMethodID(cls,"recycle","()V");if(recycle)env->CallVoidMethod(bitmap,recycle);
            if(env->ExceptionCheck())env->ExceptionClear();env->DeleteLocalRef(cls);env->DeleteLocalRef(bitmap);
        }
        env->DeleteLocalRef(bridge);
    }
    if(attached)vm->DetachCurrentThread();
    if(changed)updateMenuTexture(a);
}

// A shader-free test panel works even when JNI or menu shaders fail.
static void drawDiagnosticPanel(const EyeSwapchain& eye) {
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(.025f,.065f,.095f,1.f); glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    const int w=(int)eye.width,h=(int)eye.height;
    glScissor(w/5,h/3,w*3/5,h/3);
    glClearColor(.10f,.65f,.75f,1.f); glClear(GL_COLOR_BUFFER_BIT);
    glScissor(w/5+8,h/3+8,w*3/5-16,h/3-16);
    glClearColor(.07f,.13f,.19f,1.f); glClear(GL_COLOR_BUFFER_BIT);
    for(int i=0;i<3;i++){
        glScissor(w/3,h/2-i*h/24,w/3,h/60);
        glClearColor(i==0?1.f:.4f,.8f,.9f,1.f);glClear(GL_COLOR_BUFFER_BIT);
    }
    glDisable(GL_SCISSOR_TEST);
}

struct MenuRect {float x,y,w,h;};
static std::vector<MenuRect> menuCards(const App& a){
    std::vector<MenuRect> result;
    if(a.menuLayout==7){
        if(a.educationMode==1){
            for(int i=0;i<a.menuCardCount&&i<2;i++)result.push_back({i==0?846.f:924.f,31.f,62.f,58.f});
        }else if(a.educationMode==2){
            if(a.menuCardCount==1)result.push_back({924.f,31.f,62.f,58.f});
            else for(int i=0;i<a.menuCardCount&&i<2;i++)result.push_back({i==0?846.f:924.f,31.f,62.f,58.f});
        }else if(a.educationMode==3){
            const int options=std::max(0,a.menuCardCount-1);
            for(int i=0;i<options&&i<8;i++)result.push_back({i%2==0?32.f:520.f,250.f+(i/2)*62.f,472.f,54.f});
            if(a.menuCardCount>options)result.push_back({924.f,31.f,62.f,58.f});
        }else if(a.educationMode==4&&a.menuCardCount>0)result.push_back({410.f,370.f,204.f,58.f});
        return result;
    }
    if(a.menuLayout==6){for(int i=0;i<20;i++)result.push_back({22.f+i%5*198.f,122.f+i/5*68.f,184.f,58.f});return result;}
    if(a.menuLayout==5){for(int i=0;i<a.menuCardCount&&i<12;i++)result.push_back({18.f+i%4*249.f,84.f+i/4*108.f,240.f,102.f});result.insert(result.end(),{{850,37,156,32},{18,466,90,35},{116,466,90,35}});return result;}
    if(a.menuLayout==3)return {{830,6,176,32},{18,460,125,38},{151,460,125,38}};
    if(a.menuLayout==4)return {{830,6,176,32},{30,230,310,76},{355,230,310,76},{680,230,310,76}};
    if(a.menuLayout==1){result.push_back({400,460,250,38});result.push_back({660,460,250,38});}
    else{result.push_back({540,466,220,35});result.push_back({770,466,235,35});}
    const int count=std::max(0,std::min(a.menuCardCount,a.menuLayout==1?8:12));
    if(a.menuLayout==2){
        for(int i=0;i<5;++i)result.push_back({158.f+i*166.f,6,160,32});
        result.insert(result.end(),{{32,160,200,50},{250,160,200,50},{32,280,200,50},{250,280,200,50},{490,120,500,50},{490,177,500,50},{490,234,500,50},{490,291,500,50},{32,400,450,50},{490,400,500,50}});
        return result;
    }
    for(int i=0;i<count;++i)result.push_back({18.f+(i%4)*249.f,(a.menuLayout==1?110.f:84.f)+(i/4)*(a.menuLayout==1?126.f:108.f),240.f,a.menuLayout==1?118.f:102.f});
    if(a.menuLayout==1){
        result.push_back({730,45,276,40});
        for(int i=0;i<8;++i)result.push_back({18.f+(i%4)*249.f,366.f+(i/4)*42.f,240.f,38.f});
        result.push_back({830,6,176,32});result.push_back({18,460,125,38});result.push_back({151,460,125,38});
    }else{
        for(int i=0;i<5;++i)result.push_back({158.f+i*166.f,6,160,32});
        result.push_back({18,466,90,35});result.push_back({116,466,90,35});result.push_back({214,466,135,35});
    }
    return result;
}
static bool menuContains(const MenuRect& r,float u,float v){
    float x=u*1024.f,y=(1.f-v)*512.f;
    return x>=r.x&&x<=r.x+r.w&&y>=r.y&&y<=r.y+r.h;
}
static float menuRelief(const App& a,const MenuRect& r){
    return .045f; // stable geometry; hover changes only the tint
}
static void drawMenu(App& a,const XrView& view) {
    if(!a.menuAnchored)return;
    glUseProgram(a.menuProgram);
    auto loc=[&](const char* n){return glGetUniformLocation(a.menuProgram,n);};
    const auto& f=view.fov;
    const auto& q=view.pose.orientation;
    const auto& m=a.menuOrientation;
    glUniform4f(loc("eyeQuat"),q.x,q.y,q.z,q.w);
    glUniform4f(loc("panelQuat"),m.x,m.y,m.z,m.w);
    glUniform4f(loc("fov"),f.angleLeft,f.angleRight,f.angleUp,f.angleDown);
    glUniform3f(loc("eyeRelative"),view.pose.position.x-a.menuCenter.x,view.pose.position.y-a.menuCenter.y,view.pose.position.z-a.menuCenter.z);
    glUniform1f(loc("scale"),a.panelScale);
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,a.menuTexture);
    glUniform1i(loc("menuImage"),0);
    glUniform2f(loc("cursorUv"),a.menuCursor.x,a.menuCursor.y);
    glUniform1i(loc("showCursor"),0);
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glBindBuffer(GL_ARRAY_BUFFER,a.menuMesh);glEnableVertexAttribArray(0);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,nullptr);
    auto surface=[&](const MenuRect& r,float relief,int mode,float tint,float alpha){
        glUniform4f(loc("rectUv"),r.x/1024.f,1.f-(r.y+r.h)/512.f,(r.x+r.w)/1024.f,1.f-r.y/512.f);
        glUniform1f(loc("relief"),relief);glUniform1i(loc("layerMode"),mode);
        glUniform4f(loc("layerTint"),.22f*tint,.7f*tint,tint,alpha);
        glDrawArrays(GL_TRIANGLE_STRIP,0,50);
    };
    const auto cards=menuCards(a);
    std::array<float,128> cutouts{};
    const int count=std::min(32,(int)cards.size());
    for(int i=0;i<count;++i){
        const auto& r=cards[i];cutouts[i*4]=r.x/1024.f;cutouts[i*4+1]=1.f-(r.y+r.h)/512.f;
        cutouts[i*4+2]=(r.x+r.w)/1024.f;cutouts[i*4+3]=1.f-r.y/512.f;
    }
    glUniform1i(loc("cutoutCount"),count);
    glUniform4fv(loc("cutouts[0]"),count,cutouts.data());
    surface({0,0,1024,512},0,0,0,0);
    for(const auto& r:cards){
        bool hover=a.menuCursorValid&&menuContains(r,a.menuCursor.x,a.menuCursor.y);
        float lift=menuRelief(a,r);
        // One opaque rim and one raised face; no duplicate button on the base.
        surface({r.x-2,r.y-2,r.w+4,r.h+4},lift*.82f,1,hover?.9f:.55f,1.f);
        surface(r,lift,2,1.f,hover?a.menuHover*.19f:0.f);
    }
    glDisableVertexAttribArray(0);glBindBuffer(GL_ARRAY_BUFFER,0);glDisable(GL_BLEND);glUseProgram(0);
}

static void drawPanorama(App& a, const XrView& view, const XrVector3f& headOffset) {
    if (!a.hasPanorama) { glClearColor(0.008f,0.018f,0.04f,1.f); glClear(GL_COLOR_BUFFER_BIT); return; }
    const GLuint program=a.panoramaProgram;
    glUseProgram(program);
    glUniform4f(glGetUniformLocation(program,"chromaKey"),a.chromaParams[0],a.chromaParams[1],a.chromaParams[2],a.editor?0.f:a.chromaParams[3]);
    glUniform3fv(glGetUniformLocation(program,"chromaParams"),1,a.chromaParams.data()+4);
    glUniform3fv(glGetUniformLocation(program,"chromaBackdrop"),1,a.chromaParams.data()+7);
    glUniform1i(glGetUniformLocation(program,"parallaxIterations"),a.parallaxIterations);
    glUniform1i(glGetUniformLocation(program,"depthRenderMode"),a.editor?0:a.depthRenderMode);
    glUniform1i(glGetUniformLocation(program,"editorBrush"),a.editor&&a.editorBrushVisible?a.editorMode:0);
    glUniform2f(glGetUniformLocation(program,"editorCenter"),a.editorBrushUV.x,a.editorBrushUV.y);
    glUniform1f(glGetUniformLocation(program,"editorRadius"),a.editorRadius);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, a.panoramaTexture);
    glUniform1i(glGetUniformLocation(program, "panorama"), 0);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, a.depthTexture);
    glUniform1i(glGetUniformLocation(program, "depthMap"), 1);
    glUniform1i(glGetUniformLocation(program, "hasDepth"), a.hasDepthMap ? 1 : 0);
    const char* names[]={"waterMask","foliageMask","riverMask","fallMask"};
    for(int i=0;i<4;++i){glActiveTexture(GL_TEXTURE2+i);glBindTexture(GL_TEXTURE_2D,a.motionTextures[i]);glUniform1i(glGetUniformLocation(program,names[i]),i+2);}
    glUniform4iv(glGetUniformLocation(program,"motionMasks"),1,a.motionMasks);
    glUniform4fv(glGetUniformLocation(program,"motionA"),1,a.motionParams.data());
    glUniform4fv(glGetUniformLocation(program,"motionB"),1,a.motionParams.data()+4);
    glUniform4fv(glGetUniformLocation(program,"motionC"),1,a.motionParams.data()+8);
    glUniform1f(glGetUniformLocation(program,"motionTime"),a.motionTime);
    glUniform3f(glGetUniformLocation(program, "headOffset"), headOffset.x, headOffset.y, headOffset.z);
    glUniform1f(glGetUniformLocation(program, "depthStrength"), a.depthStrength);
    glUniform1f(glGetUniformLocation(program, "depthNonlinear"), a.depthNonlinear);
    const auto& q = view.pose.orientation;
    glUniform4f(glGetUniformLocation(program, "viewQuat"), q.x, q.y, q.z, q.w);
    glUniform4f(glGetUniformLocation(program, "fovAngles"),
        view.fov.angleLeft, view.fov.angleRight, view.fov.angleUp, view.fov.angleDown);
    glBindBuffer(GL_ARRAY_BUFFER,a.panoramaVbo);
    glEnableVertexAttribArray(0);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,nullptr);
    glDisable(GL_DEPTH_TEST);glDrawArrays(GL_TRIANGLE_STRIP,0,4);
    glDisableVertexAttribArray(0);glBindBuffer(GL_ARRAY_BUFFER,0);
    glUseProgram(0);
}


static bool createControllerActions(App& a) {
    XrActionSetCreateInfo setInfo{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strncpy(setInfo.actionSetName, "minivr_controls", XR_MAX_ACTION_SET_NAME_SIZE - 1);
    std::strncpy(setInfo.localizedActionSetName, "MiniVR controls", XR_MAX_LOCALIZED_ACTION_SET_NAME_SIZE - 1);
    setInfo.priority = 0;
    if (XR_FAILED(xrCreateActionSet(a.instance, &setInfo, &a.actionSet))) return false;

    if (XR_FAILED(xrStringToPath(a.instance, "/user/hand/left", &a.leftHandPath)) ||
        XR_FAILED(xrStringToPath(a.instance, "/user/hand/right", &a.rightHandPath))) return false;
    const XrPath hands[] = {a.leftHandPath, a.rightHandPath};
    XrActionCreateInfo stickInfo{XR_TYPE_ACTION_CREATE_INFO};
    stickInfo.actionType = XR_ACTION_TYPE_VECTOR2F_INPUT;
    stickInfo.countSubactionPaths = 2;
    stickInfo.subactionPaths = hands;
    std::strncpy(stickInfo.actionName, "panorama_browse", XR_MAX_ACTION_NAME_SIZE - 1);
    std::strncpy(stickInfo.localizedActionName, "Browse panoramas", XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
    if (XR_FAILED(xrCreateAction(a.actionSet, &stickInfo, &a.thumbstickAction))) return false;

    XrActionCreateInfo buttonInfo{XR_TYPE_ACTION_CREATE_INFO};
    buttonInfo.actionType = XR_ACTION_TYPE_BOOLEAN_INPUT;
    buttonInfo.countSubactionPaths = 1;
    buttonInfo.subactionPaths = &a.rightHandPath;
    std::strncpy(buttonInfo.actionName, "menu_toggle", XR_MAX_ACTION_NAME_SIZE - 1);
    std::strncpy(buttonInfo.localizedActionName, "Open panorama menu", XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
    if (XR_FAILED(xrCreateAction(a.actionSet, &buttonInfo, &a.menuToggleAction))) return false;
    std::strncpy(buttonInfo.actionName, "select_item", XR_MAX_ACTION_NAME_SIZE - 1);
    std::strncpy(buttonInfo.localizedActionName, "Select item", XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
    if (XR_FAILED(xrCreateAction(a.actionSet, &buttonInfo, &a.selectAction))) return false;

    XrActionCreateInfo aimInfo{XR_TYPE_ACTION_CREATE_INFO};
    aimInfo.actionType = XR_ACTION_TYPE_POSE_INPUT;
    aimInfo.countSubactionPaths = 1;
    aimInfo.subactionPaths = &a.rightHandPath;
    std::strncpy(aimInfo.actionName, "controller_aim", XR_MAX_ACTION_NAME_SIZE - 1);
    std::strncpy(aimInfo.localizedActionName, "Controller pointer", XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
    if (XR_FAILED(xrCreateAction(a.actionSet, &aimInfo, &a.controllerAimAction))) return false;

    XrPath profile = XR_NULL_PATH, leftStick = XR_NULL_PATH, rightStick = XR_NULL_PATH;
    XrPath menuButton = XR_NULL_PATH, triggerButton = XR_NULL_PATH, aimPose = XR_NULL_PATH;
    if (XR_FAILED(xrStringToPath(a.instance, "/interaction_profiles/oculus/touch_controller", &profile)) ||
        XR_FAILED(xrStringToPath(a.instance, "/user/hand/left/input/thumbstick", &leftStick)) ||
        XR_FAILED(xrStringToPath(a.instance, "/user/hand/right/input/thumbstick", &rightStick)) ||
        XR_FAILED(xrStringToPath(a.instance, "/user/hand/right/input/b/click", &menuButton)) ||
        XR_FAILED(xrStringToPath(a.instance, "/user/hand/right/input/trigger/value", &triggerButton)) ||
        XR_FAILED(xrStringToPath(a.instance, "/user/hand/right/input/aim/pose", &aimPose))) return false;
    XrActionSuggestedBinding bindings[] = {
        {a.thumbstickAction, leftStick}, {a.thumbstickAction, rightStick},
        {a.menuToggleAction, menuButton}, {a.selectAction, triggerButton},
        {a.controllerAimAction, aimPose}
    };
    XrInteractionProfileSuggestedBinding suggested{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    suggested.interactionProfile = profile;
    suggested.countSuggestedBindings = 5;
    suggested.suggestedBindings = bindings;
    const XrResult result = xrSuggestInteractionProfileBindings(a.instance, &suggested);
    if (XR_FAILED(result)) LOGE("Touch controller bindings unavailable: %d", result);
    return true;
}

static bool readButton(App& a, XrAction action, bool& held) {
    if (action == XR_NULL_HANDLE) return false;
    XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
    get.action = action;
    get.subactionPath = a.rightHandPath;
    XrActionStateBoolean state{XR_TYPE_ACTION_STATE_BOOLEAN};
    if (XR_FAILED(xrGetActionStateBoolean(a.session, &get, &state)) || !state.isActive) {
        held = false;
        return false;
    }
    const bool pressed = state.currentState == XR_TRUE;
    const bool edge = pressed && !held;
    held = pressed;
    return edge;}

// Kotlin performs network and decode work; only texture upload runs here.
static int menuCall(App& a,const char* name,int arg=0){
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return -1;attached=true;}
    int result=-1;jclass bridge=bridgeClass(a,env);
    if(bridge){
        if(!std::strcmp(name,"requestMedia")){
            auto m=env->GetStaticMethodID(bridge,name,"(Landroid/content/Context;IIZ)Z");
            if(m)result=env->CallStaticBooleanMethod(bridge,m,a.android->activity->clazz,(jint)arg,(jint)a.pendingScene,(jboolean)a.browsingTours)?1:0;
        }else if(!std::strcmp(name,"setTourMenu")){
            auto m=env->GetStaticMethodID(bridge,name,"(IIZ)V");if(m)env->CallStaticVoidMethod(bridge,m,(jint)(a.inTour?a.activeTourIndex:-1),(jint)a.tourSceneIndex,(jboolean)a.tourMenu);
        }else if(!std::strcmp(name,"tourMenuAction")||!std::strcmp(name,"extraMenuAction")){
            auto m=env->GetStaticMethodID(bridge,name,"(I)I");if(m)result=env->CallStaticIntMethod(bridge,m,(jint)arg);
        }else if(!std::strcmp(name,"mediaState")||!std::strcmp(name,"depthState")||!std::strcmp(name,"tourDuration")||!std::strcmp(name,"classroomMode")||!std::strcmp(name,"educationMode")||!std::strcmp(name,"tourSceneCount")||!std::strcmp(name,"educationReturnCode")){
            auto m=env->GetStaticMethodID(bridge,name,!std::strcmp(name,"tourSceneCount")?"(I)I":"()I");
            if(m)result=!std::strcmp(name,"tourSceneCount")?env->CallStaticIntMethod(bridge,m,(jint)arg):env->CallStaticIntMethod(bridge,m);
        }else if(!std::strcmp(name,"educationBlocksAdvance")){
            auto m=env->GetStaticMethodID(bridge,name,"()Z");if(m)result=env->CallStaticBooleanMethod(bridge,m)?1:0;
        }else if(!std::strcmp(name,"educationSelect")){
            auto m=env->GetStaticMethodID(bridge,name,"(I)V");if(m)env->CallStaticVoidMethod(bridge,m,(jint)arg);
        }else if(!std::strcmp(name,"visibleCount")){
            auto m=env->GetStaticMethodID(bridge,name,"(Z)I");if(m)result=env->CallStaticIntMethod(bridge,m,(jboolean)a.browsingTours);
        }else if(!std::strcmp(name,"visibleIndex")){
            auto m=env->GetStaticMethodID(bridge,name,"(ZI)I");if(m)result=env->CallStaticIntMethod(bridge,m,(jboolean)a.browsingTours,(jint)arg);
        }else{
            auto m=env->GetStaticMethodID(bridge,"menuAction","(Landroid/content/Context;IZI)I");
            if(m)result=env->CallStaticIntMethod(bridge,m,a.android->activity->clazz,(jint)arg,(jboolean)a.browsingTours,(jint)a.selectedPanoramaIndex);
            if(!env->ExceptionCheck()){auto scale=env->GetStaticMethodID(bridge,"menuScale","()F");if(scale)a.panelScale=env->CallStaticFloatMethod(bridge,scale);
                auto strength=env->GetStaticMethodID(bridge,"depthStrength","()F");if(strength)a.depthStrength=env->CallStaticFloatMethod(bridge,strength);
                auto nonlinear=env->GetStaticMethodID(bridge,"depthNonlinear","()F");if(nonlinear)a.depthNonlinear=env->CallStaticFloatMethod(bridge,nonlinear);
                auto motionGain=env->GetStaticMethodID(bridge,"depthMotionGain","()F");if(motionGain)a.depthMotionGain=env->CallStaticFloatMethod(bridge,motionGain);
                auto rotationGain=env->GetStaticMethodID(bridge,"depthRotationGain","()F");if(rotationGain)a.depthRotationGain=env->CallStaticFloatMethod(bridge,rotationGain);
                auto rotationSpeed=env->GetStaticMethodID(bridge,"sceneRotationSpeed","()F");if(rotationSpeed)a.sceneRotationSpeed=env->CallStaticFloatMethod(bridge,rotationSpeed);
                auto mode=env->GetStaticMethodID(bridge,"depthRenderMode","()I");if(mode)a.depthRenderMode=std::clamp((int)env->CallStaticIntMethod(bridge,mode),0,1);
                 auto quality=env->GetStaticMethodID(bridge,"parallaxIterations","()I");if(quality)a.parallaxIterations=std::clamp((int)env->CallStaticIntMethod(bridge,quality),3,24);}
        }
        if(env->ExceptionCheck()){env->ExceptionDescribe();env->ExceptionClear();result=-1;}
        env->DeleteLocalRef(bridge);
    }
    if(attached)vm->DetachCurrentThread();return result;
}
static void requestMedia(App& a,int index,int scene){
    if(a.editor&&(a.editorSaving||a.editorDepth.dirty()))return;
    if(a.editor){a.editorDepth=DepthBrush{};a.editorArmed=false;a.editorPanel=false;a.editorBrushVisible=false;}
    if(a.mediaPending||index<0)return;
    a.pendingScene=scene;
    a.extraPanel=0;menuCall(a,"extraMenuAction",3);
    if(menuCall(a,"requestMedia",index)==1){a.pendingIndex=index;a.mediaPending=true;a.progressiveActive=true;a.progressiveTour=a.browsingTours;a.progressiveDepthApplied=false;a.menuVisible=true;updateMenuTexture(a);}
}
static void pollMedia(App& a){
    if(!a.progressiveActive)return;
    static auto last=std::chrono::steady_clock::now();
    auto now=std::chrono::steady_clock::now();if(now-last<std::chrono::milliseconds(100))return;last=now;
    int state=menuCall(a,"mediaState");
    bool browsing=a.browsingTours;int scene=a.tourSceneIndex;
    a.browsingTours=a.progressiveTour;a.tourSceneIndex=a.pendingScene;
    if(state==1){
        if(loadPanorama(a,a.pendingIndex)){
            if(a.mediaPending){loadMotionEffects(a,a.pendingIndex);a.hasDepthMap=false;a.headOriginSet=false;a.mediaPending=false;a.menuVisible=a.progressiveTour;a.virtualOffset={0.f,0.f,0.f};a.autoRotationPhase=0.f;a.lookYaw=0.f;a.lookPitch=0.f;loadStartGaze(a,a.pendingIndex);loadCameraTrack(a,a.pendingIndex);a.grabActive=false;a.lookMotion={0.f,0.f,0.f};a.inTour=a.progressiveTour;a.activeTourIndex=a.pendingIndex;a.tourMenu=a.inTour;a.sceneStarted=std::chrono::steady_clock::now();menuCall(a,"setTourMenu");{
            JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
            if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)==JNI_OK)attached=true;}
            if(env){jclass bridge=bridgeClass(a,env);if(bridge){auto m=env->GetStaticMethodID(bridge,"enterAudioScene","(IIZ)V");if(m)env->CallStaticVoidMethod(bridge,m,(jint)a.pendingIndex,(jint)a.pendingScene,(jboolean)a.progressiveTour);if(env->ExceptionCheck())env->ExceptionClear();env->DeleteLocalRef(bridge);}if(attached)vm->DetachCurrentThread();}
        }educationSceneChanged(a,a.pendingIndex,a.pendingScene,a.progressiveTour);if(a.menuVisible)updateMenuTexture(a);}
        }else if(a.mediaPending){a.mediaPending=false;a.progressiveActive=false;a.menuVisible=true;}
    }else if(state<0&&a.mediaPending){a.mediaPending=false;a.progressiveActive=false;a.menuVisible=true;updateMenuTexture(a);}
    if(!a.mediaPending&&a.progressiveActive&&!a.progressiveDepthApplied&&menuCall(a,"depthState")==1){
        updateDepthTexture(a,a.pendingIndex);a.progressiveDepthApplied=true;menuCall(a,"action",14);if(a.menuVisible)updateMenuTexture(a);
    }
    a.browsingTours=browsing;
    if(!a.mediaPending&&a.progressiveActive)a.tourSceneIndex=a.pendingScene;else a.tourSceneIndex=scene;
}
static int editorBridge(App& a,int command){
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return -1;attached=true;}
    int result=0;jclass cls=bridgeClass(a,env);
    if(cls){
        if(command==0){auto m=env->GetStaticMethodID(cls,"editorUI","(FIIZZ)V");if(m)env->CallStaticVoidMethod(cls,m,(jfloat)a.editorRadius,(jint)a.editorStrength,(jint)a.editorMode,(jboolean)a.editorDepth.dirty(),(jboolean)a.editorPanel);}
        if(command==1){auto m=env->GetStaticMethodID(cls,"editorReady","(Z)V");if(m)env->CallStaticVoidMethod(cls,m,(jboolean)a.editorDepth.valid());}
        if(command==2){auto m=env->GetStaticMethodID(cls,"editorSave","(II[B)Z");if(m&&a.editorDepth.valid()){auto bytes=env->NewByteArray((jsize)a.editorDepth.pixels.size());if(bytes){env->SetByteArrayRegion(bytes,0,(jsize)a.editorDepth.pixels.size(),reinterpret_cast<const jbyte*>(a.editorDepth.pixels.data()));result=env->CallStaticBooleanMethod(cls,m,(jint)a.editorDepth.w,(jint)a.editorDepth.h,bytes)==JNI_TRUE;env->DeleteLocalRef(bytes);}}}
        if(command==3){auto m=env->GetStaticMethodID(cls,"editorSaveState","()I");if(m)result=env->CallStaticIntMethod(cls,m);}
        if(env->ExceptionCheck()){env->ExceptionDescribe();env->ExceptionClear();result=-1;}env->DeleteLocalRef(cls);
    }
    if(attached)vm->DetachCurrentThread();return result;
}
static void editorUpload(App& a){
    if(!a.editorDepth.valid()||!a.editorDepth.changed)return;
    glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,a.depthTexture);glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
    glTexImage2D(GL_TEXTURE_2D,0,GL_R8,a.editorDepth.w,a.editorDepth.h,0,GL_RED,GL_UNSIGNED_BYTE,a.editorDepth.pixels.data());
    a.editorDepth.changed=false;
}
static void editorControls(App& a,bool toggle,bool select){
    if(a.editorSaving){int state=editorBridge(a,3);if(state==1){a.editorDepth.saved=a.editorDepth.pixels;a.editorSaving=false;}else if(state<0)a.editorSaving=false;}
    if(a.editorDepth.valid()&&!a.editorArmed){editorBridge(a,1);a.editorArmed=true;}
    if(toggle&&!a.mediaPending){
        a.editorDepth.end();
        if(a.hasPanorama){if(!a.menuVisible){a.editorPanel=true;a.menuVisible=true;}else if(a.editorPanel){a.editorPanel=false;a.menuVisible=false;}else if(a.editorDepth.valid()){a.editorPanel=true;}}
        else{a.menuVisible=true;startCatalog(a);}
        a.menuAnchored=false;editorBridge(a,0);updateMenuTexture(a);
    }
    if(a.menuVisible&&select&&a.menuCursorValid&&!a.mediaPending&&!a.editorSaving){
        float x=a.menuCursor.x*1024.f,y=(1.f-a.menuCursor.y)*512.f;
        if(a.editorPanel&&a.menuLayout==6){
            int col=(int)((x-22)/198),row=(int)((y-122)/68);
            if(x>=22&&y>=122&&col>=0&&col<5&&row>=0&&row<4&&x-22-col*198<184&&y-122-row*68<58){
                int n=row*5+col;
                switch(n){
                case 0:a.editorMode=1;break;case 1:a.editorMode=-1;break;
                case 2:a.editorMode=2;break;case 3:a.editorMode=3;break;case 4:a.editorMode=4;break;
                case 5:a.editorMode=5;break;case 6:a.editorMode=6;break;
                case 7:a.editorRadius=std::max(.25f,a.editorRadius*.75f);break;
                case 8:a.editorRadius=std::min(30.f,a.editorRadius*1.333333f);break;
                case 9:a.editorStrength=std::max(5,a.editorStrength-10);break;
                case 10:a.editorStrength=std::min(100,a.editorStrength+10);break;
                case 11:a.editorDepth.stepUndo();break;case 12:a.editorDepth.stepRedo();break;
                case 13:if(a.editorDepth.dirty()){a.editorDepth.end();a.editorSaving=editorBridge(a,2)==1;}break;
                case 14:a.editorDepth.revert();break;
                case 15:if(!a.editorDepth.dirty()){a.editorPanel=false;a.menuVisible=true;a.menuAnchored=false;}break;
                case 16:a.editorPanel=false;a.menuVisible=false;a.editorArmed=false;break;
                case 17:a.editorDepth.seam(a.editorRadius,1);break;
                case 18:a.editorDepth.seam(a.editorRadius,2);break;
                case 19:a.editorDepth.seam(a.editorRadius,3);break;
                }
                editorUpload(a);editorBridge(a,0);updateMenuTexture(a);
            }
        }else if(!a.editorPanel&&a.menuLayout==5){
            if(x>=850&&y>=37&&y<=69){startCatalog(a);updateMenuTexture(a);}
            else if(y>=466&&y<=501&&x>=18&&x<=206){int count=menuCall(a,"visibleCount");if(count>0){int pages=(count+11)/12;a.selectedPanoramaIndex=((a.selectedPanoramaIndex/12+(x<108?-1:1)+pages)%pages)*12;updateMenuTexture(a);}}
            else if(x>=18&&x<1014&&y>=84&&y<402&&!a.editorDepth.dirty()){int col=(int)((x-18)/249),row=(int)((y-84)/108),idx=a.selectedPanoramaIndex/12*12+row*4+col;if(idx<menuCall(a,"visibleCount")){a.browsingTours=false;a.selectedPanoramaIndex=idx;requestMedia(a,menuCall(a,"visibleIndex",idx),0);}}
        }
    }
    if(!a.menuVisible&&!a.mediaPending&&!a.editorSaving){
        XrActionStateGetInfo g{XR_TYPE_ACTION_STATE_GET_INFO};g.action=a.thumbstickAction;
        XrActionStateVector2f v{XR_TYPE_ACTION_STATE_VECTOR2F};g.subactionPath=a.leftHandPath;
        if(XR_SUCCEEDED(xrGetActionStateVector2f(a.session,&g,&v))&&v.isActive){a.stickX=v.currentState.x;a.stickY=v.currentState.y;}
        g.subactionPath=a.rightHandPath;v={XR_TYPE_ACTION_STATE_VECTOR2F};
        if(XR_SUCCEEDED(xrGetActionStateVector2f(a.session,&g,&v))&&v.isActive){a.lookX=v.currentState.x;a.lookY=v.currentState.y;}
    }
    if(!a.selectHeld){a.editorDepth.end();a.editorArmed=true;}
    editorBridge(a,0);
}
static void pollClassroom(App& a){
    if(a.editor)return;
    static auto last=std::chrono::steady_clock::time_point{};
    auto now=std::chrono::steady_clock::now();if(now-last<std::chrono::milliseconds(180))return;last=now;
    JavaVM* vm=a.android->activity->vm;JNIEnv* env=nullptr;bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)return;attached=true;}
    auto bridge=bridgeClass(a,env);
    int mode=0;int target[3]={-1,-1,0};float view[4]={0,0,75,-1};
    if(bridge){
        auto m=env->GetStaticMethodID(bridge,"classroomMode","()I");if(m)mode=env->CallStaticIntMethod(bridge,m);
        if(mode==2){
            auto t=env->GetStaticMethodID(bridge,"classroomTarget","()[I");
            auto arr=t?(jintArray)env->CallStaticObjectMethod(bridge,t):nullptr;
            if(arr){if(env->GetArrayLength(arr)==3)env->GetIntArrayRegion(arr,0,3,target);env->DeleteLocalRef(arr);}
            auto v=env->GetStaticMethodID(bridge,"classroomView","()[F");
            auto va=v?(jfloatArray)env->CallStaticObjectMethod(bridge,v):nullptr;
            if(va){if(env->GetArrayLength(va)==4)env->GetFloatArrayRegion(va,0,4,view);env->DeleteLocalRef(va);}
        }
        if(env->ExceptionCheck())env->ExceptionClear();
        env->DeleteLocalRef(bridge);
    }
    if(attached)vm->DetachCurrentThread();
    if(mode!=a.classroomMode){a.classroomMode=mode;a.classroomTour=-1;a.classroomScene=-1;a.classroomStamp=-1;a.classroomTurning=false;a.classroomViewPending=false;a.menuVisible=true;a.tourMenu=false;menuCall(a,"setTourMenu");updateMenuTexture(a);}
    if(mode==0){a.classroomActive=false;return;}
    a.classroomActive=mode==2&&target[0]>=0;
    if(!a.classroomActive){a.menuVisible=true;a.hasPanorama=false;a.classroomTour=-1;a.classroomScene=-1;a.classroomStamp=-1;a.classroomTurning=false;a.classroomViewPending=false;return;}
    a.classroomHide=target[2]!=0;
    if(!a.mediaPending&&(target[0]!=a.classroomTour||target[1]!=a.classroomScene)){
        a.classroomTour=target[0];a.classroomScene=target[1];a.classroomStamp=-1;a.classroomTurning=false;a.classroomViewPending=false;
        a.browsingTours=true;requestMedia(a,target[0],target[1]);
        if(!a.mediaPending){a.classroomTour=-1;a.classroomScene=-1;}
    }
    if(!a.mediaPending&&a.classroomTour==target[0]&&a.classroomScene==target[1]){
        if(a.classroomHide)a.menuVisible=false;
        if(view[3]<0){a.classroomStamp=-1;a.classroomTurning=false;a.classroomViewPending=false;}
        else if(view[3]!=a.classroomStamp){a.classroomStamp=view[3];a.classroomViewYaw=view[0];a.classroomViewPitch=view[1];a.classroomViewFov=view[2];a.classroomViewPending=true;}
    }
}
static void updateController(App& a) {
    pollMedia(a);
    pollClassroom(a);
    a.stickX=a.stickY=a.lookX=a.lookY=0.f;
    if(a.actionSet==XR_NULL_HANDLE||!a.sessionRunning)return;
    XrActiveActionSet active{a.actionSet,XR_NULL_PATH};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};sync.countActiveActionSets=1;sync.activeActionSets=&active;
    if(XR_FAILED(xrSyncActions(a.session,&sync)))return;
    bool toggle=readButton(a,a.menuToggleAction,a.menuToggleHeld);
    bool select=readButton(a,a.selectAction,a.selectHeld);
    if(a.editor){editorControls(a,toggle,select);return;}
    a.educationMode=menuCall(a,"educationMode");
    if(a.educationMode>0){
        if(!a.menuVisible||a.tourMenu||a.extraPanel!=0){a.menuVisible=true;a.tourMenu=false;a.extraPanel=0;a.menuAnchored=false;updateMenuTexture(a);}
        if(select&&a.menuCursorValid){
            const float x=a.menuCursor.x*1024.f,y=(1.f-a.menuCursor.y)*512.f;
            const auto cards=menuCards(a);
            for(int i=0;i<(int)cards.size();++i)if(menuContains(cards[i],a.menuCursor.x,a.menuCursor.y)){
                menuCall(a,"educationSelect",i);updateMenuTexture(a);break;
            }
        }
        return;
    }
    if(menuCall(a,"educationReturnCode")==1){
        a.inTour=false;a.tourMenu=false;a.progressiveActive=false;a.menuVisible=true;a.hasPanorama=false;a.extraPanel=0;
        menuCall(a,"setTourMenu");startCatalog(a);updateMenuTexture(a);return;
    }
    if(a.classroomMode!=0){
        if(toggle&&a.classroomActive&&!a.classroomHide){a.menuVisible=!a.menuVisible;a.menuAnchored=false;if(a.menuVisible)updateMenuTexture(a);}
        if(select&&a.menuVisible&&a.menuCursorValid){float x=a.menuCursor.x*1024.f,y=(1.f-a.menuCursor.y)*512.f;if(x>=40&&x<=490&&y>=280&&y<=350)menuCall(a,"action",30);}
        return;
    }
    if(a.mediaPending){a.grabActive=false;return;}
    if(toggle){a.extraPanel=0;menuCall(a,"extraMenuAction",3);a.menuVisible=!a.menuVisible;a.menuAnchored=false;if(!a.hasPanorama){a.menuVisible=true;startCatalog(a);}a.tourMenu=a.menuVisible&&a.inTour;menuCall(a,"setTourMenu");if(a.menuVisible)updateMenuTexture(a);}
    a.stickX=0.f;a.stickY=0.f;
    if(!a.menuVisible){
        XrActionStateGetInfo g{XR_TYPE_ACTION_STATE_GET_INFO};g.action=a.thumbstickAction;g.subactionPath=a.leftHandPath;
        XrActionStateVector2f v{XR_TYPE_ACTION_STATE_VECTOR2F};
        if(XR_SUCCEEDED(xrGetActionStateVector2f(a.session,&g,&v))&&v.isActive){a.stickX=v.currentState.x;a.stickY=v.currentState.y;}
        }
    if(a.inTour){
        int duration=menuCall(a,"tourDuration");
        if(duration>0&&std::chrono::steady_clock::now()-a.sceneStarted>=std::chrono::seconds(duration)){
            if(menuCall(a,"educationBlocksAdvance")==1)return;
            const int count=menuCall(a,"tourSceneCount",a.activeTourIndex);
            if(count>0&&a.tourSceneIndex+1<count){
                a.browsingTours=true;requestMedia(a,a.activeTourIndex,a.tourSceneIndex+1);a.sceneStarted=std::chrono::steady_clock::now();return;
            }
            educationStartFinal(a,a.activeTourIndex,0);
            a.menuVisible=true;a.tourMenu=false;a.menuAnchored=false;updateMenuTexture(a);return;
        }
    }
    if(a.menuVisible&&a.extraPanel!=0){
        if(select&&a.menuCursorValid){
            float x=a.menuCursor.x*1024.f,y=(1.f-a.menuCursor.y)*512.f;
            int code=0;
            if(y>=6&&y<=38&&x>=830)code=3;
            else if(a.extraPanel==1&&y>=460&&y<=498&&x>=18&&x<=276)code=x<143?4:5;
            else if(a.extraPanel==2&&y>=230&&y<=306&&x>=30&&x<990)code=6+std::min(2,(int)((x-30)/325));
            if(code){a.extraPanel=menuCall(a,"extraMenuAction",code);updateMenuTexture(a);}
        }
        return;
    }
    if(a.menuVisible&&select&&a.menuCursorValid){
        float x=a.menuCursor.x*1024.f,y=(1.f-a.menuCursor.y)*512.f;
        int code=0;
        if(a.tourMenu&&y>=460&&y<=498&&x>=400&&x<=910)code=x<660?1:2;
        if(!a.tourMenu&&y>=466&&y<=501&&x>=540&&x<=1005)code=x<770?1:2;
        if(code){a.extraPanel=menuCall(a,"extraMenuAction",code);updateMenuTexture(a);return;}
    }
    if(a.tourMenu&&a.menuVisible){
        if(select&&a.menuCursorValid){
            float x=a.menuCursor.x*1024.f,y=(1.f-a.menuCursor.y)*512.f;
            int code=0;
            if(y>=45&&y<=85&&x>=730&&x<=1006){menuCall(a,"action",18);updateMenuTexture(a);return;}
            if(y>=6&&y<=38&&x>=830){a.tourMenu=false;menuCall(a,"setTourMenu");a.browsingTours=true;updateMenuTexture(a);return;}
            if(x>=18&&x<1014&&y>=110&&y<362){int col=(int)((x-18)/249),row=(int)((y-110)/126);code=100+row*4+col;}
            else if(x>=18&&x<1014&&y>=366&&y<450){int n=(int)((y-366)/42)*4+(int)((x-18)/249);if(n==6||n==7){menuCall(a,"action",n==6?12:13);updateMenuTexture(a);return;}code=n+1;}
            else if(y>=460&&y<=498&&x>=18&&x<276)code=x<143?7:8;
            if(code){int next=menuCall(a,"tourMenuAction",code);if(next>=0){a.browsingTours=true;requestMedia(a,a.activeTourIndex,next);}else updateMenuTexture(a);}
        }
        return;
    }
    auto action=[&](int code){
        if(code==1||code==2)a.browsingTours=code==2;
        int value=menuCall(a,"action",code);if(value>=0)a.selectedPanoramaIndex=value;updateMenuTexture(a);
    };
    if(a.menuVisible){
        XrActionStateGetInfo leftGet{XR_TYPE_ACTION_STATE_GET_INFO};leftGet.action=a.thumbstickAction;leftGet.subactionPath=a.leftHandPath;
        XrActionStateVector2f left{XR_TYPE_ACTION_STATE_VECTOR2F};
        if(XR_SUCCEEDED(xrGetActionStateVector2f(a.session,&leftGet,&left))&&left.isActive){
            float y=left.currentState.y;if(std::abs(y)<.25f)a.leftStickHeld=false;
            else if(std::abs(y)>.72f&&!a.leftStickHeld){a.leftStickHeld=true;action(y>0?2:1);}
        }
    }
    XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};get.action=a.thumbstickAction;get.subactionPath=a.rightHandPath;
    XrActionStateVector2f stick{XR_TYPE_ACTION_STATE_VECTOR2F};
    if(XR_SUCCEEDED(xrGetActionStateVector2f(a.session,&get,&stick))&&stick.isActive){
        if(!a.menuVisible){a.lookX=stick.currentState.x;a.lookY=stick.currentState.y;return;}
        float x=stick.currentState.x;if(std::abs(x)<.25f)a.thumbstickHeld=false;
        else if(std::abs(x)>.72f&&!a.thumbstickHeld){
            a.thumbstickHeld=true;int delta=x>0?1:-1;
            if(a.menuVisible){int count=menuCall(a,"visibleCount");if(count>0)a.selectedPanoramaIndex=(a.selectedPanoramaIndex+delta+count)%count;updateMenuTexture(a);}

        }
    }
    if(!a.menuVisible||!select)return;
    if(!a.menuCursorValid)return;
    if(a.menuCursorValid){
        float x=a.menuCursor.x*1024.f,y=(1.f-a.menuCursor.y)*512.f;
        if(y>=6&&y<=38&&x>=158){int tab=(int)((x-158)/166);if(tab>=0&&tab<5){action(tab+1);return;}}
        if(menuCall(a,"action",11)==1){if(y>=350&&y<=388&&x>=490&&x<=990){action(33);return;}if(y>=466&&y<=501&&x>=18&&x<=530){if(x<=258)action(31);else if(x>=270){a.browsingTours=true;action(32);a.selectedPanoramaIndex=0;}return;}if(y>=400&&y<=450&&x>=32&&x<=990){if(x<=482)action(21);else if(x>=490)action(22);return;}if(x>=490&&x<=990&&y>=120&&y<=341){int n=(int)((y-120)/57);if(n>=0&&n<4&&y-120-n*57<=50)action(n==3?19:15+n);return;}if(y>=160&&y<=210&&x>=32&&x<=450)action(x<232?7:8);if(y>=280&&y<=330&&x>=32&&x<=450)action(x<232?12:13);return;}
        if(y>=46&&y<=76&&x>=900){action(9);return;}
        if(y>=412&&y<460&&x>=18){int row=(int)((y-412)/24),col=(int)((x-18)/27.5f);if(x>=981&&row==1){action(10);return;}if(col>=0&&col<35){action(100+row*35+col);return;}}
        if(y>=466&&y<=501){if(x>=214&&x<=349){action(6);return;}if(x>=360&&x<=530){action(34);return;}if(x>=18&&x<=206){int count=menuCall(a,"visibleCount");if(count>0){int page=a.selectedPanoramaIndex/12+(x<108?-1:1);int pages=(count+11)/12;page=(page+pages)%pages;a.selectedPanoramaIndex=page*12;updateMenuTexture(a);}return;}}
        if(y>=84&&y<402&&x>=18&&x<1014){int col=(int)((x-18)/249),row=(int)((y-84)/108);int index=(a.selectedPanoramaIndex/12)*12+row*4+col;int count=menuCall(a,"visibleCount");if(index>=0&&index<count)a.selectedPanoramaIndex=index;else return;}
        else return;
    }
    requestMedia(a,menuCall(a,"visibleIndex",a.selectedPanoramaIndex),0);
}

static XrVector3f cross3(const XrVector3f& a, const XrVector3f& b) {
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}

static XrVector3f rotateVector(const XrQuaternionf& q, const XrVector3f& v) {
    XrVector3f qv{q.x,q.y,q.z};
    XrVector3f inner = cross3(qv,v);
    inner.x += q.w*v.x; inner.y += q.w*v.y; inner.z += q.w*v.z;
    XrVector3f outer = cross3(qv,inner);
    return {v.x+2.f*outer.x, v.y+2.f*outer.y, v.z+2.f*outer.z};
}

static XrVector3f inverseRotateVector(const XrQuaternionf& q, const XrVector3f& v) {
    XrQuaternionf inverse{-q.x,-q.y,-q.z,q.w};
    return rotateVector(inverse,v);
}

static void updateMenuCursor(App& a, XrTime displayTime, const XrPosef& headPose,
                             const XrVector3f& headCenter, const XrFovf& fov) {
    a.menuCursorValid = false;
    a.editorAimValid=false;
    a.rayValid=false;
    a.grabDeltaX=a.grabDeltaY=0.f;
    if (a.controllerAimSpace == XR_NULL_HANDLE) {a.grabActive=false;return;}
    XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
    if (XR_FAILED(xrLocateSpace(a.controllerAimSpace, a.space, displayTime, &location))) {a.grabActive=false;return;}
    const XrSpaceLocationFlags required = XR_SPACE_LOCATION_POSITION_VALID_BIT |
                                          XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    if ((location.locationFlags & required) != required) {a.grabActive=false;return;}
    (void)headPose;(void)headCenter;(void)fov;
    
    const XrVector3f rayWorld = rotateVector(location.pose.orientation, {0.f,0.f,-1.f});
    if(a.editor&&!a.menuVisible){a.editorAimDirection=rayWorld;a.editorAimPosition=location.pose.position;a.editorAimValid=true;a.grabActive=false;return;}
    if(!a.menuVisible){
        if(a.selectHeld && !a.mediaPending){
            if(a.grabActive){
                float yaw=std::atan2(rayWorld.x,-rayWorld.z),oldYaw=std::atan2(a.grabDirection.x,-a.grabDirection.z);
                a.grabDeltaX=std::remainder(yaw-oldYaw,6.2831853f);
                a.grabDeltaY=std::asin(std::clamp(a.grabDirection.y,-1.f,1.f))-std::asin(std::clamp(rayWorld.y,-1.f,1.f));
                a.lookYaw+=a.grabDeltaX;a.lookPitch+=a.grabDeltaY;
            }
            a.grabDirection=rayWorld;a.grabActive=true;
        }else a.grabActive=false;
        return;
    }
    a.grabActive=false;
    a.rayStart=location.pose.position;
    a.rayEnd={a.rayStart.x+rayWorld.x*3.f,a.rayStart.y+rayWorld.y*3.f,a.rayStart.z+rayWorld.z*3.f};
    a.rayValid=true;
    if(!a.menuAnchored)return;
    const XrVector3f origin=inverseRotateVector(a.menuOrientation,{a.rayStart.x-a.menuCenter.x,a.rayStart.y-a.menuCenter.y,a.rayStart.z-a.menuCenter.z});
    const XrVector3f dir=inverseRotateVector(a.menuOrientation,rayWorld);
    // Intersect exactly the same cylindrical surfaces used by the vertex shader.
    float best=100.f;
    XrVector2f hit{};
    auto intersect=[&](const MenuRect& rect,float relief){
        float radius=3.5f-relief,oz=origin.z-1.f;
        float aa=dir.x*dir.x+dir.z*dir.z;
        float bb=origin.x*dir.x+oz*dir.z;
        float cc=origin.x*origin.x+oz*oz-radius*radius;
        float disc=bb*bb-aa*cc;
        if(aa<1e-6f||disc<0.f)return;
        float roots[]={(-bb-std::sqrt(disc))/aa,(-bb+std::sqrt(disc))/aa};
        for(float t:roots){
            if(t<=0.f||t>=best)continue;
            float x=origin.x+dir.x*t,y=origin.y+dir.y*t,z=oz+dir.z*t;
            float u=.5f+std::atan2(x,-z)*3.5f/(1.9f*a.panelScale);
            float v=.5f+y/(.95f*a.panelScale);
            if(!menuContains(rect,u,v))continue;
            best=t;hit={u,v};
        }
    };
    intersect({0,0,1024,512},0.f);
    for(const auto& card:menuCards(a))intersect(card,.045f);
    if(best==100.f)return;
    a.menuCursor=hit;a.menuCursorValid=true;
    // Re-evaluate the hovered face using its animated relief.
    for(const auto& card:menuCards(a))if(menuContains(card,hit.x,hit.y))intersect(card,menuRelief(a,card));
    a.menuCursor=hit;
    a.rayEnd={a.rayStart.x+rayWorld.x*best,a.rayStart.y+rayWorld.y*best,a.rayStart.z+rayWorld.z*best};

}

static XrQuaternionf multiplyQuat(const XrQuaternionf& a,const XrQuaternionf& b){
    return {a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,
            a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
            a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,
            a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
static void drawControllerRay(App& a,const XrView& view){
    if(!a.rayValid)return;
    if(!a.rayProgram){
        const char* vs=R"(#version 300 es
        layout(location=0) in vec2 position;
        uniform vec2 startPoint,endPoint;
        out vec2 uv;
        void main(){uv=position*.5+.5;vec2 d=endPoint-startPoint;vec2 n=normalize(vec2(-d.y,d.x)+vec2(1e-7,0.));gl_Position=vec4(mix(startPoint,endPoint,uv.x)+n*position.y*.012,0.,1.);}
        )";
        const char* fs=R"(#version 300 es
        precision mediump float;
        in vec2 uv;out vec4 color;
        void main(){float d=abs(uv.y*2.-1.);float core=1.-smoothstep(.08,.24,d);float glow=1.-smoothstep(.1,1.,d);color=vec4(mix(vec3(.05,.65,1.),vec3(.85,1.,1.),core),max(core,glow*.45));}
        )";
        GLuint v=compileShader(GL_VERTEX_SHADER,vs),f=compileShader(GL_FRAGMENT_SHADER,fs);
        if(!v||!f){if(v)glDeleteShader(v);if(f)glDeleteShader(f);return;}
        GLuint p=glCreateProgram();glAttachShader(p,v);glAttachShader(p,f);glLinkProgram(p);glDeleteShader(v);glDeleteShader(f);
        GLint ok=0;glGetProgramiv(p,GL_LINK_STATUS,&ok);if(!ok){glDeleteProgram(p);return;}a.rayProgram=p;
    }
    auto local=[&](XrVector3f p){return inverseRotateVector(view.pose.orientation,{p.x-view.pose.position.x,p.y-view.pose.position.y,p.z-view.pose.position.z});};
    auto p=local(a.rayStart),q=local(a.rayEnd);
    if(p.z>-.05f&&q.z>-.05f)return;
    auto clip=[](XrVector3f& x,const XrVector3f& y){if(x.z>-.05f){float t=(-.05f-x.z)/(y.z-x.z);x={x.x+(y.x-x.x)*t,x.y+(y.y-x.y)*t,-.05f};}};
    clip(p,q);clip(q,p);
    float l=std::tan(view.fov.angleLeft),r=std::tan(view.fov.angleRight),b=std::tan(view.fov.angleDown),t=std::tan(view.fov.angleUp);
    auto project=[&](XrVector3f v){return XrVector2f{2.f*(v.x/-v.z-l)/(r-l)-1.f,2.f*(v.y/-v.z-b)/(t-b)-1.f};};
    auto x=project(p),y=project(q);
    glUseProgram(a.rayProgram);
    glUniform2f(glGetUniformLocation(a.rayProgram,"startPoint"),x.x,x.y);
    glUniform2f(glGetUniformLocation(a.rayProgram,"endPoint"),y.x,y.y);
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glBindBuffer(GL_ARRAY_BUFFER,a.panoramaVbo);glEnableVertexAttribArray(0);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,nullptr);
    glDrawArrays(GL_TRIANGLE_STRIP,0,4);glDisableVertexAttribArray(0);glBindBuffer(GL_ARRAY_BUFFER,0);glDisable(GL_BLEND);glUseProgram(0);
}
static void renderFrame(App& a) {
    XrFrameWaitInfo wi{XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState fs{XR_TYPE_FRAME_STATE};
    XrResult waitResult=xrWaitFrame(a.session, &wi, &fs);
    if (XR_FAILED(waitResult)) { LOGE("xrWaitFrame: %d",waitResult); return; }
    updateController(a);
    static auto lastMenu = std::chrono::steady_clock::now();
    auto now = std::chrono::steady_clock::now();
    if(a.menuVisible && now-lastMenu>std::chrono::milliseconds(120)){pollMenuTexture(a);lastMenu=now;}
    XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO};
    XrResult beginResult=xrBeginFrame(a.session, &bi);
    if (XR_FAILED(beginResult)) { LOGE("xrBeginFrame: %d",beginResult); return; }

    std::vector<XrView> views(a.eyes.size(), {XR_TYPE_VIEW});
    XrViewState vs{XR_TYPE_VIEW_STATE};
    XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO};
    li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    li.displayTime = fs.predictedDisplayTime; li.space = a.space;
    uint32_t viewCount = 0;
    const XrResult located = xrLocateViews(a.session, &li, &vs,
        (uint32_t)views.size(), &viewCount, views.data());

    std::vector<XrCompositionLayerProjectionView> projectionViews;
    if (fs.shouldRender && XR_SUCCEEDED(located) && viewCount == a.eyes.size()) {
        if (!a.headOriginSet && viewCount >= 2) {
            a.headOrigin.x = (views[0].pose.position.x + views[1].pose.position.x) * 0.5f;
            a.headOrigin.y = (views[0].pose.position.y + views[1].pose.position.y) * 0.5f;
            a.headOrigin.z = (views[0].pose.position.z + views[1].pose.position.z) * 0.5f;
            a.headOriginSet = true;
        }
        XrVector3f headCenter{0.f,0.f,0.f};
        for (uint32_t i=0;i<viewCount;i++) {
            headCenter.x += views[i].pose.position.x/(float)viewCount;
            headCenter.y += views[i].pose.position.y/(float)viewCount;
            headCenter.z += views[i].pose.position.z/(float)viewCount;
        }
        // Bounded persistent virtual translation, not artificial head rotation.
        static auto moveLast=std::chrono::steady_clock::now();
        auto moveNow=std::chrono::steady_clock::now();
        float dt=std::min(.05f,std::chrono::duration<float>(moveNow-moveLast).count());moveLast=moveNow;
        float sx=std::abs(a.stickX)>.15f?a.stickX:0.f,sy=std::abs(a.stickY)>.15f?a.stickY:0.f;
        if(a.menuVisible||!a.hasDepthMap||a.mediaPending){sx=0;sy=0;}
        float stickLength=std::sqrt(sx*sx+sy*sy);
        if(stickLength>1.f){sx/=stickLength;sy/=stickLength;}
        if(a.educationMode>0)a.menuAnchored=false;
        if(a.menuVisible&&!a.menuAnchored){
            a.menuCenter=headCenter;a.menuOrientation=views[0].pose.orientation;a.menuAnchored=true;
        }
        if(!a.menuVisible)a.menuAnchored=false;
        updateMenuCursor(a, fs.predictedDisplayTime, views[0].pose, headCenter, views[0].fov);
        a.menuHover+=( (a.menuCursorValid?1.f:0.f)-a.menuHover)*(1.f-std::exp(-dt*14.f));
        float lx=std::abs(a.lookX)>.15f?a.lookX:0.f,ly=std::abs(a.lookY)>.15f?a.lookY:0.f;
        if(!a.menuVisible&&!a.mediaPending){
            a.lookYaw-=lx*dt*1.4f;a.lookPitch+=ly*dt*1.1f;
        }else lx=ly=0.f;
        if(a.startGazePending){
            // The website camera uses longitude measured from +X, whereas OpenXR
            // starts on -Z. Panorama UV longitude is measured from -Z.
            auto forward=rotateVector(views[0].pose.orientation,{0.f,0.f,-1.f});
            float currentYaw=std::atan2(forward.x,-forward.z);
            float currentPitch=std::asin(std::clamp(forward.y,-1.f,1.f));
            float targetYaw=(90.f-a.startGaze.x)*.0174532925199433f;
            float targetPitch=a.startGaze.y*.0174532925199433f;
            a.lookYaw=currentYaw-targetYaw;
            a.lookPitch=targetPitch-currentPitch;
            a.startGazePending=false;
        }
        if(a.classroomActive&&a.classroomViewPending&&!a.mediaPending){
            auto forward=rotateVector(views[0].pose.orientation,{0.f,0.f,-1.f});
            float currentYaw=std::atan2(forward.x,-forward.z);
            float currentPitch=std::asin(std::clamp(forward.y,-1.f,1.f));
            float targetYaw=(90.f-a.classroomViewYaw)*.01745329252f;
            float targetPitch=a.classroomViewPitch*.01745329252f;
            a.classroomFromYaw=a.lookYaw;a.classroomFromPitch=a.lookPitch;
            a.classroomToYaw=a.lookYaw+std::remainder(currentYaw-targetYaw-a.lookYaw,6.2831853f);
            a.classroomToPitch=std::clamp(targetPitch-currentPitch,-1.2f,1.2f);
            a.classroomTurnDuration=std::clamp(.45f+.344f*std::hypot(a.classroomToYaw-a.lookYaw,a.classroomToPitch-a.lookPitch),.45f,1.6f);
            a.classroomTurnTime=0.f;a.classroomTurning=true;a.classroomViewPending=false;
        }
        if(a.classroomTurning){
            a.classroomTurnTime+=dt;float t=std::clamp(a.classroomTurnTime/a.classroomTurnDuration,0.f,1.f);float e=t*t*(3.f-2.f*t);
            a.lookYaw=a.classroomFromYaw+(a.classroomToYaw-a.classroomFromYaw)*e;
            a.lookPitch=a.classroomFromPitch+(a.classroomToPitch-a.classroomFromPitch)*e;
            if(t>=1.f)a.classroomTurning=false;
        }
        if(!a.classroomActive)updateCameraTrack(a);
        const bool autoRotating=!a.classroomActive&&!a.editor&&a.hasPanorama&&!a.menuVisible&&!a.grabActive&&!a.trackWasPlaying&&a.sceneRotationSpeed>0.f&&std::abs(lx)<.1f&&std::abs(ly)<.1f&&std::abs(sx)<.1f&&std::abs(sy)<.1f;
        if(autoRotating){a.lookYaw+=a.sceneRotationSpeed*dt*.01745329252f;a.autoRotationPhase=std::remainder(a.autoRotationPhase+dt*.6f,6.2831853f);}
        a.lookYaw=std::remainder(a.lookYaw,6.2831853f);
        a.lookPitch=std::clamp(a.lookPitch,-1.2f,1.2f);
        XrQuaternionf yaw{0.f,std::sin(a.lookYaw*.5f),0.f,std::cos(a.lookYaw*.5f)};
        XrQuaternionf pitch{std::sin(a.lookPitch*.5f),0.f,0.f,std::cos(a.lookPitch*.5f)};
        auto sceneRotation=multiplyQuat(yaw,pitch);
        if(a.educationMode==2){
            auto gazeRay=rotateVector(sceneRotation,rotateVector(views[0].pose.orientation,{0.f,0.f,-1.f}));
            const float yawDeg=std::atan2(gazeRay.x,-gazeRay.z)*57.2957795f;
            const float pitchDeg=std::asin(std::clamp(gazeRay.y,-1.f,1.f))*57.2957795f;
            educationGaze(a,yawDeg,pitchDeg);
        }
        if(a.editor){
            a.sceneRotationSpeed=0;a.motionParams.fill(0.f);a.editorBrushVisible=false;
            if(!a.menuVisible&&!a.mediaPending&&!a.editorSaving&&a.editorAimValid&&a.editorDepth.valid()){
                auto ray=rotateVector(sceneRotation,a.editorAimDirection);
                // Match the viewer's inverse sphere intersection using controller origin.
                auto origin=rotateVector(sceneRotation,{a.editorAimPosition.x-a.headOrigin.x+a.virtualOffset.x,a.editorAimPosition.y-a.headOrigin.y+a.virtualOffset.y,a.editorAimPosition.z-a.headOrigin.z+a.virtualOffset.z});
                origin={origin.x*a.depthStrength*a.depthMotionGain,origin.y*a.depthStrength*a.depthMotionGain,origin.z*a.depthStrength*a.depthMotionGain};
                float len=std::sqrt(origin.x*origin.x+origin.y*origin.y+origin.z*origin.z);
                if(len>.45f){origin.x*=.45f/len;origin.y*=.45f/len;origin.z*=.45f/len;}
                auto uvFor=[](XrVector3f v){float n=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);return XrVector2f{.5f+std::atan2(v.x,-v.z)/(2*DepthBrush::pi),.5f-std::asin(std::clamp(v.y/std::max(.0001f,n),-1.f,1.f))/DepthBrush::pi};};
                auto uv=uvFor(ray);
                for(int i=0;i<8;i++){
                    float d=a.editorDepth.sample(uv.x,uv.y);d=d+(std::pow(d,.55f)-d)*a.depthNonlinear;
                    float radius=1.f/(.045f+(1.25f-.045f)*d*d),b=origin.x*ray.x+origin.y*ray.y+origin.z*ray.z,oo=origin.x*origin.x+origin.y*origin.y+origin.z*origin.z;
                    float t=-b+std::sqrt(std::max(.0001f,b*b+radius*radius-oo));
                    uv=uvFor({origin.x+ray.x*t,origin.y+ray.y*t,origin.z+ray.z*t});
                }
                a.editorBrushUV=uv;a.editorBrushVisible=true;
                if(a.selectHeld&&a.editorArmed){float amount=a.editorStrength*.01f*90.f*dt;
                    a.editorDepth.paint(uv.x,uv.y,a.editorRadius,amount,a.editorMode,a.editorLastUV.x,a.editorLastUV.y);
                    a.editorLastUV=uv;editorUpload(a);
                }else{a.editorDepth.end();a.editorLastUV=uv;}
            }else a.editorDepth.end();
        }
        // Bounded horizontal movement relative to viewing direction.
        XrVector3f forward=rotateVector(views[0].pose.orientation,{0.f,0.f,-1.f});
        float horizontal=std::sqrt(forward.x*forward.x+forward.z*forward.z);
        if(horizontal>.001f){forward.x/=horizontal;forward.z/=horizontal;}
        else{forward.x=0.f;forward.z=-1.f;}
        XrVector3f target=a.virtualOffset;
        target.x+=(-forward.z*sx+forward.x*sy)*dt*.65f;
        target.z+=(forward.x*sx+forward.z*sy)*dt*.65f;
        float distance=std::sqrt(target.x*target.x+target.z*target.z);
        if(distance>.55f){target.x*=.55f/distance;target.z*=.55f/distance;}
        a.virtualOffset=target;
        // A small temporary lateral shift makes stick rotation visibly depth-aware.
        float mx=std::clamp(lx-a.grabDeltaX/std::max(dt,.005f)*.5f,-1.f,1.f);
        float my=std::clamp(ly+a.grabDeltaY/std::max(dt,.005f)*.5f,-1.f,1.f);
        XrVector3f desired=rotateVector(views[0].pose.orientation,{mx*.18f,my*.12f,0.f});
        float smoothing=1.f-std::exp(-dt*10.f);
        a.lookMotion.x+=(desired.x-a.lookMotion.x)*smoothing;
        a.lookMotion.y+=(desired.y-a.lookMotion.y)*smoothing;
        a.lookMotion.z+=(desired.z-a.lookMotion.z)*smoothing;
        const auto motion=a.lookMotion;
        a.motionTime=std::chrono::duration<float>(std::chrono::steady_clock::now()-a.sceneStarted).count();
        bool validFrame = true;
        projectionViews.resize(viewCount);
        for (uint32_t i = 0; i < viewCount; ++i) {
            auto& eye = a.eyes[i];
            uint32_t index = 0;
            XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            if (XR_FAILED(xrAcquireSwapchainImage(eye.handle, &ai, &index))) { validFrame=false; break; }
            XrSwapchainImageWaitInfo swi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            swi.timeout = XR_INFINITE_DURATION;
            if (XR_FAILED(xrWaitSwapchainImage(eye.handle, &swi))) { validFrame=false; break; }
            glBindFramebuffer(GL_FRAMEBUFFER, eye.framebuffers[index]);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                eye.images[index].image, 0);

            GLenum status=glCheckFramebufferStatus(GL_FRAMEBUFFER);
            if(status!=GL_FRAMEBUFFER_COMPLETE){LOGE("Framebuffer incomplete: %x",status);validFrame=false;}
            glViewport(0, 0, (GLsizei)eye.width, (GLsizei)eye.height);
            glClear(GL_COLOR_BUFFER_BIT);
            XrVector3f headOffset{views[i].pose.position.x - a.headOrigin.x,
                                  views[i].pose.position.y - a.headOrigin.y,
                                  views[i].pose.position.z - a.headOrigin.z};
            XrVector3f shifted{headOffset.x+a.virtualOffset.x,headOffset.y+a.virtualOffset.y,headOffset.z+a.virtualOffset.z};
            XrView sceneView=views[i];
            sceneView.pose.orientation=multiplyQuat(sceneRotation,views[i].pose.orientation);
            // Scale tangent coordinates, not angles or equirectangular UVs.
            // Both eyes share the same authored scale, keeping the original
            // asymmetric optical frusta and eye poses intact in submission.
            const auto zoomAngle=[&](float angle){return std::atan(std::tan(angle)*a.trackZoomScale);};
            sceneView.fov.angleLeft=zoomAngle(views[i].fov.angleLeft);
            sceneView.fov.angleRight=zoomAngle(views[i].fov.angleRight);
            sceneView.fov.angleUp=zoomAngle(views[i].fov.angleUp);
            sceneView.fov.angleDown=zoomAngle(views[i].fov.angleDown);
            shifted={shifted.x+motion.x,shifted.y+motion.y,shifted.z+motion.z};
            shifted=rotateVector(sceneRotation,shifted);
            XrVector3f depthOffset{shifted.x*a.depthMotionGain,shifted.y*a.depthMotionGain,shifted.z*a.depthMotionGain};
            if(autoRotating){auto sway=rotateVector(sceneView.pose.orientation,{std::sin(a.autoRotationPhase)*.035f*a.depthRotationGain,0.f,0.f});depthOffset.x+=sway.x;depthOffset.y+=sway.y;depthOffset.z+=sway.z;}
            drawPanorama(a,sceneView,depthOffset);
            drawEmitters(a,sceneView,shifted,(float)eye.height);
            if (a.menuVisible && a.hasMenuTexture) {
                drawMenu(a,views[i]);
            }
            else if (!a.hasPanorama) drawDiagnosticPanel(eye);
            if(a.menuVisible)drawControllerRay(a,views[i]);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            glFlush();
            if(XR_FAILED(xrReleaseSwapchainImage(eye.handle, &release)))validFrame=false;

            auto& pv = projectionViews[i];
            pv.type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
            pv.pose = views[i].pose; pv.fov = views[i].fov;
            pv.subImage.swapchain = eye.handle;
            pv.subImage.imageRect.offset = {0, 0};
            pv.subImage.imageRect.extent = {(int32_t)eye.width, (int32_t)eye.height};
            pv.subImage.imageArrayIndex = 0;
        }
        if(!validFrame)projectionViews.clear();
    }
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.space = a.space;
    layer.viewCount = (uint32_t)projectionViews.size();
    layer.views = projectionViews.data();
    const XrCompositionLayerBaseHeader* layers[] = {reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer)};
    XrFrameEndInfo ei{XR_TYPE_FRAME_END_INFO};
    ei.displayTime = fs.predictedDisplayTime;
    ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    if (!projectionViews.empty()) { ei.layerCount = 1; ei.layers = layers; }
    XrResult frameResult=xrEndFrame(a.session, &ei);
    static int frames=0;
    if(frames++<5 || (XR_FAILED(frameResult)&&frames%120==0))LOGI("Frame %d: shouldRender=%d views=%u layers=%u result=%d",frames,fs.shouldRender,viewCount,ei.layerCount,frameResult);
}

static void pollEvents(App& a) {
    XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    while (xrPollEvent(a.instance, &event) == XR_SUCCESS) {
        if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            auto* changed = reinterpret_cast<XrEventDataSessionStateChanged*>(&event);
            a.sessionState = changed->state;
            LOGI("OpenXR session state: %d",changed->state);
            audioState(a,changed->state==XR_SESSION_STATE_FOCUSED?1:0);
            if (changed->state == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};                begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                XrResult result=xrBeginSession(a.session, &begin);
                a.sessionRunning = XR_SUCCEEDED(result);
                LOGI("xrBeginSession: %d",result);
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
    LOGI("Android command: %d",cmd);
    if(cmd==APP_CMD_RESUME) a->resumed=true;
    if(cmd==APP_CMD_PAUSE) a->resumed=false;
    if(cmd==APP_CMD_INIT_WINDOW) a->windowReady=true;
    if(cmd==APP_CMD_TERM_WINDOW) a->windowReady=false;
    if (cmd == APP_CMD_DESTROY) a->running = false;
}

void android_main(android_app* android) {
    app_dummy();
    App a; a.android = android;
    android->userData = &a; android->onAppCmd = handleCmd;
    LOGI("MiniVR Quest build 0.1.9 spatial menu");
    // Process Android lifecycle before creating an immersive session.
    while(a.running && !android->destroyRequested && (!a.resumed || !a.windowReady)){
        int events=0;android_poll_source* source=nullptr;
        int result=ALooper_pollOnce(100,nullptr,&events,reinterpret_cast<void**>(&source));
        if(result>=0 && source)source->process(android,source);
    }
    if(!a.running || android->destroyRequested)return;
    if (!initOpenXr(a)) { LOGE("OpenXR initialization failed"); ANativeActivity_finish(android->activity); return; }
    if (!createSession(a)) { LOGE("OpenXR session/swapchain creation failed"); ANativeActivity_finish(android->activity); return; }
    if (!initPanoramaRenderer(a)) LOGE("Panorama renderer initialization failed");
    LOGI("GL version: %s",reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    // Start with the catalogue rather than blocking startup on a large panorama.
    a.menuVisible = true;
    menuCall(a,"action",20);
    updateMenuTexture(a);
    startCatalog(a);
    LOGI("MiniVR Quest OpenXR session initialized");
    while (a.running) {
        int events = 0;
        android_poll_source* source = nullptr;
        int timeout = a.sessionRunning ? 0 : 25;
        while (ALooper_pollOnce(timeout, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            timeout=0;
            if (source) source->process(android, source);
            if (android->destroyRequested) { a.running = false; break; }
            source = nullptr;
        }
        pollEvents(a);
        if (a.sessionRunning && a.running) renderFrame(a);
    }
    audioState(a,2);
    destroySwapchains(a);
    glDeleteTextures(4,a.motionTextures);
    if (a.panoramaTexture) glDeleteTextures(1, &a.panoramaTexture);
    if (a.depthTexture) glDeleteTextures(1, &a.depthTexture);
    if (a.menuTexture) glDeleteTextures(1, &a.menuTexture);
    if (a.menuUploadTexture) glDeleteTextures(1,&a.menuUploadTexture);
    if (a.menuProgram) glDeleteProgram(a.menuProgram);
    if (a.menuMesh) glDeleteBuffers(1,&a.menuMesh);
    if (a.rayProgram) glDeleteProgram(a.rayProgram);
    if (a.panoramaVbo) glDeleteBuffers(1, &a.panoramaVbo);


    if (a.panoramaProgram) glDeleteProgram(a.panoramaProgram);

    if (a.controllerAimSpace != XR_NULL_HANDLE) xrDestroySpace(a.controllerAimSpace);
    if (a.space != XR_NULL_HANDLE) xrDestroySpace(a.space);
    if (a.session != XR_NULL_HANDLE) xrDestroySession(a.session);
    if (a.actionSet != XR_NULL_HANDLE) xrDestroyActionSet(a.actionSet);
    if (a.instance != XR_NULL_HANDLE) xrDestroyInstance(a.instance);
    if (a.display != EGL_NO_DISPLAY) {
        eglMakeCurrent(a.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (a.surface != EGL_NO_SURFACE) eglDestroySurface(a.display, a.surface);
        if (a.context != EGL_NO_CONTEXT) eglDestroyContext(a.display, a.context);
        eglTerminate(a.display);
    }
    LOGI("MiniVR Quest shutdown");
}