#pragma once

#include <GLES3/gl3.h>

#include <vector>

#include "boids.h"

namespace aq {

extern const float kCameraZ;

float CameraFov(float aspect);

struct Camera {
    Vec3 eye = {0.0f, 0.5f, kCameraZ};
    Vec3 target = {0.0f, -0.1f, -0.3f};
    float fovY = 0.8f;
    float aspect = 0.5f;
    Mat4 viewProj;
};

Camera MakeCamera(float aspect, float time);

struct GpuMesh {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ibo = 0;
    GLsizei count = 0;
    GLenum primitive = GL_TRIANGLES;
};

struct Program {
    GLuint id = 0;

    bool build(const char* vertexSource, const char* fragmentSource, const char* tag);
    void use() const { glUseProgram(id); }
};

class Scene {
public:
    Scene();
    ~Scene();

    bool Init();
    void Render(Aquarium& aquarium, float time, float night, const Camera& camera, int width, int height);

private:
    struct Plankton {
        Vec3 base;
        float phase;
        float size;
        float tint;
    };

    struct CritterInstance {
        Vec3 base;
        float yaw;
        float scale;
        float phase;
        int kind; // 0 = crab, 1 = shrimp, 2 = starfish
        float roam = 0.0f;  // route radius / amplitude in world units
        float rate = 1.0f;  // route cadence multiplier
        Vec3 tint = {1.0f, 1.0f, 1.0f};
    };

    struct Visitor {
        float start;
        float duration;
        float y;
        float z;
        float dir;
        float scale;
        float phase;
        float speed;
    };

    struct FishLocations {
        GLint model = -1;
        GLint normalMat = -1;
        GLint vp = -1;
        GLint camPos = -1;
        GLint time = -1;
        GLint phase = -1;
        GLint speed = -1;
        GLint wiggle = -1;
        GLint baseColor = -1;
        GLint bellyColor = -1;
        GLint accentColor = -1;
        GLint finColor = -1;
        GLint pattern = -1;
        GLint glow = -1;
        GLint night = -1;
        GLint lightDir = -1;
        GLint fogColor = -1;
        GLint ghost = -1;
        GLint ghostColor = -1;
        GLint ghostRim = -1;
        GLint ghostRimColor = -1;
    };

    void EnsureTargets(int width, int height);
    void ReleaseTargets();

    void BuildFloor(GpuMesh& mesh);
    void BuildRocks(GpuMesh& mesh);
    void BuildPlants(GpuMesh& mesh);
    void BuildForeground(GpuMesh& mesh);
    void BuildCorals(GpuMesh& mesh);
    void BuildAnemone(GpuMesh& mesh);
    void BuildFishMesh(GpuMesh& mesh);
    void BuildMantaMesh(GpuMesh& mesh);
    void BuildBubbleQuad(GpuMesh& mesh);
    void BuildShadowQuad(GpuMesh& mesh);
    void BuildParticles();
    void BuildCritters();

    Vec3 CrabPosition(const CritterInstance& critter, float time) const;
    Vec3 ShrimpPosition(const CritterInstance& critter, float time) const;
    void MantaPose(const Camera& camera, float time, Vec3& position, Vec3& forward,
                   float& bank) const;

    void DrawBackground(float time, float night, int width, int height);
    void DrawStaticDecor(const Aquarium& aquarium, const Camera& camera, float time, float night);
    void DrawAnemone(const Aquarium& aquarium, const Camera& camera, float time, float night);
    void DrawShadowBlobs(const Aquarium& aquarium, const Camera& camera, float time);
    void DrawShadowMap(const Aquarium& aquarium, float time);
    void DrawMantaShadow(const Camera& camera, float time);
    void DrawCritters(const Camera& camera, float time, float night);
    void DrawFish(const Aquarium& aquarium, const Camera& camera, float time, float night);
    void DrawManta(const Camera& camera, float time, float night);
    void UpdateVisitors(float time);
    void DrawVisitors(const Camera& camera, float time, float night);
    void DrawBubbles(const Camera& camera, float time, float night, int width, int height);
    void DrawForeground(const Camera& camera, float time, float night);
    void DrawParticles(Aquarium& aquarium, const Camera& camera, float time, float night, int height);
    void DrawSSAO(int width, int height, const Camera& camera);
    void DrawShafts(int width, int height, const Camera& camera, float time, float night);
    void DrawPost(int width, int height, float time, float night, const Camera& camera);

    Program bgProgram_;
    Program floorProgram_;
    Program rockProgram_;
    Program plantProgram_;
    Program foregroundProgram_;
    Program coralProgram_;
    Program anemoneProgram_;
    Program critterProgram_;
    Program fishProgram_;
    Program mantaProgram_;
    Program mantaShadowProgram_;
    Program bubbleProgram_;
    Program particleProgram_;
    Program shadowProgram_;
    Program shadowFishProgram_;
    Program shadowCritterProgram_;
    Program brightProgram_;
    Program blurProgram_;
    Program downsampleProgram_;
    Program compositeProgram_;
    Program ssaoProgram_;
    Program shaftProgram_;
    FishLocations fishLocs_;

    GpuMesh emptyVao_;
    GpuMesh floorMesh_;
    GpuMesh rockMesh_;
    GpuMesh plantMesh_;
    GpuMesh foregroundMesh_;
    GpuMesh coralMesh_;
    GpuMesh anemoneMesh_;
    GpuMesh crabMesh_;
    GpuMesh shrimpMesh_;
    GpuMesh starfishMesh_;
    GpuMesh fishMesh_;
    GpuMesh mantaMesh_;
    GpuMesh bubbleQuad_;
    GpuMesh shadowQuad_;

    GLuint particleVao_ = 0;
    GLuint particleVbo_ = 0;
    GLsizei particleCapacity_ = 0;

    GLuint sceneFbo_ = 0;
    GLuint sceneTexture_ = 0;
    // Sampled depth texture (not a renderbuffer) so the composite can rebuild
    // world positions for the height-fog pass.
    GLuint sceneDepth_ = 0;
    GLuint msaaFbo_ = 0;
    GLuint msaaColor_ = 0;
    GLuint msaaDepth_ = 0;
    int msaaSamples_ = 0;
    // Four-level bloom pyramid: half, quarter, eighth and sixteenth resolution.
    // Each level is blurred on its own texel grid, so the halo radius doubles per
    // step and the composite can mix tight sparkle with wide atmospheric haze.
    static constexpr int kBloomLevels = 4;
    GLuint bloomFbo_[kBloomLevels] = {};
    GLuint bloomTexture_[kBloomLevels] = {};
    GLuint bloomTempFbo_[kBloomLevels] = {};
    GLuint bloomTempTexture_[kBloomLevels] = {};
    int bloomWidth_[kBloomLevels] = {};
    int bloomHeight_[kBloomLevels] = {};
    // Screen-space ambient occlusion, rendered at half resolution and
    // upsampled with a depth-weighted 4-tap filter in the composite.
    GLuint aoFbo_ = 0;
    GLuint aoTexture_ = 0;
    int aoWidth_ = 0;
    int aoHeight_ = 0;
    // Quarter-res light shafts. The beam field is evaluated in world space, so
    // a coarse grid is enough; the composite upsamples it with a 4-tap blur.
    GLuint shaftFbo_ = 0;
    GLuint shaftTexture_ = 0;
    int shaftWidth_ = 0;
    int shaftHeight_ = 0;
    // AO is refreshed on alternate frames, so the texture is reused as-is on
    // the frames in between.
    bool aoValid_ = false;
    unsigned int aoTick_ = 0;
    int targetWidth_ = 0;
    int targetHeight_ = 0;

    // Fixed-size directional shadow map. It is independent of the window size,
    // so it is created once in Init rather than in EnsureTargets.
    static constexpr int kShadowSize = 1536;
    GLuint shadowFbo_ = 0;
    GLuint shadowTexture_ = 0;
    Mat4 shadowViewProj_;

    std::vector<Plankton> plankton_;
    std::vector<Plankton> snow_;
    std::vector<float> particleScratch_;
    std::vector<CritterInstance> critters_;
    std::vector<Visitor> visitors_;
    Rng visitorRng_{0x77f00d21u};
    float nextVisitorTime_ = 7.0f;
    bool ready_ = false;
};

} // namespace aq
