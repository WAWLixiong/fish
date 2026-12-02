#pragma once

#include <ace/xcomponent/native_interface_xcomponent.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

#include "scene.h"

namespace aq {

class Engine {
public:
    static Engine& Get();

    void BindXComponent(OH_NativeXComponent* component);
    void OnSurfaceCreated(void* window, int width, int height);
    void OnSurfaceChanged(void* window, int width, int height);
    void OnSurfaceDestroyed();

    void FeedAt(float normalizedX, float normalizedY);
    void FeedRandom();
    void SetNight(bool night);

private:
    struct FeedRequest {
        float x = 0.5f;
        float y = 0.5f;
        bool random = false;
    };

    Engine() = default;
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void StartRenderThreadLocked();
    void RenderLoop();
    void ApplyFeeds(Aquarium& aquarium, const Camera& camera, int width, int height);

    OH_NativeXComponent* xcomponent_ = nullptr;
    OH_NativeXComponent_Callback callbacks_{};

    std::thread renderThread_;
    std::mutex stateMutex_;
    std::condition_variable stateCv_;
    void* window_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    uint64_t surfaceGeneration_ = 0;
    bool quit_ = false;
    bool threadStarted_ = false;

    std::mutex feedMutex_;
    std::vector<FeedRequest> feedRequests_;
    std::atomic<bool> nightTarget_{false};
};

} // namespace aq
