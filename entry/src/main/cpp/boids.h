#pragma once

#include <vector>

#include "math_types.h"
#include "random_util.h"

namespace aq {

enum SpeciesId {
    SPECIES_NEON = 0,
    SPECIES_GUPPY,
    SPECIES_GOLDFISH,
    SPECIES_ANGELFISH,
    SPECIES_CORY,
    SPECIES_CLOWNFISH,
    SPECIES_COUNT
};

enum FishPattern {
    PATTERN_NEON = 0,
    PATTERN_STRIPES,
    PATTERN_SPOTS,
    PATTERN_GRADIENT,
    PATTERN_GUPPY,
    PATTERN_CLOWN
};

struct Species {
    int count;
    float length;
    float heightMul;
    float maxSpeed;
    float maxForce;
    float perception;
    float separationRadius;
    float wSeparation;
    float wAlignment;
    float wCohesion;
    float verticalPull;
    float minY;
    float maxY;
    int pattern;
    Vec3 baseColor;
    Vec3 bellyColor;
    Vec3 accentColor;
    Vec3 finColor;
    float glow;
};

const Species& GetSpecies(int id);

struct Fish {
    Vec3 pos;
    Vec3 vel;
    Vec3 forward = {0.0f, 0.0f, 1.0f};
    Vec3 colorBase;
    Vec3 colorBelly;
    Vec3 colorAccent;
    Vec3 colorFin;
    int species = SPECIES_NEON;
    float meshScale = 0.4f;   // overall length scale applied to the shared mesh
    float heightMul = 1.0f;
    float phase = 0.0f;
    float speed01 = 0.4f;
    float bank = 0.0f;
    float glow = 0.0f;
    float seed = 0.0f;
    float eatFlash = 0.0f;
    int group = 0;            // 0/1 lobe, used by the periodic school split
};

struct Pellet {
    Vec3 pos;
    float phase = 0.0f;
    float age = 0.0f;
    float life = 26.0f;
    bool alive = true;
};

struct Obstacle {
    Vec3 center;
    float radius;
};

struct TankBounds {
    Vec3 min = {-6.0f, -3.25f, -3.4f};
    Vec3 max = {6.0f, 3.6f, 2.7f};
};

class Aquarium {
public:
    Aquarium();

    void Resize(float aspect, float cameraZ, float fovRadians);
    void Update(float dt, float time);
    void FeedAt(float worldX, float worldZ, int pelletCount = 12);
    void FeedRandom();

    const std::vector<Fish>& Fishes() const { return fishes_; }
    const std::vector<Pellet>& Pellets() const { return pellets_; }
    const TankBounds& Bounds() const { return bounds_; }
    float XBound() const { return xBound_; }
    float FloorY() const { return floorY_; }
    int FishCount() const { return static_cast<int>(fishes_.size()); }
    const std::vector<Obstacle>& Obstacles() const { return obstacles_; }

private:
    void SpawnFish(int species, int count);
    void Step(float dt, float time);
    void UpdateSchoolSplit(float time);
    void SpawnPellet(float x, float z);
    Vec3 WanderForce(const Fish& fish, float time) const;

    std::vector<Fish> fishes_;
    std::vector<Pellet> pellets_;
    std::vector<Obstacle> obstacles_;
    TankBounds bounds_;
    Rng rng_{0x51a7f00du};
    float xBound_ = 6.0f;
    float floorY_ = -3.6f;
    float time_ = 0.0f;

    // Neon-school split: the school peels into two lobes for a while, then folds
    // back together. Timed so the whole cycle repeats every ~30 s.
    float splitStart_ = -1000.0f;
    float splitNext_ = 9.0f;
    float splitStrength_ = 0.0f;
    Vec3 splitCenter_ = {0.0f, 0.0f, 0.0f};
    Vec3 splitGroup_[2] = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    Vec3 splitGroupVel_[2] = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    Vec3 splitForce_[2] = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
};

Vec3 hsvToRgb(float h, float s, float v);

} // namespace aq
