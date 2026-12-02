#include "boids.h"

#include <algorithm>
#include <cmath>

#include <hilog/log.h>

namespace aq {

namespace {

const Species kSpecies[SPECIES_COUNT] = {
    // count length heightMul maxSpeed maxForce perception sepRadius wSep wAli wCoh vertPull minY maxY pattern
    //                                  base                          belly                       accent                        fin
    {26, 0.55f, 1.0f, 2.30f, 6.0f, 1.90f, 0.42f, 1.55f, 1.20f, 0.72f, 0.25f, -1.20f, 3.15f, PATTERN_NEON,
     {0.10f, 0.52f, 0.95f}, {0.86f, 0.93f, 0.98f}, {0.10f, 0.92f, 1.00f}, {0.40f, 0.70f, 0.86f}, 0.65f},
    {8, 0.50f, 1.0f, 1.85f, 5.0f, 1.35f, 0.40f, 1.60f, 0.60f, 0.30f, 0.20f, -1.40f, 2.90f, PATTERN_GUPPY,
     {0.80f, 0.50f, 0.90f}, {1.00f, 0.94f, 0.98f}, {1.00f, 0.48f, 0.22f}, {1.00f, 0.68f, 0.45f}, 0.18f},
    {3, 1.05f, 1.0f, 1.30f, 3.2f, 2.40f, 0.90f, 2.20f, 0.40f, 0.25f, 0.35f, -2.20f, 1.70f, PATTERN_GRADIENT,
     {1.00f, 0.42f, 0.05f}, {1.00f, 0.80f, 0.45f}, {1.00f, 0.22f, 0.00f}, {1.00f, 0.60f, 0.15f}, 0.00f},
    {2, 1.20f, 1.24f, 1.10f, 2.8f, 2.30f, 0.85f, 2.10f, 0.30f, 0.30f, 0.30f, -2.40f, 2.10f, PATTERN_STRIPES,
     {0.78f, 0.82f, 0.80f}, {0.96f, 0.97f, 0.93f}, {0.10f, 0.10f, 0.12f}, {0.74f, 0.78f, 0.76f}, 0.00f},
    {3, 0.55f, 1.0f, 0.95f, 3.0f, 1.20f, 0.50f, 2.00f, 0.40f, 0.40f, 1.60f, -3.18f, -2.45f, PATTERN_SPOTS,
     {0.60f, 0.53f, 0.40f}, {0.86f, 0.81f, 0.66f}, {0.14f, 0.12f, 0.09f}, {0.70f, 0.65f, 0.52f}, 0.00f},
    // Clownfish: small, slow, high-bodied; they stay tucked inside the coral head.
    {3, 0.84f, 1.22f, 0.82f, 3.4f, 1.15f, 0.52f, 1.90f, 0.85f, 0.55f, 1.60f, -3.05f, -1.98f, PATTERN_CLOWN,
     {1.00f, 0.42f, 0.06f}, {1.00f, 0.78f, 0.58f}, {1.00f, 0.98f, 0.94f}, {1.00f, 0.55f, 0.14f}, 0.05f},
};

constexpr float kMeshLength = 1.48f; // local z extent of the shared fish mesh

// Clownfish live inside the anemone on the left side of the sand.
// Keep in sync with Scene::BuildCorals/BuildPlants.
const Vec3 kClownHome = {-2.95f, -2.64f, 0.90f};
constexpr float kClownHomeRadius = 0.62f;

float randomSign(Rng& rng) {
    return rng.next() < 0.5f ? -1.0f : 1.0f;
}

} // namespace

const Species& GetSpecies(int id) {
    if (id < 0) {
        id = 0;
    }
    if (id >= SPECIES_COUNT) {
        id = SPECIES_COUNT - 1;
    }
    return kSpecies[id];
}

Vec3 hsvToRgb(float h, float s, float v) {
    h = h - std::floor(h);
    float r = clampf(std::fabs(h * 6.0f - 3.0f) - 1.0f, 0.0f, 1.0f);
    float g = clampf(2.0f - std::fabs(h * 6.0f - 2.0f), 0.0f, 1.0f);
    float b = clampf(2.0f - std::fabs(h * 6.0f - 4.0f), 0.0f, 1.0f);
    Vec3 rgb(r, g, b);
    Vec3 gray(rgb.x, rgb.x, rgb.x);
    return lerp(gray, rgb, s) * v;
}

Aquarium::Aquarium() {
    obstacles_ = {
        {{-1.35f, -3.45f, -1.90f}, 0.80f},
        {{2.15f, -3.50f, -2.70f}, 0.60f},
        {{-4.60f, -3.45f, -3.20f}, 1.15f},
        {{4.80f, -3.50f, -1.20f}, 0.80f},
        {{0.30f, -3.50f, -4.20f}, 0.50f},
        {{1.45f, -3.45f, -3.30f}, 0.55f},
    };

    Resize(0.55f, 11.2f, radians(46.0f));

    for (int s = 0; s < SPECIES_COUNT; ++s) {
        SpawnFish(s, kSpecies[s].count);
    }
}

void Aquarium::Resize(float aspect, float cameraZ, float fovRadians) {
    float halfHeightAtZero = std::tan(fovRadians * 0.5f) * cameraZ;
    float halfWidth = halfHeightAtZero * std::max(aspect, 0.2f);
    xBound_ = clampf(halfWidth * 0.92f, 2.15f, 7.60f);
    bounds_.min.x = -xBound_;
    bounds_.max.x = xBound_;

    for (Fish& fish : fishes_) {
        fish.pos.x = clampf(fish.pos.x, bounds_.min.x + 0.25f, bounds_.max.x - 0.25f);
    }
}

void Aquarium::SpawnFish(int speciesId, int count) {
    const Species& sp = kSpecies[speciesId];

    Vec3 clusterCenters[3];
    int clusters = 1;
    if (speciesId == SPECIES_NEON) {
        clusters = 3;
        for (int c = 0; c < clusters; ++c) {
            clusterCenters[c] = {
                rng_.range(-xBound_ * 0.65f, xBound_ * 0.65f),
                rng_.range(-0.2f, 2.1f),
                rng_.range(-2.6f, 1.0f)};
        }
    } else {
        clusterCenters[0] = {0.0f, (sp.minY + sp.maxY) * 0.5f, -0.4f};
    }

    for (int i = 0; i < count; ++i) {
        Fish fish;
        fish.species = speciesId;
        fish.meshScale = sp.length / kMeshLength;
        fish.heightMul = sp.heightMul;

        if (speciesId == SPECIES_NEON) {
            const Vec3& c = clusterCenters[i % clusters];
            fish.pos = {
                clampf(c.x + rng_.range(-1.2f, 1.2f), bounds_.min.x + 0.4f, bounds_.max.x - 0.4f),
                clampf(c.y + rng_.range(-0.9f, 0.9f), sp.minY, sp.maxY),
                clampf(c.z + rng_.range(-1.0f, 1.0f), bounds_.min.z + 0.4f, bounds_.max.z - 0.4f)};
        } else if (speciesId == SPECIES_CORY) {
            fish.pos = {
                rng_.range(bounds_.min.x + 0.6f, bounds_.max.x - 0.6f),
                rng_.range(-3.05f, -2.65f),
                rng_.range(-2.8f, 0.6f)};
        } else if (speciesId == SPECIES_CLOWNFISH) {
            fish.pos = {
                clampf(kClownHome.x + rng_.range(-0.7f, 0.7f), bounds_.min.x + 0.5f, bounds_.max.x - 0.5f),
                rng_.range(-2.80f, -2.30f),
                clampf(kClownHome.z + rng_.range(-0.5f, 0.5f), bounds_.min.z + 0.5f, bounds_.max.z - 0.5f)};
        } else {
            fish.pos = {
                rng_.range(bounds_.min.x + 0.6f, bounds_.max.x - 0.6f),
                rng_.range(sp.minY + 0.3f, sp.maxY - 0.3f),
                rng_.range(bounds_.min.z + 0.5f, bounds_.max.z - 0.5f)};
        }

        float dir = rng_.range(0.0f, 2.0f * PI);
        float upward = rng_.range(-0.10f, 0.10f);
        fish.vel = {std::cos(dir), upward, std::sin(dir) * 0.75f};
        fish.vel = normalize(fish.vel) * (sp.maxSpeed * rng_.range(0.45f, 0.8f));
        fish.forward = normalize(fish.vel);
        fish.phase = rng_.range(0.0f, 2.0f * PI);
        fish.seed = rng_.range(0.0f, 100.0f);
        fish.bank = 0.0f;
        fish.speed01 = 0.4f;

        fish.colorBase = sp.baseColor;
        fish.colorBelly = sp.bellyColor;
        fish.colorAccent = sp.accentColor;
        fish.colorFin = sp.finColor;
        fish.glow = sp.glow * rng_.range(0.75f, 1.15f);

        if (speciesId == SPECIES_GUPPY) {
            float hue = rng_.range(0.0f, 1.0f);
            fish.colorBase = hsvToRgb(hue, 0.62f, 0.92f);
            fish.colorAccent = hsvToRgb(hue + 0.42f, 0.82f, 1.0f);
            fish.colorFin = hsvToRgb(hue + 0.08f, 0.45f, 1.0f);
            fish.colorBelly = lerp(fish.colorBase, Vec3(1.0f, 1.0f, 1.0f), 0.55f);
        } else if (speciesId == SPECIES_NEON) {
            float shade = rng_.range(0.92f, 1.08f);
            fish.colorBase = fish.colorBase * shade;
        }

        fishes_.push_back(fish);
    }
}

void Aquarium::Update(float dt, float time) {
    time_ = time;
    if (dt <= 0.0f) {
        return;
    }
    dt = std::min(dt, 0.05f);

    for (Pellet& pellet : pellets_) {
        if (!pellet.alive) {
            continue;
        }
        pellet.age += dt;
        pellet.pos.y -= 0.34f * dt;
        pellet.pos.x += std::sin(time * 1.4f + pellet.phase) * 0.10f * dt;
        pellet.pos.z += std::cos(time * 1.1f + pellet.phase * 1.3f) * 0.06f * dt;
        if (pellet.pos.y < floorY_ + 0.03f) {
            pellet.pos.y = floorY_ + 0.03f;
        }
        if (pellet.age > pellet.life) {
            pellet.alive = false;
        }
    }

    int steps = static_cast<int>(std::ceil(dt / 0.02f));
    steps = std::max(1, std::min(steps, 3));
    float stepDt = dt / static_cast<float>(steps);

    UpdateSchoolSplit(time);

    for (int s = 0; s < steps; ++s) {
        Step(stepDt, time + static_cast<float>(s) * stepDt);
    }
}

void Aquarium::UpdateSchoolSplit(float time) {
    constexpr float kRampIn = 3.0f;
    constexpr float kHold = 7.0f;
    constexpr float kRampOut = 4.2f;
    constexpr float kDuration = kRampIn + kHold + kRampOut;

    // Live centroid of the neon school: the lobe targets travel with the school
    // so the split never pins the fish against the glass.
    Vec3 center(0.0f, 0.0f, 0.0f);
    Vec3 groupSum[2] = {Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 0.0f)};
    Vec3 groupVelSum[2] = {Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 0.0f)};
    int groupCount[2] = {0, 0};
    int neonCount = 0;
    for (const Fish& fish : fishes_) {
        if (fish.species == SPECIES_NEON) {
            center += fish.pos;
            ++neonCount;
            int g = fish.group == 0 ? 0 : 1;
            groupSum[g] += fish.pos;
            groupVelSum[g] += fish.vel;
            ++groupCount[g];
        }
    }
    if (neonCount == 0) {
        splitStrength_ = 0.0f;
        return;
    }
    splitCenter_ = center / static_cast<float>(neonCount);
    for (int g = 0; g < 2; ++g) {
        splitGroup_[g] = groupCount[g] > 0
                             ? groupSum[g] / static_cast<float>(groupCount[g])
                             : splitCenter_;
        splitGroupVel_[g] = groupCount[g] > 0
                                ? groupVelSum[g] / static_cast<float>(groupCount[g])
                                : Vec3(0.0f, 0.0f, 0.0f);
    }

    float elapsed = time - splitStart_;
    if (elapsed >= kDuration) {
        splitStrength_ = 0.0f;
        if (time < splitNext_) {
            return;
        }
        // Do not peel the school apart while it is crowded around food.
        if (!pellets_.empty()) {
            splitNext_ = time + 3.0f;
            return;
        }

        splitStart_ = time;
        splitNext_ = time + kDuration + rng_.range(9.0f, 18.0f);
        elapsed = 0.0f;

        // Halve the school by x position so the lobes come out balanced no
        // matter how the school happens to be bunched at that moment.
        std::vector<int> order;
        order.reserve(static_cast<size_t>(neonCount));
        for (int i = 0; i < static_cast<int>(fishes_.size()); ++i) {
            if (fishes_[i].species == SPECIES_NEON) {
                order.push_back(i);
            }
        }
        std::sort(order.begin(), order.end(), [this](int a, int b) {
            return fishes_[a].pos.x < fishes_[b].pos.x;
        });
        int half = static_cast<int>(order.size() / 2);
        for (int k = 0; k < static_cast<int>(order.size()); ++k) {
            fishes_[order[k]].group = k < half ? 0 : 1;
        }
    }

    if (elapsed < kRampIn) {
        float u = clampf(elapsed / kRampIn, 0.0f, 1.0f);
        splitStrength_ = u * u * (3.0f - 2.0f * u);
    } else if (elapsed < kRampIn + kHold) {
        splitStrength_ = 1.0f;
    } else {
        float u = clampf((elapsed - kRampIn - kHold) / kRampOut, 0.0f, 1.0f);
        splitStrength_ = 1.0f - u * u * (3.0f - 2.0f * u);
    }

    // The two lobes are driven like a damped spring around the target gap, so
    // the split opens decisively but never runs away with the school.
    Vec3 delta = splitGroup_[1] - splitGroup_[0];
    delta.y *= 0.25f;
    float gap = length(delta);
    Vec3 dir = gap > 1e-3f ? delta * (1.0f / gap) : Vec3(1.0f, 0.0f, 0.0f);
    Vec3 relVel = splitGroupVel_[1] - splitGroupVel_[0];
    float open = (gap - 3.15f) * 2.4f - dot(relVel, dir) * 1.5f;
    open = clampf(open, -4.5f, 6.0f) * splitStrength_;

    splitForce_[0] = dir * open + Vec3(0.0f, 0.16f * splitStrength_, 0.0f);
    splitForce_[1] = dir * (-open) + Vec3(0.0f, -0.13f * splitStrength_, 0.0f);
}

void Aquarium::Step(float dt, float time) {
    // Age transient effects.
    for (Fish& fish : fishes_) {
        fish.eatFlash = std::max(0.0f, fish.eatFlash - dt * 2.5f);
    }

    for (Fish& fish : fishes_) {
        const Species& sp = kSpecies[fish.species];
        const float perception = sp.perception;
        const float perception2 = perception * perception;
        const float sepRadius = sp.separationRadius + fish.meshScale * 0.35f;
        const float sepRadius2 = sepRadius * sepRadius;

        Vec3 separation(0.0f, 0.0f, 0.0f);
        Vec3 alignSum(0.0f, 0.0f, 0.0f);
        Vec3 cohesionSum(0.0f, 0.0f, 0.0f);
        int neighborCount = 0;
        const bool splitActive = splitStrength_ > 0.02f && fish.species == SPECIES_NEON;

        for (const Fish& other : fishes_) {
            if (&other == &fish) {
                continue;
            }
            Vec3 offset = fish.pos - other.pos;
            float dist2 = length2(offset);
            if (dist2 > perception2 || dist2 < 1e-6f) {
                continue;
            }
            // Separation still applies across the gap, but during a split the
            // lobes ignore each other for alignment and cohesion, so each one
            // keeps its own shape instead of tugging back together.
            bool crossGroup = splitActive && other.species == SPECIES_NEON &&
                              other.group != fish.group;
            if (!crossGroup) {
                ++neighborCount;
                alignSum += other.vel;
                cohesionSum += other.pos;
            }
            if (dist2 < sepRadius2) {
                float dist = std::sqrt(dist2);
                separation += offset / (dist2 * std::max(dist, 0.05f));
            }
        }

        Vec3 accel(0.0f, 0.0f, 0.0f);

        if (neighborCount > 0) {
            Vec3 avgVel = alignSum / static_cast<float>(neighborCount);
            Vec3 avgPos = cohesionSum / static_cast<float>(neighborCount);

            if (length2(avgVel) > 1e-6f) {
                Vec3 desired = normalize(avgVel) * sp.maxSpeed;
                accel += (desired - fish.vel) * sp.wAlignment;
            }
            Vec3 toCenter = avgPos - fish.pos;
            if (length2(toCenter) > 1e-6f) {
                Vec3 desired = normalize(toCenter) * sp.maxSpeed;
                accel += (desired - fish.vel) * sp.wCohesion;
            }
        }

        if (length2(separation) > 1e-8f) {
            Vec3 desired = normalize(separation) * sp.maxSpeed;
            accel += (desired - fish.vel) * sp.wSeparation * 1.8f;
        }

        // Feeding: the closest pellet wins the fish's attention.
        const Pellet* target = nullptr;
        float targetDist2 = 1e9f;
        for (const Pellet& pellet : pellets_) {
            if (!pellet.alive) {
                continue;
            }
            float d2 = length2(pellet.pos - fish.pos);
            if (d2 < targetDist2) {
                targetDist2 = d2;
                target = &pellet;
            }
        }
        if (target != nullptr && targetDist2 < 49.0f) {
            float dist = std::sqrt(targetDist2);
            Vec3 toFood = target->pos - fish.pos;
            Vec3 desired = normalize(toFood) * sp.maxSpeed * 1.35f;
            float urgency = clampf(1.7f - dist * 0.14f, 0.25f, 1.5f);
            accel += (desired - fish.vel) * (2.6f * urgency);
        }

        // Soft tank bounds.
        const float margin = 0.75f;
        if (fish.pos.x < bounds_.min.x + margin) {
            accel.x += (bounds_.min.x + margin - fish.pos.x) * 11.0f;
        }
        if (fish.pos.x > bounds_.max.x - margin) {
            accel.x += (bounds_.max.x - margin - fish.pos.x) * 11.0f;
        }
        if (fish.pos.z < bounds_.min.z + margin) {
            accel.z += (bounds_.min.z + margin - fish.pos.z) * 9.0f;
        }
        if (fish.pos.z > bounds_.max.z - margin) {
            accel.z += (bounds_.max.z - margin - fish.pos.z) * 9.0f;
        }

        float bandLow = std::max(sp.minY, bounds_.min.y + 0.3f);
        float bandHigh = std::min(sp.maxY, bounds_.max.y - 0.3f);
        float bandMid = (bandLow + bandHigh) * 0.5f;
        accel.y += (bandMid - fish.pos.y) * sp.verticalPull;
        if (fish.pos.y < bandLow + 0.25f) {
            accel.y += (bandLow + 0.25f - fish.pos.y) * 12.0f;
        }
        if (fish.pos.y > bandHigh - 0.25f) {
            accel.y += (bandHigh - 0.25f - fish.pos.y) * 12.0f;
        }

        for (const Obstacle& obstacle : obstacles_) {
            Vec3 offset = fish.pos - obstacle.center;
            float dist = length(offset);
            float limit = obstacle.radius + 0.35f;
            if (dist < limit && dist > 1e-4f) {
                accel += normalize(offset) * (limit - dist) * 14.0f;
            }
        }

        // Clownfish never stray far from their host coral: each one keeps a
        // seeded sub-home around the crown so the trio spreads through the
        // tentacles instead of stacking on a single point, and a tangential
        // drift makes them circle the anemone instead of hovering in place.
        if (fish.species == SPECIES_CLOWNFISH) {
            Vec3 home = kClownHome + Vec3(std::cos(fish.seed * 1.7f) * 0.38f,
                                          -0.05f + std::sin(fish.seed * 2.3f) * 0.12f,
                                          std::sin(fish.seed * 1.7f) * 0.32f);
            Vec3 toHome = home - fish.pos;
            float dist = length(toHome);
            if (dist > 1e-4f) {
                float pull = smoothstepf(kClownHomeRadius, kClownHomeRadius + 1.4f, dist);
                Vec3 desired = normalize(toHome) * (sp.maxSpeed * 1.05f);
                accel += (desired - fish.vel) * (3.4f * pull);
            }

            float ang = time * 0.62f + fish.seed;
            Vec3 orbit(std::cos(ang), 0.0f, std::sin(ang));
            Vec3 orbitDesired = normalize(orbit) * (sp.maxSpeed * 0.95f);
            accel += (orbitDesired - fish.vel) * 1.35f;
        }

        // School split: the lobes are pulled apart by a group-level force, so
        // the whole lobe travels together instead of each fish hunting an
        // individual offset.
        if (splitActive) {
            accel += splitForce_[fish.group == 0 ? 0 : 1];
        }

        accel += WanderForce(fish, time) * 0.55f;

        float forceLen = length(accel);
        float maxAccel = sp.maxForce * 4.0f;
        if (forceLen > maxAccel) {
            accel = accel * (maxAccel / forceLen);
        }

        fish.vel += accel * dt;
        float speed = length(fish.vel);
        float minSpeed = sp.maxSpeed * 0.32f;
        if (speed > sp.maxSpeed) {
            fish.vel = fish.vel * (sp.maxSpeed / speed);
            speed = sp.maxSpeed;
        } else if (speed < minSpeed) {
            if (speed > 1e-4f) {
                fish.vel = fish.vel * (minSpeed / speed);
            } else {
                fish.vel = fish.forward * minSpeed;
            }
            speed = minSpeed;
        }
        fish.pos += fish.vel * dt;

        // Keep the body inside the glass.
        fish.pos.x = clampf(fish.pos.x, bounds_.min.x + 0.15f, bounds_.max.x - 0.15f);
        fish.pos.y = clampf(fish.pos.y, bounds_.min.y + 0.10f, bounds_.max.y - 0.10f);
        fish.pos.z = clampf(fish.pos.z, bounds_.min.z + 0.15f, bounds_.max.z - 0.15f);

        Vec3 newForward = normalize(fish.vel);
        if (length2(newForward) > 0.5f) {
            float turn = dot(cross(fish.forward, newForward), Vec3(0.0f, 1.0f, 0.0f));
            float bankTarget = clampf(turn * 9.0f, -0.75f, 0.75f);
            float blend = 1.0f - std::exp(-dt * 7.0f);
            fish.bank = lerpf(fish.bank, bankTarget, blend);
            fish.forward = newForward;
        }
        fish.speed01 = clampf(speed / sp.maxSpeed, 0.0f, 1.0f);

        // Eat pellets that touch the mouth.
        for (Pellet& pellet : pellets_) {
            if (!pellet.alive) {
                continue;
            }
            float eatRadius = 0.16f + sp.length * 0.22f;
            if (length2(pellet.pos - fish.pos) < eatRadius * eatRadius) {
                pellet.alive = false;
                fish.eatFlash = 1.0f;
                fish.vel += normalize(fish.forward) * 0.15f;
            }
        }
    }

    // Compact dead pellets so the renderer never draws stale food.
    pellets_.erase(std::remove_if(pellets_.begin(), pellets_.end(),
                                  [](const Pellet& p) { return !p.alive; }),
                   pellets_.end());
}

Vec3 Aquarium::WanderForce(const Fish& fish, float time) const {
    float t = time * 0.55f + fish.seed;
    return {std::sin(t * 1.31f + 1.7f),
            std::sin(t * 0.87f + fish.seed * 0.3f) * 0.35f,
            std::cos(t * 1.07f + 0.4f)};
}

void Aquarium::FeedAt(float worldX, float worldZ, int pelletCount) {
    for (int i = 0; i < pelletCount; ++i) {
        float x = worldX + rng_.range(-0.55f, 0.55f);
        float z = worldZ + rng_.range(-0.45f, 0.45f);
        SpawnPellet(x, z);
    }
}

void Aquarium::FeedRandom() {
    float x = rng_.range(-xBound_ * 0.65f, xBound_ * 0.65f);
    float z = rng_.range(-1.4f, 1.8f);
    FeedAt(x, z, 14);
}

void Aquarium::SpawnPellet(float x, float z) {
    if (pellets_.size() >= 90) {
        return;
    }
    Pellet pellet;
    pellet.pos = {
        clampf(x, bounds_.min.x + 0.4f, bounds_.max.x - 0.4f),
        rng_.range(2.35f, 2.90f),
        clampf(z, bounds_.min.z + 0.4f, bounds_.max.z - 0.4f)};
    pellet.phase = rng_.range(0.0f, 2.0f * PI);
    pellet.age = 0.0f;
    pellet.life = rng_.range(22.0f, 30.0f);
    pellet.alive = true;
    pellets_.push_back(pellet);
}

} // namespace aq
