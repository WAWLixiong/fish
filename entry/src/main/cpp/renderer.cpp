#include "renderer.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <hilog/log.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#include "boids.h"
#include "scene.h"

namespace aq {

namespace {

constexpr uint32_t kLogDomain = 0x0001;
constexpr const char* kLogTag = "Aquarium";

void OnSurfaceCreatedCallback(OH_NativeXComponent* component, void* window) {
    uint64_t width = 0;
    uint64_t height = 0;
    OH_NativeXComponent_GetXComponentSize(component, window, &width, &height);
    OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                 "XComponent surface created: %{public}llu x %{public}llu",
                 static_cast<unsigned long long>(width),
                 static_cast<unsigned long long>(height));
    Engine::Get().OnSurfaceCreated(window, static_cast<int>(width), static_cast<int>(height));
}

void OnSurfaceChangedCallback(OH_NativeXComponent* component, void* window) {
    uint64_t width = 0;
    uint64_t height = 0;
    OH_NativeXComponent_GetXComponentSize(component, window, &width, &height);
    OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                 "XComponent surface changed: %{public}llu x %{public}llu",
                 static_cast<unsigned long long>(width),
                 static_cast<unsigned long long>(height));
    Engine::Get().OnSurfaceChanged(window, static_cast<int>(width), static_cast<int>(height));
}

void OnSurfaceDestroyedCallback(OH_NativeXComponent* component, void* window) {
    (void)component;
    (void)window;
    OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag, "XComponent surface destroyed");
    Engine::Get().OnSurfaceDestroyed();
}

void DispatchTouchEventCallback(OH_NativeXComponent* component, void* window) {
    (void)component;
    (void)window;
}

} // namespace

Engine& Engine::Get() {
    static Engine instance;
    return instance;
}

Engine::~Engine() {
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        quit_ = true;
    }
    stateCv_.notify_all();
    if (renderThread_.joinable()) {
        renderThread_.join();
    }
}

void Engine::BindXComponent(OH_NativeXComponent* component) {
    if (component == nullptr) {
        return;
    }
    xcomponent_ = component;
    callbacks_.OnSurfaceCreated = OnSurfaceCreatedCallback;
    callbacks_.OnSurfaceChanged = OnSurfaceChangedCallback;
    callbacks_.OnSurfaceDestroyed = OnSurfaceDestroyedCallback;
    callbacks_.DispatchTouchEvent = DispatchTouchEventCallback;

    int32_t result = OH_NativeXComponent_RegisterCallback(component, &callbacks_);
    OH_LOG_Print(LOG_APP, result == 0 ? LOG_INFO : LOG_ERROR, kLogDomain, kLogTag,
                 "Register XComponent callbacks: %{public}d", result);
}

void Engine::OnSurfaceCreated(void* window, int width, int height) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    window_ = window;
    width_ = width;
    height_ = height;
    ++surfaceGeneration_;
    StartRenderThreadLocked();
    stateCv_.notify_all();
}

void Engine::OnSurfaceChanged(void* window, int width, int height) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    window_ = window;
    width_ = width;
    height_ = height;
    ++surfaceGeneration_;
    StartRenderThreadLocked();
    stateCv_.notify_all();
}

void Engine::OnSurfaceDestroyed() {
    std::lock_guard<std::mutex> lock(stateMutex_);
    window_ = nullptr;
    ++surfaceGeneration_;
    stateCv_.notify_all();
}

void Engine::StartRenderThreadLocked() {
    if (!threadStarted_) {
        threadStarted_ = true;
        renderThread_ = std::thread(&Engine::RenderLoop, this);
    }
}

void Engine::FeedAt(float normalizedX, float normalizedY) {
    std::lock_guard<std::mutex> lock(feedMutex_);
    FeedRequest request;
    request.x = normalizedX;
    request.y = normalizedY;
    request.random = false;
    feedRequests_.push_back(request);
}

void Engine::FeedRandom() {
    std::lock_guard<std::mutex> lock(feedMutex_);
    FeedRequest request;
    request.random = true;
    feedRequests_.push_back(request);
}

void Engine::SetNight(bool night) {
    nightTarget_.store(night);
}

void Engine::ApplyFeeds(Aquarium& aquarium, const Camera& camera, int width, int height) {
    std::vector<FeedRequest> requests;
    {
        std::lock_guard<std::mutex> lock(feedMutex_);
        requests.swap(feedRequests_);
    }
    if (requests.empty()) {
        return;
    }

    float aspect = static_cast<float>(width) / static_cast<float>(std::max(height, 1));
    float tanHalf = std::tan(camera.fovY * 0.5f);

    for (const FeedRequest& request : requests) {
        if (request.random) {
            aquarium.FeedRandom();
            continue;
        }
        float nx = clampf(request.x, 0.0f, 1.0f);
        float ny = clampf(request.y, 0.0f, 1.0f);
        float ndcX = nx * 2.0f - 1.0f;
        float z = clampf(2.6f - ny * 5.2f, -2.8f, 2.6f);
        float depth = kCameraZ - z;
        float x = ndcX * tanHalf * depth * aspect;
        x = clampf(x, -aquarium.XBound() + 0.5f, aquarium.XBound() - 0.5f);
        aquarium.FeedAt(x, z, 10);
    }
}

void Engine::RenderLoop() {
    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display == EGL_NO_DISPLAY) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "No EGL display");
        return;
    }
    if (eglInitialize(display, nullptr, nullptr) != EGL_TRUE) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "eglInitialize failed: 0x%{public}x",
                     eglGetError());
        return;
    }

    const EGLint configAttributes[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24,
        EGL_NONE,
    };
    EGLConfig config = nullptr;
    EGLint configCount = 0;
    if (eglChooseConfig(display, configAttributes, &config, 1, &configCount) != EGL_TRUE || configCount == 0) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "eglChooseConfig failed: 0x%{public}x",
                     eglGetError());
        eglTerminate(display);
        return;
    }

    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint contextAttributes[] = {
        EGL_CONTEXT_CLIENT_VERSION, 3,
        EGL_NONE,
    };
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttributes);
    if (context == EGL_NO_CONTEXT) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "eglCreateContext failed: 0x%{public}x",
                     eglGetError());
        eglTerminate(display);
        return;
    }
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);

    OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag, "GL_VERSION: %{public}s",
                 reinterpret_cast<const char*>(glGetString(GL_VERSION)));

    Scene scene;
    if (!scene.Init()) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "Scene initialization failed");
    }

    Aquarium aquarium;
    float night = 0.0f;
    double elapsed = 0.0;
    auto previousTime = std::chrono::steady_clock::now();

    while (true) {
        void* window = nullptr;
        int width = 0;
        int height = 0;
        uint64_t generation = 0;
        {
            std::unique_lock<std::mutex> lock(stateMutex_);
            stateCv_.wait(lock, [this]() { return quit_ || window_ != nullptr; });
            if (quit_) {
                break;
            }
            window = window_;
            width = width_;
            height = height_;
            generation = surfaceGeneration_;
        }

        if (window == nullptr || width <= 0 || height <= 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            continue;
        }

        EGLSurface eglSurface = eglCreateWindowSurface(
            display, config, reinterpret_cast<EGLNativeWindowType>(window), nullptr);
        if (eglSurface == EGL_NO_SURFACE) {
            OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                         "eglCreateWindowSurface failed: 0x%{public}x", eglGetError());
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            continue;
        }
        if (eglMakeCurrent(display, eglSurface, eglSurface, context) != EGL_TRUE) {
            OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "eglMakeCurrent failed: 0x%{public}x",
                         eglGetError());
            eglDestroySurface(display, eglSurface);
            continue;
        }
        eglSwapInterval(display, 1);
        previousTime = std::chrono::steady_clock::now();

        OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                     "Rendering surface %{public}dx%{public}d", width, height);

        while (true) {
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                if (quit_ || window_ == nullptr || surfaceGeneration_ != generation) {
                    break;
                }
                width = width_;
                height = height_;
            }

            if (width <= 0 || height <= 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
                continue;
            }

            auto now = std::chrono::steady_clock::now();
            float dt = std::chrono::duration<float>(now - previousTime).count();
            previousTime = now;
            dt = clampf(dt, 0.0f, 0.05f);
            elapsed += static_cast<double>(dt);

            float targetNight = nightTarget_.load() ? 1.0f : 0.0f;
            night += (targetNight - night) * clampf(dt * 3.0f, 0.0f, 1.0f);

            float aspect = static_cast<float>(width) / static_cast<float>(height);
            aquarium.Resize(aspect, kCameraZ, CameraFov(aspect));
            Camera camera = MakeCamera(aspect, static_cast<float>(elapsed));
            ApplyFeeds(aquarium, camera, width, height);
            aquarium.Update(dt, static_cast<float>(elapsed));

            scene.Render(aquarium, static_cast<float>(elapsed), night, camera, width, height);

            if (eglSwapBuffers(display, eglSurface) != EGL_TRUE) {
                OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "eglSwapBuffers failed: 0x%{public}x",
                             eglGetError());
                break;
            }
        }

        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
        eglDestroySurface(display, eglSurface);
    }

    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(display, context);
    eglTerminate(display);
}

} // namespace aq
