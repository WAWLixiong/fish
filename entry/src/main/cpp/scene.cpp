#include "scene.h"

#include <hilog/log.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "random_util.h"
#include "shaders.h"

namespace aq {

const float kCameraZ = 11.4f;

// Where the giant ray's silhouette lands on the sand. The orbit is high and far
// back; a literal projection would sit behind the reef, so the shadow is parked
// on the open sand in front of it.
constexpr float kMantaShadowZ = 0.55f;

namespace {

constexpr uint32_t kLogDomain = 0x0001;
constexpr const char* kLogTag = "Aquarium";

GLuint CompileShader(GLenum type, const char* source, const char* tag) {
    GLuint shader = glCreateShader(type);
    if (shader == 0) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "glCreateShader failed for %{public}s", tag);
        return 0;
    }
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint compiled = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_FALSE) {
        GLint logLength = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLength);
        std::string log(static_cast<size_t>(std::max(logLength, 1)), '\0');
        glGetShaderInfoLog(shader, logLength, nullptr, log.data());
        OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                     "Shader compile failed [%{public}s]: %{public}s", tag, log.c_str());
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GpuMesh UploadMesh(const std::vector<float>& data, const std::vector<int>& attributeSizes,
                   const std::vector<uint32_t>& indices, GLenum primitive = GL_TRIANGLES) {
    GpuMesh mesh;
    if (data.empty()) {
        return mesh;
    }

    glGenVertexArrays(1, &mesh.vao);
    glGenBuffers(1, &mesh.vbo);
    glBindVertexArray(mesh.vao);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size() * sizeof(float)),
                 data.data(), GL_STATIC_DRAW);

    GLsizei strideFloats = 0;
    for (int size : attributeSizes) {
        strideFloats += size;
    }
    GLsizei strideBytes = strideFloats * static_cast<GLsizei>(sizeof(float));
    size_t offset = 0;
    for (size_t i = 0; i < attributeSizes.size(); ++i) {
        glEnableVertexAttribArray(static_cast<GLuint>(i));
        glVertexAttribPointer(static_cast<GLuint>(i), attributeSizes[i], GL_FLOAT, GL_FALSE,
                              strideBytes, reinterpret_cast<const void*>(offset));
        offset += static_cast<size_t>(attributeSizes[i]) * sizeof(float);
    }

    mesh.primitive = primitive;
    if (!indices.empty()) {
        glGenBuffers(1, &mesh.ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(indices.size() * sizeof(uint32_t)),
                     indices.data(), GL_STATIC_DRAW);
        mesh.count = static_cast<GLsizei>(indices.size());
    } else {
        mesh.count = static_cast<GLsizei>(data.size() / static_cast<size_t>(strideFloats));
    }

    glBindVertexArray(0);
    return mesh;
}

void DrawMesh(const GpuMesh& mesh) {
    if (mesh.vao == 0 || mesh.count == 0) {
        return;
    }
    glBindVertexArray(mesh.vao);
    if (mesh.ibo != 0) {
        glDrawElements(mesh.primitive, mesh.count, GL_UNSIGNED_INT, nullptr);
    } else {
        glDrawArrays(mesh.primitive, 0, mesh.count);
    }
}

void U1f(const Program& program, const char* name, float value) {
    glUniform1f(glGetUniformLocation(program.id, name), value);
}

void U2f(const Program& program, const char* name, float x, float y) {
    glUniform2f(glGetUniformLocation(program.id, name), x, y);
}

void U3f(const Program& program, const char* name, const Vec3& value) {
    glUniform3f(glGetUniformLocation(program.id, name), value.x, value.y, value.z);
}

void U4f(const Program& program, const char* name, float x, float y, float z, float w) {
    glUniform4f(glGetUniformLocation(program.id, name), x, y, z, w);
}

void UMat4(const Program& program, const char* name, const Mat4& matrix) {
    glUniformMatrix4fv(glGetUniformLocation(program.id, name), 1, GL_FALSE, matrix.m);
}

void UMat3(const Program& program, const char* name, const Mat3& matrix) {
    glUniformMatrix3fv(glGetUniformLocation(program.id, name), 1, GL_FALSE, matrix.m);
}

Vec3 FogColor(float night) {
    return lerp(Vec3(0.030f, 0.232f, 0.298f), Vec3(0.006f, 0.038f, 0.075f), night);
}

Vec3 LightDirection() {
    return normalize(Vec3(-0.45f, 0.95f, 0.35f));
}

struct Tri {
    Vec3 a;
    Vec3 b;
    Vec3 c;
};

void SubdivideOnce(const std::vector<Tri>& input, std::vector<Tri>& output) {
    output.clear();
    output.reserve(input.size() * 4);
    for (const Tri& t : input) {
        Vec3 ab = normalize((t.a + t.b) * 0.5f);
        Vec3 bc = normalize((t.b + t.c) * 0.5f);
        Vec3 ca = normalize((t.c + t.a) * 0.5f);
        output.push_back({t.a, ab, ca});
        output.push_back({t.b, bc, ab});
        output.push_back({t.c, ca, bc});
        output.push_back({ab, bc, ca});
    }
}

float FishProfile(float t) {
    static const float keys[7][2] = {
        {0.00f, 0.030f},
        {0.15f, 0.095f},
        {0.35f, 0.160f},
        {0.55f, 0.188f},
        {0.75f, 0.148f},
        {0.90f, 0.086f},
        {1.00f, 0.020f},
    };
    for (int i = 0; i < 6; ++i) {
        if (t <= keys[i + 1][0]) {
            float span = keys[i + 1][0] - keys[i][0];
            float u = span > 1e-5f ? (t - keys[i][0]) / span : 0.0f;
            u = clampf(u, 0.0f, 1.0f);
            u = u * u * (3.0f - 2.0f * u);
            return lerpf(keys[i][1], keys[i + 1][1], u);
        }
    }
    return keys[6][1];
}

void AddBlade(std::vector<float>& data, std::vector<uint32_t>& indices, const Vec3& base,
              float height, float width, float leanX, float leanZ, float facing,
              const Vec3& tint, float phase, float sway, Rng& rng) {
    const int segments = 12;
    const uint32_t startVertex = static_cast<uint32_t>(data.size() / 13);
    const float bendSign = rng.range(-1.0f, 1.0f);

    for (int s = 0; s <= segments; ++s) {
        float t = static_cast<float>(s) / static_cast<float>(segments);
        float ease = t * t;
        Vec3 center = base;
        center.x += leanX * ease * height + std::sin(t * 2.2f + phase) * width * 2.2f * t * bendSign;
        center.y += t * height;
        center.z += leanZ * ease * height + std::cos(t * 1.9f + phase) * width * 1.5f * t;

        float taper = std::pow(1.0f - t, 0.62f) * (0.72f + 0.4f * std::sin(t * PI));
        float w = width * taper;

        float twist = facing + t * rng.range(-0.35f, 0.35f);
        Vec3 side(std::cos(twist), 0.0f, std::sin(twist));

        Vec3 tangent = normalize(Vec3(2.0f * leanX * t * height + std::cos(t * 2.2f + phase) * width * 2.2f * bendSign,
                                      height,
                                      2.0f * leanZ * t * height - std::sin(t * 1.9f + phase) * width * 1.5f));
        Vec3 normal = normalize(cross(side, tangent));
        if (length2(normal) < 1e-4f) {
            normal = Vec3(0.0f, 0.0f, 1.0f);
        }

        for (int edge = 0; edge < 2; ++edge) {
            Vec3 p = center + side * (edge == 0 ? -w : w);
            data.push_back(p.x);
            data.push_back(p.y);
            data.push_back(p.z);
            data.push_back(normal.x);
            data.push_back(normal.y);
            data.push_back(normal.z);
            data.push_back(edge == 0 ? 0.0f : 1.0f);
            data.push_back(t);
            data.push_back(tint.x);
            data.push_back(tint.y);
            data.push_back(tint.z);
            data.push_back(phase);
            data.push_back(sway);
        }
    }

    for (int s = 0; s < segments; ++s) {
        uint32_t a = startVertex + static_cast<uint32_t>(s * 2);
        uint32_t b = a + 1;
        uint32_t c = a + 2;
        uint32_t d = a + 3;
        indices.push_back(a);
        indices.push_back(c);
        indices.push_back(b);
        indices.push_back(b);
        indices.push_back(c);
        indices.push_back(d);
    }
}

void AddTube(const std::vector<Vec3>& points, float radiusStart, float radiusEnd,
             const Vec3& tint, int sides, std::vector<float>& data,
             std::vector<uint32_t>& indices) {
    if (points.size() < 2) {
        return;
    }
    const uint32_t startVertex = static_cast<uint32_t>(data.size() / 12);
    const size_t rings = points.size();

    for (size_t i = 0; i < rings; ++i) {
        Vec3 axis;
        if (i == 0) {
            axis = normalize(points[1] - points[0]);
        } else if (i + 1 >= rings) {
            axis = normalize(points[i] - points[i - 1]);
        } else {
            axis = normalize(points[i + 1] - points[i - 1]);
        }
        if (length2(axis) < 1e-6f) {
            axis = Vec3(0.0f, 1.0f, 0.0f);
        }

        Vec3 ref(0.0f, 1.0f, 0.0f);
        if (std::fabs(dot(axis, ref)) > 0.92f) {
            ref = Vec3(1.0f, 0.0f, 0.0f);
        }
        Vec3 side = normalize(cross(axis, ref));
        Vec3 side2 = normalize(cross(axis, side));

        float t = static_cast<float>(i) / static_cast<float>(rings - 1);
        float radius = lerpf(radiusStart, radiusEnd, t);

        for (int j = 0; j < sides; ++j) {
            float a = static_cast<float>(j) / static_cast<float>(sides) * 2.0f * PI;
            Vec3 dir = side * std::cos(a) + side2 * std::sin(a);
            Vec3 p = points[i] + dir * radius;
            data.push_back(p.x);
            data.push_back(p.y);
            data.push_back(p.z);
            data.push_back(dir.x);
            data.push_back(dir.y);
            data.push_back(dir.z);
            data.push_back(static_cast<float>(j) / static_cast<float>(sides));
            data.push_back(t);
            data.push_back(tint.x);
            data.push_back(tint.y);
            data.push_back(tint.z);
            data.push_back(t);
        }
    }

    for (size_t i = 0; i + 1 < rings; ++i) {
        for (int j = 0; j < sides; ++j) {
            int jn = (j + 1) % sides;
            uint32_t a = startVertex + static_cast<uint32_t>(i * sides + j);
            uint32_t b = startVertex + static_cast<uint32_t>(i * sides + jn);
            uint32_t c = startVertex + static_cast<uint32_t>((i + 1) * sides + j);
            uint32_t d = startVertex + static_cast<uint32_t>((i + 1) * sides + jn);
            indices.push_back(a);
            indices.push_back(b);
            indices.push_back(c);
            indices.push_back(b);
            indices.push_back(d);
            indices.push_back(c);
        }
    }
}

void EmitCoralBranch(const Vec3& base, const Vec3& direction, float length, float radius,
                     const Vec3& tint, int depth, Rng& rng, std::vector<float>& data,
                     std::vector<uint32_t>& indices) {
    const int segments = 5;
    std::vector<Vec3> points;
    points.reserve(static_cast<size_t>(segments + 1));
    points.push_back(base);
    Vec3 dir = normalize(direction);
    for (int i = 1; i <= segments; ++i) {
        dir = normalize(dir + Vec3(rng.range(-0.24f, 0.24f), 0.24f, rng.range(-0.24f, 0.24f)));
        points.push_back(points.back() + dir * (length / static_cast<float>(segments)));
    }
    AddTube(points, radius, radius * 0.26f, tint, 7, data, indices);

    if (depth < 1) {
        Vec3 branchTint = tint * rng.range(0.88f, 1.08f);
        EmitCoralBranch(points[3], normalize(dir + Vec3(1.0f, 0.55f, 0.25f)),
                        length * 0.55f, radius * 0.55f, branchTint, depth + 1, rng, data, indices);
        EmitCoralBranch(points[4], normalize(dir + Vec3(-0.95f, 0.6f, -0.2f)),
                        length * 0.48f, radius * 0.5f, branchTint, depth + 1, rng, data, indices);
    }
}

// Vertex layout used by the critter shader: pos3 normal3 tint3 part1 phase1.
struct CritterMeshBuilder {
    std::vector<float> data;
    std::vector<uint32_t> indices;

    uint32_t vertex(const Vec3& p, const Vec3& n, const Vec3& tint, float part, float phase) {
        uint32_t index = static_cast<uint32_t>(data.size() / 11);
        data.push_back(p.x);
        data.push_back(p.y);
        data.push_back(p.z);
        data.push_back(n.x);
        data.push_back(n.y);
        data.push_back(n.z);
        data.push_back(tint.x);
        data.push_back(tint.y);
        data.push_back(tint.z);
        data.push_back(part);
        data.push_back(phase);
        return index;
    }

    void tri(uint32_t a, uint32_t b, uint32_t c) {
        indices.push_back(a);
        indices.push_back(b);
        indices.push_back(c);
    }

    void quad(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
        // Every caller passes the corners as (ring i, column j), (i, j+1),
        // (i+1, j), (i+1, j+1), i.e. a,b are the near edge and c,d the far one.
        // Splitting as (a,b,c)+(a,c,d) gives one triangle from each pair the
        // opposite winding, so the shader's gl_FrontFacing normal flip would
        // darken half of every quad -- which reads as a woven, perforated
        // shell with the cavity showing through. Split across b-c instead so
        // both triangles wind the same way as the outward vertex normals.
        tri(a, b, d);
        tri(a, d, c);
    }
};

void EmitCritterEllipsoid(CritterMeshBuilder& builder, const Vec3& center, const Vec3& radii,
                          const Vec3& tint, float part, float phase, int rings = 7, int sides = 10) {
    uint32_t start = static_cast<uint32_t>(builder.data.size() / 11);
    for (int i = 0; i <= rings; ++i) {
        float v = static_cast<float>(i) / static_cast<float>(rings);
        float theta = v * PI;
        float sy = std::cos(theta);
        float sr = std::sin(theta);
        for (int j = 0; j < sides; ++j) {
            float phi = static_cast<float>(j) / static_cast<float>(sides) * 2.0f * PI;
            Vec3 local(std::cos(phi) * sr * radii.x, sy * radii.y, std::sin(phi) * sr * radii.z);
            Vec3 normal = normalize(Vec3(local.x / (radii.x * radii.x),
                                         local.y / (radii.y * radii.y),
                                         local.z / (radii.z * radii.z)));
            builder.vertex(center + local, normal, tint, part, phase);
        }
    }
    for (int i = 0; i < rings; ++i) {
        for (int j = 0; j < sides; ++j) {
            int jn = (j + 1) % sides;
            uint32_t a = start + static_cast<uint32_t>(i * sides + j);
            uint32_t b = start + static_cast<uint32_t>(i * sides + jn);
            uint32_t c = start + static_cast<uint32_t>((i + 1) * sides + j);
            uint32_t d = start + static_cast<uint32_t>((i + 1) * sides + jn);
            builder.quad(a, b, c, d);
        }
    }
}

void EmitCritterLimb(CritterMeshBuilder& builder, const Vec3& a, const Vec3& c,
                     float rStart, float rEnd, const Vec3& tint, float part, float phase,
                     int sides = 6) {
    Vec3 axis = normalize(c - a);
    if (length2(axis) < 1e-6f) {
        return;
    }
    Vec3 ref = std::fabs(axis.y) > 0.9f ? Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 1.0f, 0.0f);
    Vec3 s1 = normalize(cross(axis, ref));
    Vec3 s2 = normalize(cross(axis, s1));

    uint32_t start = static_cast<uint32_t>(builder.data.size() / 11);
    for (int ring = 0; ring < 2; ++ring) {
        Vec3 center = ring == 0 ? a : c;
        float radius = ring == 0 ? rStart : rEnd;
        for (int j = 0; j < sides; ++j) {
            float ang = static_cast<float>(j) / static_cast<float>(sides) * 2.0f * PI;
            Vec3 dir = s1 * std::cos(ang) + s2 * std::sin(ang);
            builder.vertex(center + dir * radius, dir, tint, part, phase);
        }
    }
    for (int j = 0; j < sides; ++j) {
        int jn = (j + 1) % sides;
        uint32_t a0 = start + static_cast<uint32_t>(j);
        uint32_t b0 = start + static_cast<uint32_t>(jn);
        uint32_t a1 = start + static_cast<uint32_t>(sides + j);
        uint32_t b1 = start + static_cast<uint32_t>(sides + jn);
        builder.quad(a0, b0, a1, b1);
    }

    uint32_t capA = builder.vertex(a, -axis, tint, part, phase);
    uint32_t capB = builder.vertex(c, axis, tint, part, phase);
    for (int j = 0; j < sides; ++j) {
        int jn = (j + 1) % sides;
        builder.tri(capA, start + static_cast<uint32_t>(jn), start + static_cast<uint32_t>(j));
        builder.tri(capB, start + static_cast<uint32_t>(sides + j),
                    start + static_cast<uint32_t>(sides + jn));
    }
}

void EmitCritterAntenna(CritterMeshBuilder& builder, const Vec3& root, const Vec3& mid,
                        const Vec3& tip, float radius, const Vec3& tint) {
    // One continuous tapered tube. The wave weight is carried per ring: baking a
    // weight per *segment* would displace the two halves differently at the
    // shared joint and tear the feeler open there.
    const Vec3 points[3] = {root, mid, tip};
    const float radii[3] = {radius, radius * 0.62f, radius * 0.28f};
    const float weights[3] = {0.0f, 0.5f, 1.0f};
    const int sides = 5;
    uint32_t start = static_cast<uint32_t>(builder.data.size() / 11);
    for (int ring = 0; ring < 3; ++ring) {
        Vec3 axis;
        if (ring == 0) {
            axis = normalize(points[1] - points[0]);
        } else if (ring == 2) {
            axis = normalize(points[2] - points[1]);
        } else {
            axis = normalize(points[2] - points[0]);
        }
        Vec3 ref = std::fabs(axis.y) > 0.9f ? Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 1.0f, 0.0f);
        Vec3 s1 = normalize(cross(axis, ref));
        Vec3 s2 = normalize(cross(axis, s1));
        for (int j = 0; j < sides; ++j) {
            float ang = static_cast<float>(j) / static_cast<float>(sides) * 2.0f * PI;
            Vec3 dir = s1 * std::cos(ang) + s2 * std::sin(ang);
            builder.vertex(points[ring] + dir * radii[ring], dir, tint, 3.0f, weights[ring]);
        }
    }
    for (int ring = 0; ring + 1 < 3; ++ring) {
        for (int j = 0; j < sides; ++j) {
            int jn = (j + 1) % sides;
            builder.quad(start + static_cast<uint32_t>(ring * sides + j),
                         start + static_cast<uint32_t>(ring * sides + jn),
                         start + static_cast<uint32_t>((ring + 1) * sides + j),
                         start + static_cast<uint32_t>((ring + 1) * sides + jn));
        }
    }
    // Caps at both ends: the root sits inside the head, the tip is a closed
    // point so the feeler never shows a hollow cut.
    uint32_t rootCap = builder.vertex(root, -normalize(mid - root), tint, 3.0f, 0.0f);
    uint32_t tipCap = builder.vertex(tip, normalize(tip - mid), tint, 3.0f, 1.0f);
    for (int j = 0; j < sides; ++j) {
        int jn = (j + 1) % sides;
        builder.tri(rootCap, start + static_cast<uint32_t>(jn), start + static_cast<uint32_t>(j));
        builder.tri(tipCap, start + static_cast<uint32_t>(2 * sides + j),
                    start + static_cast<uint32_t>(2 * sides + jn));
    }
}

void EmitCritterTube(CritterMeshBuilder& builder, const std::vector<Vec3>& spine,
                     const std::vector<float>& radii, const std::vector<Vec3>& tints,
                     float part, float phase, int sides = 9) {
    if (spine.size() < 2) {
        return;
    }
    size_t rings = spine.size();
    uint32_t start = static_cast<uint32_t>(builder.data.size() / 11);
    for (size_t i = 0; i < rings; ++i) {
        Vec3 axis;
        if (i == 0) {
            axis = normalize(spine[1] - spine[0]);
        } else if (i + 1 >= rings) {
            axis = normalize(spine[i] - spine[i - 1]);
        } else {
            axis = normalize(spine[i + 1] - spine[i - 1]);
        }
        if (length2(axis) < 1e-6f) {
            axis = Vec3(0.0f, 1.0f, 0.0f);
        }
        Vec3 ref = std::fabs(axis.y) > 0.9f ? Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 1.0f, 0.0f);
        Vec3 s1 = normalize(cross(axis, ref));
        Vec3 s2 = normalize(cross(axis, s1));
        const Vec3& tint = tints[std::min(i, tints.size() - 1)];
        for (int j = 0; j < sides; ++j) {
            float ang = static_cast<float>(j) / static_cast<float>(sides) * 2.0f * PI;
            Vec3 dir = s1 * std::cos(ang) + s2 * std::sin(ang);
            builder.vertex(spine[i] + dir * radii[i], dir, tint, part, phase);
        }
    }
    for (size_t i = 0; i + 1 < rings; ++i) {
        for (int j = 0; j < sides; ++j) {
            int jn = (j + 1) % sides;
            builder.quad(start + static_cast<uint32_t>(i * sides + j),
                         start + static_cast<uint32_t>(i * sides + jn),
                         start + static_cast<uint32_t>((i + 1) * sides + j),
                         start + static_cast<uint32_t>((i + 1) * sides + jn));
        }
    }
}

Vec3 RotateY(const Vec3& v, float yaw) {
    float c = std::cos(yaw);
    float s = std::sin(yaw);
    return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
}

void EmitCritterEllipsoidYaw(CritterMeshBuilder& builder, const Vec3& center, const Vec3& radii,
                             float yaw, const Vec3& tint, float part, float phase,
                             int rings = 7, int sides = 10) {
    uint32_t start = static_cast<uint32_t>(builder.data.size() / 11);
    for (int i = 0; i <= rings; ++i) {
        float v = static_cast<float>(i) / static_cast<float>(rings);
        float theta = v * PI;
        float sy = std::cos(theta);
        float sr = std::sin(theta);
        for (int j = 0; j < sides; ++j) {
            float phi = static_cast<float>(j) / static_cast<float>(sides) * 2.0f * PI;
            Vec3 local(std::cos(phi) * sr * radii.x, sy * radii.y, std::sin(phi) * sr * radii.z);
            Vec3 normal = normalize(Vec3(local.x / (radii.x * radii.x),
                                         local.y / (radii.y * radii.y),
                                         local.z / (radii.z * radii.z)));
            builder.vertex(center + RotateY(local, yaw), RotateY(normal, yaw), tint, part, phase);
        }
    }
    for (int i = 0; i < rings; ++i) {
        for (int j = 0; j < sides; ++j) {
            int jn = (j + 1) % sides;
            uint32_t a = start + static_cast<uint32_t>(i * sides + j);
            uint32_t b = start + static_cast<uint32_t>(i * sides + jn);
            uint32_t c = start + static_cast<uint32_t>((i + 1) * sides + j);
            uint32_t d = start + static_cast<uint32_t>((i + 1) * sides + jn);
            builder.quad(a, b, c, d);
        }
    }
}

void BuildCrabMesh(GpuMesh& mesh) {
    CritterMeshBuilder builder;
    const Vec3 shell(0.90f, 0.40f, 0.22f);
    const Vec3 shellRim(0.96f, 0.49f, 0.27f);
    const Vec3 legTint(0.74f, 0.30f, 0.17f);
    const Vec3 clawTint(0.99f, 0.51f, 0.28f);
    const Vec3 eyeTint(0.035f, 0.028f, 0.030f);

    // ------------------------------------------------------------------
    // Carapace: one closed, sculpted dome. A plain ellipsoid of this size read
    // as a faceted bead, so the surface is tapered toward the eyes, kept wide
    // and low, and finished with a hard equatorial rim where the domed back
    // meets the hollow underside.
    // ------------------------------------------------------------------
    {
        const int rings = 22;
        const int sides = 40;
        const float rx = 0.385f;
        const float rz = 0.305f;
        const float ryTop = 0.205f;
        const float ryBot = 0.098f;
        auto point = [&](float theta, float phi) {
            float st = std::sin(theta);
            float ct = std::cos(theta);
            float cp = std::cos(phi);
            float sp = std::sin(phi);
            float front = std::max(sp, 0.0f);
            float taper = 1.0f - 0.20f * front * front;
            // Gentle two-lobed bulge across the carapace: real crab shells are
            // widest at the shoulders, not a plain oval. Kept small so it
            // sculpts the form instead of adding surface noise.
            float lobe = 1.0f + 0.035f * std::cos(2.0f * phi) * st * st;
            float x = cp * st * rx * taper * lobe;
            float z = sp * st * rz * (1.0f - 0.05f * front) * lobe;
            float y = ct * (ct > 0.0f ? ryTop : ryBot);
            return Vec3(x, 0.300f + y, 0.010f + z);
        };

        std::vector<Vec3> positions(static_cast<size_t>((rings + 1) * sides));
        for (int i = 0; i <= rings; ++i) {
            float theta = static_cast<float>(i) / static_cast<float>(rings) * PI;
            for (int j = 0; j < sides; ++j) {
                float phi = static_cast<float>(j) / static_cast<float>(sides) * 2.0f * PI;
                positions[static_cast<size_t>(i * sides + j)] = point(theta, phi);
            }
        }

        uint32_t start = static_cast<uint32_t>(builder.data.size() / 11);
        for (int i = 0; i <= rings; ++i) {
            float theta = static_cast<float>(i) / static_cast<float>(rings) * PI;
            for (int j = 0; j < sides; ++j) {
                float phi = static_cast<float>(j) / static_cast<float>(sides) * 2.0f * PI;
                Vec3 normal(0.0f, 1.0f, 0.0f);
                if (i == rings) {
                    normal = Vec3(0.0f, -1.0f, 0.0f);
                } else if (i > 0) {
                    // Tangents from neighbouring surface points, so the rim
                    // crease and the eye taper shade the way they are modelled.
                    float t0 = clampf(theta - 0.04f, 0.02f, PI - 0.02f);
                    float t1 = clampf(theta + 0.04f, 0.02f, PI - 0.02f);
                    Vec3 dTheta = point(t1, phi) - point(t0, phi);
                    Vec3 dPhi = point(theta, phi + 0.03f) - point(theta, phi - 0.03f);
                    normal = normalize(cross(dPhi, dTheta));
                }
                builder.vertex(positions[static_cast<size_t>(i * sides + j)], normal, shell,
                               0.0f, 0.0f);
            }
        }
        for (int i = 0; i < rings; ++i) {
            for (int j = 0; j < sides; ++j) {
                int jn = (j + 1) % sides;
                builder.quad(start + static_cast<uint32_t>(i * sides + j),
                             start + static_cast<uint32_t>(i * sides + jn),
                             start + static_cast<uint32_t>((i + 1) * sides + j),
                             start + static_cast<uint32_t>((i + 1) * sides + jn));
            }
        }

        // Warts and granules across the domed back. At this scale a perfectly
        // smooth shell reads as moulded plastic, and the highlight gives it
        // away; a scattering of low bumps breaks both the silhouette and the
        // specular lobe.
        Rng wartRng(0x6a09e667u);
        for (int i = 0; i < 28; ++i) {
            float theta = wartRng.range(0.34f, 1.30f);
            float phi = wartRng.range(0.0f, 2.0f * PI);
            Vec3 p = point(theta, phi);
            Vec3 n = normalize(p - Vec3(0.0f, 0.300f, 0.010f));
            float r = wartRng.range(0.011f, 0.026f);
            EmitCritterEllipsoid(builder, p + n * (r * 0.30f),
                                 Vec3(r, r * 0.68f, r),
                                 shellRim * wartRng.range(0.86f, 1.04f),
                                 0.0f, 0.0f, 4, 8);
        }

        // Serrated brow: a row of small teeth along the front rim, the way a
        // real crab's carapace ends in a comb of spines.
        for (int i = -4; i <= 4; ++i) {
            float phi = PI * 0.5f + static_cast<float>(i) * 0.105f;
            Vec3 p = point(1.42f, phi);
            Vec3 out = normalize(Vec3(p.x * 0.60f, 0.16f, 0.32f));
            EmitCritterLimb(builder, p, p + out * 0.045f, 0.013f, 0.002f,
                            shellRim * 1.04f, 0.0f, 0.0f, 5);
        }
    }

    // Frontal lip between the eyes, and a small mouth plate underneath.
    EmitCritterEllipsoid(builder, Vec3(0.0f, 0.302f, 0.282f), Vec3(0.125f, 0.040f, 0.060f),
                         shellRim, 0.0f, 0.0f, 6, 16);
    EmitCritterEllipsoid(builder, Vec3(0.0f, 0.248f, 0.225f), Vec3(0.085f, 0.042f, 0.062f),
                         shellRim * 0.86f, 0.0f, 0.0f, 5, 12);

    for (int side = -1; side <= 1; side += 2) {
        float s = static_cast<float>(side);

        // Lateral spine at the widest point of the shell, angled back: the
        // silhouette cue that says "crab" rather than "pebble".
        EmitCritterLimb(builder, Vec3(s * 0.330f, 0.330f, -0.020f),
                        Vec3(s * 0.500f, 0.352f, -0.158f), 0.034f, 0.004f,
                        shellRim * 0.95f, 0.0f, 0.0f, 7);

        // Eye stalks: short, with a dark oval eye that catches the key light.
        Vec3 stalkBase(s * 0.140f, 0.405f, 0.212f);
        Vec3 stalkTip(s * 0.158f, 0.500f, 0.236f);
        EmitCritterLimb(builder, stalkBase, stalkTip, 0.019f, 0.014f, shellRim, 0.0f, 0.0f, 6);
        EmitCritterEllipsoid(builder, stalkTip + Vec3(0.0f, 0.026f, 0.004f),
                             Vec3(0.040f, 0.036f, 0.040f), eyeTint, 0.0f, 0.0f, 6, 12);

        // Four walking legs per side: hip, knee, ankle and a pointed dactyl,
        // with knuckles at the joints so the segments read as a limb.
        const float legZ[4] = {-0.185f, -0.065f, 0.055f, 0.170f};
        for (int i = 0; i < 4; ++i) {
            float phase = static_cast<float>(i) * 1.55f + (side > 0 ? 0.0f : PI);
            Vec3 hip(s * 0.250f, 0.297f, legZ[i]);
            Vec3 knee(s * (0.470f + 0.012f * i), 0.300f, legZ[i] + (i - 1.5f) * 0.030f);
            Vec3 ankle(s * (0.555f + 0.014f * i), 0.135f,
                       legZ[i] + (i - 1.5f) * 0.045f + 0.015f);
            Vec3 tip(s * (0.590f + 0.016f * i), 0.004f,
                     legZ[i] + (i - 1.5f) * 0.052f + 0.030f);
            EmitCritterLimb(builder, hip, knee, 0.031f, 0.025f, legTint, 1.0f, phase, 7);
            EmitCritterEllipsoid(builder, knee, Vec3(0.026f, 0.026f, 0.026f), legTint,
                                 1.0f, phase, 4, 8);
            EmitCritterLimb(builder, knee, ankle, 0.025f, 0.017f, legTint * 1.03f, 1.0f,
                            phase, 7);
            EmitCritterEllipsoid(builder, ankle, Vec3(0.018f, 0.018f, 0.018f), legTint,
                                 1.0f, phase, 4, 8);
            EmitCritterLimb(builder, ankle, tip, 0.017f, 0.004f, legTint * 1.08f, 1.0f,
                            phase, 6);
        }

        // Claw: a bent arm into a flattened palm with a fixed lower finger and
        // a movable upper one, so the pincer has a real opening instead of two
        // overlapping beads.
        Vec3 shoulder(s * 0.235f, 0.275f, 0.190f);
        Vec3 elbow(s * 0.330f, 0.245f, 0.330f);
        Vec3 wrist(s * 0.345f, 0.240f, 0.445f);
        float clawPhase = side > 0 ? 0.35f : 2.10f;
        EmitCritterLimb(builder, shoulder, elbow, 0.034f, 0.028f, shell, 2.0f, clawPhase, 7);
        EmitCritterLimb(builder, elbow, wrist, 0.028f, 0.024f, shellRim, 2.0f, clawPhase, 7);
        EmitCritterEllipsoid(builder, wrist, Vec3(0.030f, 0.027f, 0.030f), shellRim,
                             2.0f, clawPhase, 4, 8);

        Vec3 palm(s * 0.352f, 0.243f, 0.520f);
        EmitCritterEllipsoid(builder, palm, Vec3(0.082f, 0.052f, 0.098f), clawTint,
                             2.0f, clawPhase, 7, 14);
        EmitCritterLimb(builder, palm + Vec3(0.0f, -0.012f, 0.078f),
                        palm + Vec3(-s * 0.012f, -0.004f, 0.186f), 0.030f, 0.005f,
                        clawTint * 0.92f, 2.0f, clawPhase, 6);
        EmitCritterLimb(builder, palm + Vec3(0.0f, 0.030f, 0.068f),
                        palm + Vec3(-s * 0.004f, 0.020f, 0.178f), 0.026f, 0.005f,
                        clawTint, 2.0f, clawPhase, 6);

        // Two thin feelers sweeping forward off the front rim.
        EmitCritterAntenna(builder, Vec3(s * 0.075f, 0.335f, 0.262f),
                           Vec3(s * 0.150f, 0.420f, 0.430f),
                           Vec3(s * 0.205f, 0.470f, 0.575f), 0.0075f, shellRim);
        EmitCritterAntenna(builder, Vec3(s * 0.115f, 0.320f, 0.252f),
                           Vec3(s * 0.215f, 0.380f, 0.400f),
                           Vec3(s * 0.275f, 0.415f, 0.520f), 0.0060f, shellRim * 0.92f);
    }

    mesh = UploadMesh(builder.data, {3, 3, 3, 1, 1}, builder.indices);
}

void BuildShrimpMesh(GpuMesh& mesh) {
    CritterMeshBuilder builder;
    const Vec3 bodyBase(0.98f, 0.46f, 0.38f);
    const Vec3 finTint(1.00f, 0.63f, 0.55f);
    const Vec3 eyeTint(0.040f, 0.025f, 0.030f);

    // Curved abdomen rising from the tail to the head.
    const std::vector<Vec3> spine = {
        {0.0f, 0.005f, -0.20f},
        {0.0f, 0.045f, -0.13f},
        {0.0f, 0.110f, -0.08f},
        {0.0f, 0.200f, -0.02f},
        {0.0f, 0.300f, 0.020f},
        {0.0f, 0.390f, 0.045f},
        {0.0f, 0.470f, 0.065f},
        {0.0f, 0.545f, 0.090f},
    };
    const std::vector<float> radii = {0.012f, 0.032f, 0.055f, 0.072f,
                                      0.082f, 0.076f, 0.060f, 0.040f};
    std::vector<Vec3> tints;
    tints.reserve(spine.size());
    for (size_t i = 0; i < spine.size(); ++i) {
        tints.push_back(bodyBase * ((i % 2 == 0) ? 0.94f : 1.04f));
    }
    EmitCritterTube(builder, spine, radii, tints, 0.0f, 0.0f, 10);

    // Tail fan.
    {
        Vec3 root(0.0f, 0.030f, -0.20f);
        Vec3 t1(-0.115f, -0.030f, -0.30f);
        Vec3 t2(-0.030f, -0.055f, -0.34f);
        Vec3 t3(0.060f, -0.050f, -0.33f);
        Vec3 t4(0.120f, -0.020f, -0.27f);
        Vec3 normal = normalize(cross(t1 - root, t2 - root));
        uint32_t a = builder.vertex(root, normal, finTint, 4.0f, 0.6f);
        uint32_t b = builder.vertex(t1, normal, finTint, 4.0f, 0.6f);
        uint32_t c = builder.vertex(t2, normal, finTint, 4.0f, 0.6f);
        uint32_t d = builder.vertex(t3, normal, finTint, 4.0f, 0.6f);
        uint32_t e = builder.vertex(t4, normal, finTint, 4.0f, 0.6f);
        builder.tri(a, b, c);
        builder.tri(a, c, d);
        builder.tri(a, d, e);
    }

    // Eyes and rostrum.
    for (int side = -1; side <= 1; side += 2) {
        Vec3 eye(side * 0.046f, 0.556f, 0.100f);
        EmitCritterEllipsoid(builder, eye, Vec3(0.030f, 0.032f, 0.030f), eyeTint,
                             0.0f, 0.0f, 5, 8);
        EmitCritterEllipsoid(builder, eye + Vec3(side * 0.008f, 0.010f, 0.020f),
                             Vec3(0.009f, 0.010f, 0.009f), Vec3(0.85f, 0.92f, 0.95f),
                             0.0f, 0.0f, 4, 6);
    }
    EmitCritterLimb(builder, Vec3(0.0f, 0.555f, 0.10f), Vec3(0.0f, 0.605f, 0.245f),
                    0.012f, 0.002f, bodyBase * 1.06f, 0.0f, 0.0f, 5);

    // Long antennae.
    for (int side = -1; side <= 1; side += 2) {
        float s = static_cast<float>(side);
        EmitCritterAntenna(builder, Vec3(s * 0.035f, 0.545f, 0.115f),
                           Vec3(s * 0.105f, 0.660f, 0.265f),
                           Vec3(s * 0.165f, 0.725f, 0.395f), 0.0085f, finTint);
    }

    // Small swimmerets under the abdomen.
    for (int i = 0; i < 5; ++i) {
        float t = static_cast<float>(i) / 4.0f;
        for (int side = -1; side <= 1; side += 2) {
            float s = static_cast<float>(side);
            Vec3 from(s * 0.052f, 0.185f + t * 0.150f, -0.055f + t * 0.055f);
            Vec3 to(s * 0.100f, from.y - 0.065f, from.z - 0.055f);
            EmitCritterLimb(builder, from, to, 0.012f, 0.005f, finTint, 1.0f,
                            static_cast<float>(i) * 1.25f + (side > 0 ? 0.0f : PI), 4);
        }
    }

    // Forward walking legs.
    for (int i = 0; i < 3; ++i) {
        for (int side = -1; side <= 1; side += 2) {
            float s = static_cast<float>(side);
            Vec3 from(s * 0.062f, 0.395f + 0.020f * i, 0.045f + 0.020f * i);
            Vec3 to(s * 0.135f, 0.245f + 0.020f * i, 0.115f + 0.030f * i);
            EmitCritterLimb(builder, from, to, 0.012f, 0.005f, bodyBase * 0.92f, 1.0f,
                            static_cast<float>(i) * 1.30f + (side > 0 ? 0.0f : PI), 4);
        }
    }

    mesh = UploadMesh(builder.data, {3, 3, 3, 1, 1}, builder.indices);
}

void BuildStarfishMesh(GpuMesh& mesh) {
    CritterMeshBuilder builder;
    const Vec3 base(0.94f, 0.90f, 0.86f); // neutral; per-instance uTint adds colour

    EmitCritterEllipsoid(builder, Vec3(0.0f, 0.045f, 0.0f), Vec3(0.105f, 0.048f, 0.105f),
                         base, 0.0f, 0.0f, 6, 12);

    const float armLength = 0.155f;
    for (int i = 0; i < 5; ++i) {
        float yaw = static_cast<float>(i) * (2.0f * PI / 5.0f) + 0.28f;
        Vec3 offset = RotateY(Vec3(0.0f, 0.040f, 0.150f), yaw);
        EmitCritterEllipsoidYaw(builder, offset, Vec3(0.060f, 0.034f, armLength), yaw,
                                base, 0.0f, 0.0f, 6, 10);
        Vec3 tip = RotateY(Vec3(0.0f, 0.032f, 0.300f), yaw);
        EmitCritterEllipsoidYaw(builder, tip, Vec3(0.036f, 0.026f, 0.070f), yaw,
                                base * 1.03f, 0.0f, 0.0f, 5, 8);
    }

    // Slightly raised central disc with five bumps.
    EmitCritterEllipsoid(builder, Vec3(0.0f, 0.075f, 0.0f), Vec3(0.045f, 0.026f, 0.045f),
                         base * 1.05f, 0.0f, 0.0f, 5, 10);
    for (int i = 0; i < 5; ++i) {
        float yaw = static_cast<float>(i) * (2.0f * PI / 5.0f) + 0.28f;
        Vec3 dot = RotateY(Vec3(0.0f, 0.062f, 0.105f), yaw);
        EmitCritterEllipsoid(builder, dot, Vec3(0.020f, 0.014f, 0.020f),
                             base * 1.10f, 0.0f, 0.0f, 4, 6);
    }

    mesh = UploadMesh(builder.data, {3, 3, 3, 1, 1}, builder.indices);
}

} // namespace

Camera MakeCamera(float aspect, float time) {
    Camera camera;
    camera.aspect = aspect;
    camera.fovY = CameraFov(aspect);

    float driftX = std::sin(time * 0.11f) * 0.10f;
    float driftY = std::sin(time * 0.073f + 1.2f) * 0.05f;
    camera.eye = Vec3(driftX, 0.45f + driftY, kCameraZ);
    camera.target = Vec3(driftX * 0.25f, -0.12f + driftY * 0.6f, -0.4f);

    Mat4 view = makeLookAt(camera.eye, camera.target, Vec3(0.0f, 1.0f, 0.0f));
    Mat4 projection = makePerspective(camera.fovY, aspect, 0.1f, 70.0f);
    camera.viewProj = projection * view;
    return camera;
}

float CameraFov(float aspect) {
    float t = clampf((aspect - 0.5f) / 0.7f, 0.0f, 1.0f);
    return radians(lerpf(54.0f, 46.0f, t));
}

bool Program::build(const char* vertexSource, const char* fragmentSource, const char* tag) {
    GLuint vs = CompileShader(GL_VERTEX_SHADER, vertexSource, tag);
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, fragmentSource, tag);
    if (vs == 0 || fs == 0) {
        if (vs != 0) {
            glDeleteShader(vs);
        }
        if (fs != 0) {
            glDeleteShader(fs);
        }
        return false;
    }

    id = glCreateProgram();
    glAttachShader(id, vs);
    glAttachShader(id, fs);
    glLinkProgram(id);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint linked = 0;
    glGetProgramiv(id, GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE) {
        GLint logLength = 0;
        glGetProgramiv(id, GL_INFO_LOG_LENGTH, &logLength);
        std::string log(static_cast<size_t>(std::max(logLength, 1)), '\0');
        glGetProgramInfoLog(id, logLength, nullptr, log.data());
        OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                     "Program link failed [%{public}s]: %{public}s", tag, log.c_str());
        glDeleteProgram(id);
        id = 0;
        return false;
    }

    OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag, "Program ready: %{public}s", tag);
    return true;
}

Scene::Scene() = default;
Scene::~Scene() = default;

bool Scene::Init() {
    bool ok = true;
    ok = bgProgram_.build(kBackgroundVS, kBackgroundFS, "background") && ok;
    ok = floorProgram_.build(kMeshVS, kFloorFS, "floor") && ok;
    ok = rockProgram_.build(kMeshVS, kRockFS, "rock") && ok;
    ok = plantProgram_.build(kPlantVS, kPlantFS, "plant") && ok;
    ok = foregroundProgram_.build(kForegroundVS, kForegroundFS, "foreground") && ok;
    ok = coralProgram_.build(kCoralVS, kCoralFS, "coral") && ok;
    ok = anemoneProgram_.build(kAnemoneVS, kAnemoneFS, "anemone") && ok;
    ok = critterProgram_.build(kCritterVS, kCritterFS, "critter") && ok;
    ok = fishProgram_.build(kFishVS, kFishFS, "fish") && ok;
    ok = mantaProgram_.build(kMantaVS, kMantaFS, "manta") && ok;
    ok = mantaShadowProgram_.build(kMantaShadowVS, kMantaShadowFS, "mantaShadow") && ok;
    ok = bubbleProgram_.build(kBubbleVS, kBubbleFS, "bubble") && ok;
    ok = particleProgram_.build(kParticleVS, kParticleFS, "particle") && ok;
    ok = shadowProgram_.build(kShadowVS, kShadowFS, "shadow") && ok;
    ok = shadowFishProgram_.build(kFishVS, kDepthFS, "shadowFish") && ok;
    ok = shadowCritterProgram_.build(kCritterVS, kDepthFS, "shadowCritter") && ok;
    ok = brightProgram_.build(kFullscreenVS, kBrightFS, "bright") && ok;
    ok = blurProgram_.build(kFullscreenVS, kBlurFS, "blur") && ok;
    ok = downsampleProgram_.build(kFullscreenVS, kDownsampleFS, "downsample") && ok;
    ok = compositeProgram_.build(kFullscreenVS, kCompositeFS, "composite") && ok;
    ok = ssaoProgram_.build(kFullscreenVS, kSSAOFS, "ssao") && ok;
    ok = shaftProgram_.build(kFullscreenVS, kShaftFS, "shaft") && ok;
    if (!ok) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "One or more shaders failed to compile");
        return false;
    }

    fishLocs_.model = glGetUniformLocation(fishProgram_.id, "uModel");
    fishLocs_.normalMat = glGetUniformLocation(fishProgram_.id, "uNormalMat");
    fishLocs_.vp = glGetUniformLocation(fishProgram_.id, "uVp");
    fishLocs_.camPos = glGetUniformLocation(fishProgram_.id, "uCamPos");
    fishLocs_.time = glGetUniformLocation(fishProgram_.id, "uTime");
    fishLocs_.phase = glGetUniformLocation(fishProgram_.id, "uPhase");
    fishLocs_.speed = glGetUniformLocation(fishProgram_.id, "uSpeed");
    fishLocs_.wiggle = glGetUniformLocation(fishProgram_.id, "uWiggle");
    fishLocs_.baseColor = glGetUniformLocation(fishProgram_.id, "uBaseColor");
    fishLocs_.bellyColor = glGetUniformLocation(fishProgram_.id, "uBellyColor");
    fishLocs_.accentColor = glGetUniformLocation(fishProgram_.id, "uAccentColor");
    fishLocs_.finColor = glGetUniformLocation(fishProgram_.id, "uFinColor");
    fishLocs_.pattern = glGetUniformLocation(fishProgram_.id, "uPattern");
    fishLocs_.glow = glGetUniformLocation(fishProgram_.id, "uGlow");
    fishLocs_.night = glGetUniformLocation(fishProgram_.id, "uNight");
    fishLocs_.lightDir = glGetUniformLocation(fishProgram_.id, "uLightDir");
    fishLocs_.fogColor = glGetUniformLocation(fishProgram_.id, "uFogColor");
    fishLocs_.ghost = glGetUniformLocation(fishProgram_.id, "uGhost");
    fishLocs_.ghostColor = glGetUniformLocation(fishProgram_.id, "uGhostColor");
    fishLocs_.ghostRim = glGetUniformLocation(fishProgram_.id, "uGhostRim");
    fishLocs_.ghostRimColor = glGetUniformLocation(fishProgram_.id, "uGhostRimColor");

    glGenVertexArrays(1, &emptyVao_.vao);

    glGenTextures(1, &shadowTexture_);
    glBindTexture(GL_TEXTURE_2D, shadowTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowSize, kShadowSize, 0,
                 GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &shadowFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTexture_, 0);
    const GLenum noColor = GL_NONE;
    glDrawBuffers(1, &noColor);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "Shadow framebuffer incomplete");
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);

    BuildFloor(floorMesh_);
    BuildRocks(rockMesh_);
    BuildPlants(plantMesh_);
    BuildForeground(foregroundMesh_);
    BuildCorals(coralMesh_);
    BuildAnemone(anemoneMesh_);
    BuildFishMesh(fishMesh_);
    BuildMantaMesh(mantaMesh_);
    BuildBubbleQuad(bubbleQuad_);
    BuildShadowQuad(shadowQuad_);
    BuildParticles();
    BuildCritters();

    // Floating plankton motes.
    Rng rng(0x2b7e1516u);
    for (int i = 0; i < 170; ++i) {
        Plankton p;
        p.base = {rng.range(-6.4f, 6.4f), rng.range(-3.2f, 3.4f), rng.range(-4.2f, 2.6f)};
        p.phase = rng.range(0.0f, 2.0f * PI);
        p.size = rng.range(0.012f, 0.045f);
        p.tint = rng.range(0.5f, 1.0f);
        plankton_.push_back(p);
    }

    // Marine snow: pale detritus that sinks slowly through the whole column.
    // Some grains sit close to the lens, where their soft point sprites read as
    // out-of-focus bokeh, which gives the tank depth without a blur pass.
    Rng snowRng(0x51ed270bu);
    for (int i = 0; i < 96; ++i) {
        Plankton s;
        s.base = {snowRng.range(-7.5f, 7.5f), 0.0f, snowRng.range(-6.0f, 5.4f)};
        s.phase = snowRng.range(0.0f, 9.0f);
        s.size = snowRng.range(0.006f, 0.021f);
        s.tint = snowRng.range(0.55f, 1.0f);
        snow_.push_back(s);
    }

    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);

    ready_ = true;
    OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag, "Aquarium scene initialized");
    return true;
}

void Scene::BuildFloor(GpuMesh& mesh) {
    const float y = -3.6f;
    std::vector<float> data = {
        -60.0f, y, -60.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,
         60.0f, y, -60.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f,
         60.0f, y,  16.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f,
        -60.0f, y,  16.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f,
    };
    std::vector<uint32_t> indices = {0, 2, 1, 0, 3, 2};
    mesh = UploadMesh(data, {3, 3, 2}, indices);
}

void Scene::BuildRocks(GpuMesh& mesh) {
    const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
    std::vector<Vec3> baseVertices = {
        {-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0},
        {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t},
        {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1},
    };
    for (Vec3& v : baseVertices) {
        v = normalize(v);
    }
    static const int faceIndices[20][3] = {
        {0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11},
        {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
        {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9},
        {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1},
    };

    std::vector<Tri> faces;
    faces.reserve(20);
    for (const auto& f : faceIndices) {
        faces.push_back({baseVertices[f[0]], baseVertices[f[1]], baseVertices[f[2]]});
    }
    std::vector<Tri> subdivided;
    SubdivideOnce(faces, subdivided);

    struct RockSpec {
        Vec3 center;
        Vec3 radii;
        float rotation;
        float seed;
    };
    const RockSpec rocks[] = {
        {{-1.35f, -3.38f, -1.90f}, {0.98f, 0.64f, 0.82f}, 0.4f, 1.0f},
        {{2.15f, -3.44f, -2.70f}, {0.68f, 0.42f, 0.58f}, 1.3f, 2.0f},
        {{-4.60f, -3.28f, -3.20f}, {1.30f, 0.85f, 1.05f}, 2.1f, 3.0f},
        {{4.80f, -3.46f, -1.20f}, {0.85f, 0.46f, 0.72f}, 0.9f, 4.0f},
        {{0.30f, -3.50f, -4.20f}, {0.55f, 0.32f, 0.48f}, 2.6f, 5.0f},
        {{-2.60f, -3.53f, 0.65f}, {0.38f, 0.22f, 0.34f}, 0.7f, 6.0f},
        {{3.50f, -3.53f, 1.30f}, {0.42f, 0.24f, 0.38f}, 1.9f, 7.0f},
        {{-0.65f, -3.51f, -0.80f}, {0.34f, 0.20f, 0.30f}, 0.2f, 8.0f},
        {{-6.90f, -3.36f, -2.10f}, {0.95f, 0.60f, 0.80f}, 1.1f, 9.0f},
        {{ 7.10f, -3.42f, -2.40f}, {0.88f, 0.52f, 0.74f}, 2.3f, 10.0f},
        {{-8.60f, -3.30f, -3.10f}, {1.15f, 0.72f, 0.95f}, 0.6f, 11.0f},
        {{ 8.40f, -3.48f, -1.60f}, {0.70f, 0.40f, 0.60f}, 1.7f, 12.0f},
    };

    std::vector<float> data;
    std::vector<uint32_t> indices;
    Rng rng(0x9e3779b9u);

    for (const RockSpec& rock : rocks) {
        float ca = std::cos(rock.rotation);
        float sa = std::sin(rock.rotation);
        for (const Tri& face : subdivided) {
            Vec3 world[3];
            Vec3 local[3] = {face.a, face.b, face.c};
            for (int i = 0; i < 3; ++i) {
                Vec3 dir = local[i];
                float variation = 0.82f
                    + 0.13f * std::sin(dir.x * 5.1f + rock.seed * 2.0f)
                    + 0.10f * std::sin(dir.y * 3.7f + rock.seed * 3.1f)
                    + 0.08f * std::sin(dir.z * 6.3f + rock.seed * 1.7f);
                Vec3 p(dir.x * rock.radii.x * variation,
                       dir.y * rock.radii.y * variation,
                       dir.z * rock.radii.z * variation);
                Vec3 rotated(p.x * ca + p.z * sa, p.y, -p.x * sa + p.z * ca);
                world[i] = rotated + rock.center;
            }
            Vec3 normal = normalize(cross(world[1] - world[0], world[2] - world[0]));
            float shade = rng.range(0.9f, 1.1f);
            for (int i = 0; i < 3; ++i) {
                uint32_t index = static_cast<uint32_t>(data.size() / 8);
                data.push_back(world[i].x);
                data.push_back(world[i].y);
                data.push_back(world[i].z);
                data.push_back(normal.x);
                data.push_back(normal.y);
                data.push_back(normal.z);
                data.push_back(shade);
                data.push_back(0.0f);
                indices.push_back(index);
            }
        }
    }
    mesh = UploadMesh(data, {3, 3, 2}, indices);
}

void Scene::BuildPlants(GpuMesh& mesh) {
    struct Cluster {
        Vec3 base;
        int count;
        float height;
        float spread;
        Vec3 tint;
    };
    const Cluster clusters[] = {
        {{-1.55f, -3.58f, -3.85f}, 9, 4.2f, 0.62f, {0.82f, 1.00f, 0.66f}},
        {{ 2.25f, -3.58f, -4.05f}, 8, 3.6f, 0.55f, {0.62f, 0.98f, 0.86f}},
        {{ 0.75f, -3.58f, -4.60f}, 6, 2.6f, 0.42f, {1.00f, 0.62f, 0.45f}},
        {{-4.75f, -3.58f, -3.10f}, 10, 4.4f, 0.65f, {0.74f, 1.00f, 0.70f}},
        {{ 4.95f, -3.58f, -2.70f}, 9, 4.0f, 0.60f, {0.68f, 0.95f, 0.92f}},
        {{-2.25f, -3.58f, -0.55f}, 8, 1.45f, 0.55f, {0.90f, 1.00f, 0.62f}},
        {{ 2.95f, -3.58f,  0.15f}, 7, 1.20f, 0.48f, {0.72f, 1.00f, 0.76f}},
        {{ 0.15f, -3.58f,  1.25f}, 8, 1.00f, 0.60f, {0.86f, 1.00f, 0.66f}},
        {{-0.15f, -3.58f, -2.10f}, 5, 0.75f, 0.38f, {0.92f, 0.98f, 0.72f}},
        {{-6.85f, -3.58f, -3.45f}, 9, 3.9f, 0.60f, {0.70f, 0.98f, 0.80f}},
        {{ 6.95f, -3.58f, -3.35f}, 9, 4.1f, 0.62f, {0.76f, 1.00f, 0.70f}},
        {{-8.55f, -3.58f, -2.55f}, 8, 3.4f, 0.55f, {0.66f, 0.94f, 0.90f}},
        {{ 8.45f, -3.58f, -2.65f}, 8, 3.6f, 0.55f, {0.88f, 1.00f, 0.66f}},
    };

    std::vector<float> data;
    std::vector<uint32_t> indices;
    Rng rng(0x5bd1e995u);

    for (const Cluster& cluster : clusters) {
        float facing = rng.range(-0.55f, 0.55f);
        for (int i = 0; i < cluster.count; ++i) {
            float angle = rng.range(0.0f, 2.0f * PI);
            float radius = std::sqrt(rng.next()) * cluster.spread;
            Vec3 base = cluster.base + Vec3(std::cos(angle) * radius, 0.0f, std::sin(angle) * radius * 0.7f);
            float height = cluster.height * rng.range(0.62f, 1.08f);
            float width = rng.range(0.035f, 0.062f);
            float leanX = rng.range(-0.22f, 0.22f);
            float leanZ = rng.range(-0.18f, 0.18f);
            float phase = rng.range(0.0f, 2.0f * PI);
            float sway = clampf(0.10f + height * 0.028f, 0.10f, 0.26f);
            Vec3 tint = cluster.tint * rng.range(0.88f, 1.10f);
            AddBlade(data, indices, base, height, width, leanX, leanZ,
                     facing + rng.range(-0.35f, 0.35f), tint, phase, sway, rng);
        }
    }
    mesh = UploadMesh(data, {3, 3, 2, 3, 1, 1}, indices);
}

void Scene::BuildForeground(GpuMesh& mesh) {
    std::vector<float> data;
    std::vector<uint32_t> indices;
    Rng rng(0x9e3779b9u);

    // Two near-lens clusters. The roots sit below the bottom edge of the frame
    // and the leaning tips reach up into the lower corners, so the tank is
    // framed without covering the sand or the fish. Depth is ~2.8 m from the
    // camera, which puts them well inside the focal plane and therefore reads
    // as soft foreground blur.
    struct Cluster {
        float x0;
        float x1;
        int count;
        float hMin;
        float hMax;
        float lean;
        float z0;
        float z1;
    };
    const Cluster clusters[] = {
        {-2.45f, -1.75f, 4, 1.00f, 1.35f,  0.13f, 8.30f, 8.90f},
        { 2.45f,  2.75f, 2, 0.90f, 1.05f, -0.13f, 8.40f, 8.80f},
    };

    for (const Cluster& cluster : clusters) {
        for (int i = 0; i < cluster.count; ++i) {
            Vec3 base(rng.range(cluster.x0, cluster.x1), -1.75f,
                      rng.range(cluster.z0, cluster.z1));
            float height = rng.range(cluster.hMin, cluster.hMax);
            float width = rng.range(0.20f, 0.33f);
            float leanX = cluster.lean + rng.range(-0.06f, 0.06f);
            float leanZ = rng.range(-0.20f, -0.04f);
            float phase = rng.range(0.0f, 2.0f * PI);
            float sway = rng.range(0.10f, 0.18f);
            AddBlade(data, indices, base, height, width, leanX, leanZ,
                     rng.range(-0.2f, 0.2f), Vec3(1.0f, 1.0f, 1.0f), phase, sway, rng);
        }
    }

    mesh = UploadMesh(data, {3, 3, 2, 3, 1, 1}, indices);
}

void Scene::BuildCorals(GpuMesh& mesh) {
    std::vector<float> data;
    std::vector<uint32_t> indices;
    Rng rng(0x1000193u);

    struct CoralCluster {
        Vec3 base;
        int stems;
        float height;
        Vec3 tint;
    };
    const CoralCluster clusters[] = {
        {{ 1.50f, -3.58f, -3.15f}, 5, 1.75f, {1.00f, 0.42f, 0.40f}},
        {{-0.85f, -3.58f, -2.45f}, 3, 1.05f, {1.00f, 0.58f, 0.30f}},
        {{-4.10f, -3.58f, -3.55f}, 4, 1.50f, {0.95f, 0.38f, 0.52f}},
        {{ 3.95f, -3.58f, -3.80f}, 4, 1.30f, {1.00f, 0.52f, 0.36f}},
        {{-6.60f, -3.58f, -3.60f}, 4, 1.45f, {0.98f, 0.46f, 0.44f}},
        {{ 7.05f, -3.58f, -3.70f}, 4, 1.30f, {1.00f, 0.55f, 0.34f}},
        {{-8.40f, -3.58f, -2.80f}, 3, 1.10f, {0.92f, 0.40f, 0.55f}},
        {{ 8.30f, -3.58f, -3.00f}, 3, 1.20f, {0.98f, 0.50f, 0.38f}},
    };

    for (const CoralCluster& cluster : clusters) {
        for (int i = 0; i < cluster.stems; ++i) {
            Vec3 dir(std::cos(static_cast<float>(i) * 1.7f + rng.range(0.0f, 1.0f)),
                     1.0f,
                     std::sin(static_cast<float>(i) * 1.3f + rng.range(0.0f, 1.0f)));
            dir = normalize(dir);
            Vec3 base = cluster.base + Vec3(rng.range(-0.28f, 0.28f), 0.0f, rng.range(-0.22f, 0.22f));
            float length = cluster.height * rng.range(0.65f, 1.1f);
            float radius = rng.range(0.075f, 0.115f);
            Vec3 tint = cluster.tint * rng.range(0.88f, 1.08f);
            EmitCoralBranch(base, dir, length, radius, tint, 0, rng, data, indices);
        }
    }

    // The clownfish host is built separately: its tentacles need per-vertex
    // animation and react to the fish, so it cannot share the static reef mesh.
    mesh = UploadMesh(data, {3, 3, 2, 3, 1}, indices);
}

void Scene::BuildAnemone(GpuMesh& mesh) {
    const Vec3 base(-2.95f, -3.58f, 0.90f);
    const Vec3 bodyTint(0.58f, 0.17f, 0.46f);
    // Deep magenta rather than pastel pink: the tentacles sit against a bright
    // water column, so a pale tint plus the additive rim clipped to white.
    const Vec3 tentacleTint(0.93f, 0.32f, 0.63f);
    Rng rng(0x2545f491u);

    std::vector<float> data;
    std::vector<uint32_t> indices;

    // pos3 normal3 tint3 tip1 phase1 root3. `tip` is the 0..1 weight along a
    // tentacle (0 for the body) and `root` is the tentacle attachment point, so
    // the vertex shader can bend each tentacle about its own base.
    auto emitTube = [&](const std::vector<Vec3>& points, float rStart, float rEnd,
                        const Vec3& tint, float phase, bool tipWeighted, int sides) {
        if (points.size() < 2) {
            return;
        }
        const uint32_t start = static_cast<uint32_t>(data.size() / 14);
        const size_t rings = points.size();

        for (size_t i = 0; i < rings; ++i) {
            Vec3 axis;
            if (i == 0) {
                axis = normalize(points[1] - points[0]);
            } else if (i + 1 >= rings) {
                axis = normalize(points[i] - points[i - 1]);
            } else {
                axis = normalize(points[i + 1] - points[i - 1]);
            }
            if (length2(axis) < 1e-6f) {
                axis = Vec3(0.0f, 1.0f, 0.0f);
            }
            Vec3 ref(0.0f, 1.0f, 0.0f);
            if (std::fabs(dot(axis, ref)) > 0.92f) {
                ref = Vec3(1.0f, 0.0f, 0.0f);
            }
            Vec3 side = normalize(cross(axis, ref));
            Vec3 side2 = normalize(cross(axis, side));

            float t = static_cast<float>(i) / static_cast<float>(rings - 1);
            float radius = lerpf(rStart, rEnd, t);
            float tip = tipWeighted ? t : 0.0f;
            const Vec3& root = tipWeighted ? points.front() : base;

            for (int j = 0; j < sides; ++j) {
                float a = static_cast<float>(j) / static_cast<float>(sides) * 2.0f * PI;
                Vec3 dir = side * std::cos(a) + side2 * std::sin(a);
                Vec3 p = points[i] + dir * radius;
                data.push_back(p.x);
                data.push_back(p.y);
                data.push_back(p.z);
                data.push_back(dir.x);
                data.push_back(dir.y);
                data.push_back(dir.z);
                data.push_back(tint.x);
                data.push_back(tint.y);
                data.push_back(tint.z);
                data.push_back(tip);
                data.push_back(phase);
                data.push_back(root.x);
                data.push_back(root.y);
                data.push_back(root.z);
            }
        }

        for (size_t i = 0; i + 1 < rings; ++i) {
            for (int j = 0; j < sides; ++j) {
                int jn = (j + 1) % sides;
                uint32_t a = start + static_cast<uint32_t>(i * sides + j);
                uint32_t b = start + static_cast<uint32_t>(i * sides + jn);
                uint32_t c = start + static_cast<uint32_t>((i + 1) * sides + j);
                uint32_t d = start + static_cast<uint32_t>((i + 1) * sides + jn);
                indices.push_back(a);
                indices.push_back(c);
                indices.push_back(b);
                indices.push_back(b);
                indices.push_back(c);
                indices.push_back(d);
            }
        }
    };

    {
        std::vector<Vec3> lower = {base + Vec3(0.0f, -0.02f, 0.0f),
                                   base + Vec3(0.0f, 0.18f, 0.0f),
                                   base + Vec3(0.0f, 0.32f, 0.0f)};
        emitTube(lower, 0.62f, 0.46f, bodyTint * 0.78f, 0.0f, false, 16);

        std::vector<Vec3> mid = {base + Vec3(0.0f, 0.30f, 0.0f),
                                 base + Vec3(0.0f, 0.44f, 0.0f)};
        emitTube(mid, 0.47f, 0.34f, bodyTint, 0.0f, false, 16);

        std::vector<Vec3> cap = {base + Vec3(0.0f, 0.42f, 0.0f),
                                 base + Vec3(0.0f, 0.52f, 0.0f)};
        emitTube(cap, 0.34f, 0.12f, bodyTint * 1.08f, 0.0f, false, 16);
    }

    const int tentacles = 46;
    for (int i = 0; i < tentacles; ++i) {
        float angle = static_cast<float>(i) / static_cast<float>(tentacles) * 2.0f * PI
                    + rng.range(-0.10f, 0.10f);
        float radial = 0.10f + 0.50f * std::sqrt(rng.range(0.0f, 1.0f));
        Vec3 root = base + Vec3(std::cos(angle) * radial,
                                0.32f + 0.20f * std::max(0.0f, 1.0f - radial * 1.4f),
                                std::sin(angle) * radial * 0.80f);

        // Slightly longer than a real finger so the crown rises around the
        // clownfish and visibly encloses them rather than sitting at their
        // belly line.
        float length = rng.range(0.60f, 0.98f) * (1.15f - radial * 0.40f) * 1.14f;
        Vec3 dir = normalize(Vec3(std::cos(angle) * 0.80f,
                                  0.52f + rng.range(0.0f, 0.30f),
                                  std::sin(angle) * 0.80f));
        std::vector<Vec3> points;
        points.push_back(root);
        Vec3 p = root;
        for (int s = 0; s < 4; ++s) {
            dir = normalize(dir + Vec3(std::cos(angle) * 0.10f + std::cos(angle + 0.9f) * 0.06f,
                                       0.075f,
                                       std::sin(angle) * 0.10f + std::sin(angle + 0.9f) * 0.06f));
            p = p + dir * (length * 0.25f);
            points.push_back(p);
        }
        Vec3 tint = lerp(tentacleTint, tentacleTint * 1.18f, rng.range(0.0f, 1.0f));
        float phase = rng.range(0.0f, 2.0f * PI);
        emitTube(points, rng.range(0.050f, 0.070f), 0.014f, tint, phase, true, 6);
    }

    mesh = UploadMesh(data, {3, 3, 3, 1, 1, 3}, indices);
}

void Scene::BuildFishMesh(GpuMesh& mesh) {
    struct RawVertex {
        Vec3 pos;
        Vec3 normal;
        Vec2 uv;
        float part;
    };
    std::vector<RawVertex> vertices;
    std::vector<uint32_t> indices;

    auto addVertex = [&vertices](const Vec3& p, const Vec2& uv, float part) -> uint32_t {
        RawVertex v;
        v.pos = p;
        v.normal = Vec3(0.0f, 0.0f, 0.0f);
        v.uv = uv;
        v.part = part;
        vertices.push_back(v);
        return static_cast<uint32_t>(vertices.size() - 1);
    };
    auto addTriangle = [&indices](uint32_t a, uint32_t b, uint32_t c) {
        indices.push_back(a);
        indices.push_back(b);
        indices.push_back(c);
    };

    const int rings = 22;
    const int sides = 16;
    for (int i = 0; i <= rings; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(rings);
        float z = -0.5f + t;
        float radius = FishProfile(t);
        for (int j = 0; j < sides; ++j) {
            float a = static_cast<float>(j) / static_cast<float>(sides) * 2.0f * PI;
            Vec3 p(std::cos(a) * radius * 0.56f,
                   std::sin(a) * radius - 0.012f * std::sin(t * PI),
                   z);
            addVertex(p, Vec2(static_cast<float>(j) / static_cast<float>(sides), t), 0.0f);
        }
    }
    for (int i = 0; i < rings; ++i) {
        for (int j = 0; j < sides; ++j) {
            uint32_t a = static_cast<uint32_t>(i * sides + j);
            uint32_t b = static_cast<uint32_t>(i * sides + (j + 1) % sides);
            uint32_t c = static_cast<uint32_t>((i + 1) * sides + j);
            uint32_t d = static_cast<uint32_t>((i + 1) * sides + (j + 1) % sides);
            addTriangle(a, b, c);
            addTriangle(b, d, c);
        }
    }

    // Caudal fin (forked), in the body's vertical plane.
    {
        Vec3 p0(0.0f, 0.062f, -0.44f);
        Vec3 p1(0.0f, 0.235f, -0.82f);
        Vec3 p2(0.0f, 0.006f, -0.70f);
        Vec3 p3(0.0f, -0.190f, -0.82f);
        Vec3 p4(0.0f, -0.048f, -0.44f);
        uint32_t a = addVertex(p0, Vec2(0.0f, 0.0f), 1.0f);
        uint32_t b = addVertex(p1, Vec2(0.8f, 1.0f), 1.0f);
        uint32_t c = addVertex(p2, Vec2(0.5f, 0.55f), 1.0f);
        uint32_t d = addVertex(p3, Vec2(0.2f, 0.0f), 1.0f);
        uint32_t e = addVertex(p4, Vec2(0.0f, 0.35f), 1.0f);
        addTriangle(a, b, c);
        addTriangle(c, d, e);
        addTriangle(a, c, e);
    }

    // Dorsal fin.
    {
        Vec3 p0(0.0f, 0.150f, 0.22f);
        Vec3 p1(0.0f, 0.282f, 0.02f);
        Vec3 p2(0.0f, 0.246f, -0.28f);
        Vec3 p3(0.0f, 0.140f, -0.35f);
        uint32_t a = addVertex(p0, Vec2(0.0f, 0.0f), 2.0f);
        uint32_t b = addVertex(p1, Vec2(0.4f, 0.8f), 2.0f);
        uint32_t c = addVertex(p2, Vec2(0.9f, 0.7f), 2.0f);
        uint32_t d = addVertex(p3, Vec2(1.0f, 0.0f), 2.0f);
        addTriangle(a, b, c);
        addTriangle(a, c, d);
    }

    // Anal fin.
    {
        Vec3 p0(0.0f, -0.155f, 0.05f);
        Vec3 p1(0.0f, -0.245f, -0.15f);
        Vec3 p2(0.0f, -0.200f, -0.40f);
        Vec3 p3(0.0f, -0.135f, -0.36f);
        uint32_t a = addVertex(p0, Vec2(0.0f, 0.0f), 2.0f);
        uint32_t b = addVertex(p1, Vec2(0.4f, 0.8f), 2.0f);
        uint32_t c = addVertex(p2, Vec2(0.9f, 0.7f), 2.0f);
        uint32_t d = addVertex(p3, Vec2(1.0f, 0.0f), 2.0f);
        addTriangle(a, b, c);
        addTriangle(a, c, d);
    }

    // Pectoral fins.
    {
        Vec3 p0(-0.058f, -0.010f, 0.14f);
        Vec3 p1(-0.178f, -0.078f, 0.04f);
        Vec3 p2(-0.105f, -0.098f, 0.17f);
        uint32_t a = addVertex(p0, Vec2(0.0f, 0.0f), 3.0f);
        uint32_t b = addVertex(p1, Vec2(1.0f, 0.0f), 3.0f);
        uint32_t c = addVertex(p2, Vec2(0.5f, 1.0f), 3.0f);
        addTriangle(a, b, c);

        Vec3 q0(0.058f, -0.010f, 0.14f);
        Vec3 q1(0.178f, -0.078f, 0.04f);
        Vec3 q2(0.105f, -0.098f, 0.17f);
        uint32_t d = addVertex(q0, Vec2(0.0f, 0.0f), 4.0f);
        uint32_t e = addVertex(q1, Vec2(1.0f, 0.0f), 4.0f);
        uint32_t f = addVertex(q2, Vec2(0.5f, 1.0f), 4.0f);
        addTriangle(d, f, e);
    }

    // Accumulate smooth normals.
    for (size_t i = 0; i + 2 < indices.size(); i += 3) {
        RawVertex& a = vertices[indices[i]];
        RawVertex& b = vertices[indices[i + 1]];
        RawVertex& c = vertices[indices[i + 2]];
        Vec3 normal = cross(b.pos - a.pos, c.pos - a.pos);
        if (length2(normal) > 1e-12f) {
            a.normal += normal;
            b.normal += normal;
            c.normal += normal;
        }
    }
    for (RawVertex& v : vertices) {
        if (length2(v.normal) < 1e-8f) {
            v.normal = Vec3(0.0f, 1.0f, 0.0f);
        } else {
            v.normal = normalize(v.normal);
        }
    }

    std::vector<float> data;
    data.reserve(vertices.size() * 9);
    for (const RawVertex& v : vertices) {
        data.push_back(v.pos.x);
        data.push_back(v.pos.y);
        data.push_back(v.pos.z);
        data.push_back(v.normal.x);
        data.push_back(v.normal.y);
        data.push_back(v.normal.z);
        data.push_back(v.uv.x);
        data.push_back(v.uv.y);
        data.push_back(v.part);
    }
    mesh = UploadMesh(data, {3, 3, 2, 1}, indices);
}

void Scene::BuildMantaMesh(GpuMesh& mesh) {
    struct RawVertex {
        Vec3 pos;
        Vec3 normal;
        Vec2 uv;
        float part;
    };
    std::vector<RawVertex> vertices;
    std::vector<uint32_t> indices;

    auto addVertex = [&vertices](const Vec3& p, const Vec2& uv, float part) -> uint32_t {
        RawVertex v;
        v.pos = p;
        v.normal = Vec3(0.0f, 0.0f, 0.0f);
        v.uv = uv;
        v.part = part;
        vertices.push_back(v);
        return static_cast<uint32_t>(vertices.size() - 1);
    };
    auto addTriangle = [&indices](uint32_t a, uint32_t b, uint32_t c) {
        indices.push_back(a);
        indices.push_back(b);
        indices.push_back(c);
    };

    // Wing membrane. Local x is the span (-1..1), z runs tail -> head, and the
    // chord is tapering from the body toward the swept tips.
    auto wingPoint = [](float sx, float t, float side) -> Vec3 {
        float a = std::fabs(sx);
        float zRear = -0.46f + 0.36f * a * a;
        float zFront = 0.72f - 0.82f * std::pow(a, 1.70f);
        float z = lerpf(zRear, zFront, t);
        float half = (0.100f * std::pow(std::max(0.0f, 1.0f - a), 1.60f) + 0.010f)
                   * std::pow(std::sin(PI * t), 0.70f);
        half *= 1.0f + 0.42f * std::exp(-a * a * 9.0f);
        half *= 1.0f + 0.22f * smoothstepf(0.55f, 0.95f, t) * std::exp(-a * a * 16.0f);
        // Slight anhedral arc so the wings droop toward the tips instead of
        // reading as a flat plate from below.
        float arc = -0.13f * a * a;
        return Vec3(sx, arc + side * half, z);
    };

    const int spanSegments = 60;
    const int chordSegments = 18;
    const int columns = chordSegments + 1;
    for (int side = 0; side < 2; ++side) {
        const float sign = side == 0 ? 1.0f : -1.0f;
        const uint32_t start = static_cast<uint32_t>(vertices.size());
        for (int si = 0; si <= spanSegments; ++si) {
            float sx = -1.0f + 2.0f * static_cast<float>(si) / spanSegments;
            for (int ci = 0; ci <= chordSegments; ++ci) {
                float t = static_cast<float>(ci) / chordSegments;
                addVertex(wingPoint(sx, t, sign), Vec2(t, sx * 0.5f + 0.5f), 0.0f);
            }
        }
        for (int si = 0; si < spanSegments; ++si) {
            for (int ci = 0; ci < chordSegments; ++ci) {
                uint32_t a = start + static_cast<uint32_t>(si * columns + ci);
                uint32_t b = a + 1;
                uint32_t c = a + static_cast<uint32_t>(columns);
                uint32_t d = c + 1;
                addTriangle(a, c, b);
                addTriangle(b, c, d);
            }
        }
    }

    // Tapered hose used by the cephalic fins and the whip tail.
    auto tube = [&](const Vec3& from, const Vec3& to, float r0, float r1, float part) {
        Vec3 axis = normalize(to - from);
        if (length2(axis) < 1e-6f) {
            return;
        }
        Vec3 ref = std::fabs(axis.y) > 0.9f ? Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 1.0f, 0.0f);
        Vec3 u = normalize(cross(axis, ref));
        Vec3 v = normalize(cross(axis, u));
        const int sides = 8;
        const uint32_t start = static_cast<uint32_t>(vertices.size());
        for (int ring = 0; ring < 2; ++ring) {
            Vec3 center = ring == 0 ? from : to;
            float r = ring == 0 ? r0 : r1;
            for (int j = 0; j < sides; ++j) {
                float ang = static_cast<float>(j) / static_cast<float>(sides) * 2.0f * PI;
                Vec3 dir = u * std::cos(ang) + v * std::sin(ang);
                addVertex(center + dir * r, Vec2(0.5f, 0.5f), part);
            }
        }
        for (int j = 0; j < sides; ++j) {
            int jn = (j + 1) % sides;
            uint32_t a0 = start + static_cast<uint32_t>(j);
            uint32_t b0 = start + static_cast<uint32_t>(jn);
            uint32_t a1 = start + static_cast<uint32_t>(sides + j);
            uint32_t b1 = start + static_cast<uint32_t>(sides + jn);
            addTriangle(a0, a1, b0);
            addTriangle(b0, a1, b1);
        }
    };

    for (float sideSign : {-1.0f, 1.0f}) {
        Vec3 fin[6] = {
            Vec3(sideSign * 0.060f, 0.004f, 0.62f),
            Vec3(sideSign * 0.090f, 0.012f, 0.80f),
            Vec3(sideSign * 0.125f, 0.022f, 0.95f),
            Vec3(sideSign * 0.150f, 0.026f, 1.06f),
            Vec3(sideSign * 0.135f, 0.018f, 1.15f),
            Vec3(sideSign * 0.105f, 0.006f, 1.21f),
        };
        const float finRadii[6] = {0.058f, 0.048f, 0.038f, 0.026f, 0.015f, 0.006f};
        for (int i = 0; i < 5; ++i) {
            tube(fin[i], fin[i + 1], finRadii[i], finRadii[i + 1], 1.0f);
        }
    }

    {
        Vec3 tail[7] = {
            Vec3(0.0f, 0.016f, -0.38f),
            Vec3(0.0f, 0.020f, -0.56f),
            Vec3(0.0f, 0.026f, -0.76f),
            Vec3(0.0f, 0.026f, -0.96f),
            Vec3(0.0f, 0.018f, -1.16f),
            Vec3(0.0f, 0.008f, -1.38f),
            Vec3(0.0f, 0.000f, -1.56f),
        };
        const float tailRadii[7] = {0.040f, 0.033f, 0.026f, 0.019f, 0.013f, 0.007f, 0.003f};
        for (int i = 0; i < 6; ++i) {
            tube(tail[i], tail[i + 1], tailRadii[i], tailRadii[i + 1], 2.0f);
        }
    }

    // Accumulate smooth normals.
    for (size_t i = 0; i + 2 < indices.size(); i += 3) {
        RawVertex& a = vertices[indices[i]];
        RawVertex& b = vertices[indices[i + 1]];
        RawVertex& c = vertices[indices[i + 2]];
        Vec3 normal = cross(b.pos - a.pos, c.pos - a.pos);
        if (length2(normal) > 1e-12f) {
            a.normal += normal;
            b.normal += normal;
            c.normal += normal;
        }
    }
    for (RawVertex& v : vertices) {
        if (length2(v.normal) < 1e-8f) {
            v.normal = Vec3(0.0f, 1.0f, 0.0f);
        } else {
            v.normal = normalize(v.normal);
        }
    }

    std::vector<float> data;
    data.reserve(vertices.size() * 9);
    for (const RawVertex& v : vertices) {
        data.push_back(v.pos.x);
        data.push_back(v.pos.y);
        data.push_back(v.pos.z);
        data.push_back(v.normal.x);
        data.push_back(v.normal.y);
        data.push_back(v.normal.z);
        data.push_back(v.uv.x);
        data.push_back(v.uv.y);
        data.push_back(v.part);
    }
    mesh = UploadMesh(data, {3, 3, 2, 1}, indices);
}

void Scene::BuildBubbleQuad(GpuMesh& mesh) {
    std::vector<float> data = {
        -1.0f, -1.0f,
         1.0f, -1.0f,
        -1.0f,  1.0f,
         1.0f,  1.0f,
    };
    mesh = UploadMesh(data, {2}, {}, GL_TRIANGLE_STRIP);
}

void Scene::BuildShadowQuad(GpuMesh& mesh) {
    std::vector<float> data = {
        -1.0f, -1.0f,
         1.0f, -1.0f,
        -1.0f,  1.0f,
         1.0f,  1.0f,
    };
    mesh = UploadMesh(data, {2}, {}, GL_TRIANGLE_STRIP);
}

void Scene::BuildParticles() {
    particleCapacity_ = 400;
    glGenVertexArrays(1, &particleVao_);
    glGenBuffers(1, &particleVbo_);
    glBindVertexArray(particleVao_);
    glBindBuffer(GL_ARRAY_BUFFER, particleVbo_);
    glBufferData(GL_ARRAY_BUFFER, particleCapacity_ * 7 * sizeof(float), nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), reinterpret_cast<const void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 7 * sizeof(float),
                          reinterpret_cast<const void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float),
                          reinterpret_cast<const void*>(4 * sizeof(float)));
    glBindVertexArray(0);
    particleScratch_.reserve(particleCapacity_ * 7);
}

void Scene::BuildCritters() {
    BuildCrabMesh(crabMesh_);
    BuildShrimpMesh(shrimpMesh_);
    BuildStarfishMesh(starfishMesh_);

    const float ground = -3.578f;
    // Exactly one crab patrols the whole sand flat. `roam` is the half-width of
    // its left/right sweep; the depth sweep is applied in DrawCritters so the
    // crab can pass from the front glass to the far sand.
    critters_.push_back({{0.0f, ground, 0.05f}, 0.0f, 0.81f, 0.0f, 0, 5.20f, 1.0f});
    // Two small shrimp, each tracing its own little wandering loop. They sit
    // clear of the bottom HUD so the movement is actually visible.
    critters_.push_back({{-4.55f, ground, 1.35f}, 0.70f, 0.90f, 0.70f, 1, 0.60f, 1.00f});
    critters_.push_back({{ 4.85f, ground, 1.55f}, -2.10f, 0.82f, 3.10f, 1, 0.52f, 1.15f});
    // Starfish decor.
    critters_.push_back({{-5.95f, ground + 0.005f, 1.95f}, 0.40f, 1.15f, 0.0f, 2, 0.0f, 1.0f,
                          {1.35f, 0.50f, 0.24f}});
    critters_.push_back({{ 2.80f, ground + 0.005f, 2.25f}, 1.20f, 1.00f, 0.0f, 2, 0.0f, 1.0f,
                          {0.95f, 0.42f, 0.62f}});
}

Vec3 Scene::CrabPosition(const CritterInstance& critter, float time) const {
    float w = 0.086f * critter.rate;
    float a = time * w + critter.phase;
    float px = critter.roam * std::sin(a + 1.15f);
    float pz = critter.base.z + 1.35f * std::sin(a * 0.80f + 1.15f);

    // Slide around an elliptical exclusion zone so the crab never walks through
    // the anemone (centre -2.95, 0.90).
    float ax = (px + 2.95f) / 2.05f;
    float az = (pz - 0.90f) / 1.85f;
    float nr = std::sqrt(ax * ax + az * az);
    if (nr > 1e-4f && nr < 1.0f) {
        float s = 1.0f / nr;
        px = -2.95f + (px + 2.95f) * s;
        pz = 0.90f + (pz - 0.90f) * s;
    }

    float bob = std::fabs(std::sin(time * 6.2f + critter.phase)) * 0.008f;
    return Vec3(px, critter.base.y + bob, pz);
}

Vec3 Scene::ShrimpPosition(const CritterInstance& critter, float time) const {
    float w = 0.62f * critter.rate;
    float a = time * w + critter.phase;
    float r = critter.roam;
    return Vec3(
        critter.base.x + std::sin(a) * r,
        critter.base.y + 0.035f
            + 0.045f * std::sin(time * 1.6f + critter.phase)
            + 0.020f * std::max(0.0f, std::sin(a * 2.3f)),
        critter.base.z + std::sin(a * 1.55f + 1.1f) * r * 0.60f);
}

void Scene::MantaPose(const Camera& camera, float time, Vec3& position, Vec3& forward,
                      float& bank) const {
    // A slow, banked circuit across the upper water, far enough back that the ray
    // reads as a giant passing overhead instead of a foreground prop.
    //
    // The orbit climbs and dives at its ends instead of staying level, so the
    // body keeps a little attitude even as it turns through the extremes.
    const float a = time * 0.075f + 0.6f;
    const float radiusX = 5.2f;
    const float radiusZ = 0.82f;
    const float rise = 0.55f;
    // Slow vertical bob layered on the climb so the wings are not locked to a
    // perfect helix.
    const float bobPhase = a * 2.0f + 0.8f;
    position = Vec3(radiusX * std::sin(a),
                    3.02f + rise * std::cos(a) + 0.10f * std::sin(bobPhase),
                    -2.90f + radiusZ * std::cos(a));

    // Analytic tangent: the body has to follow the path in three dimensions, or
    // a climbing turn would look like the ray is crabbing sideways.
    Vec3 velocity(radiusX * std::cos(a),
                  -rise * std::sin(a) + 0.20f * std::cos(bobPhase),
                  -radiusZ * std::sin(a));
    forward = normalize(velocity);

    // The wing is a thin sheet, so its silhouette area goes with
    // |wingNormal . view|. The wing plane always contains the travel direction,
    // and the camera sits almost straight out in front of the circuit: for part
    // of every lap the ray turns toward or away from it, the sheet goes exactly
    // edge-on, and the whole animal blinks out for a beat. No fixed roll or
    // pitch can avoid that, so the roll is aimed at the camera instead. The
    // wing normal is a blend of the ray's natural cruise bank and the view
    // direction projected into the wing plane: the sheet stays presented at a
    // healthy angle all the way around, and the ray still rolls gently as it
    // turns, like a real animal trimming its glide.
    Vec3 right = normalize(cross(Vec3(0.0f, 1.0f, 0.0f), forward));
    Vec3 up = normalize(cross(forward, right));

    const float kCruiseBank = -0.62f;
    Vec3 cruiseNormal = up * std::cos(kCruiseBank) - right * std::sin(kCruiseBank);

    Vec3 toCam = camera.eye - position;
    Vec3 faceNormal = toCam - forward * dot(toCam, forward);
    if (length2(faceNormal) < 1e-4f) {
        faceNormal = up;
    }
    faceNormal = normalize(faceNormal);

    Vec3 wingNormal = normalize(faceNormal * 0.80f + cruiseNormal * 0.20f);
    // Recover the roll that puts the banked up-vector on wingNormal:
    // bankedUp = up * cos(b) - right * sin(b).
    bank = std::atan2(-dot(wingNormal, right), dot(wingNormal, up));
}

void Scene::EnsureTargets(int width, int height) {
    if (width == targetWidth_ && height == targetHeight_) {
        return;
    }
    ReleaseTargets();

    targetWidth_ = width;
    targetHeight_ = height;

    glGenTextures(1, &sceneTexture_);
    glBindTexture(GL_TEXTURE_2D, sceneTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenTextures(1, &sceneDepth_);
    glBindTexture(GL_TEXTURE_2D, sceneDepth_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0,
                 GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    // The depth buffer is read back as data, so point sampling is correct and
    // linear filtering would invent depths between two surfaces.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenFramebuffers(1, &sceneFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneTexture_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, sceneDepth_, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "Scene framebuffer incomplete");
    }
    // Clear once so the first frame's bubble lens does not sample uninitialised
    // memory. Later frames overwrite it when the scene resolves.
    glClearColor(0.01f, 0.06f, 0.09f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // Multisampled scene target. The scene renders here, then resolves into
    // sceneTexture_ for the post chain. 4x is preferred; fall back gracefully.
    GLint maxSamples = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    int samples = std::min(4, static_cast<int>(maxSamples));
    if (samples >= 2) {
        glGenFramebuffers(1, &msaaFbo_);
        glBindFramebuffer(GL_FRAMEBUFFER, msaaFbo_);

        glGenRenderbuffers(1, &msaaColor_);
        glBindRenderbuffer(GL_RENDERBUFFER, msaaColor_);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, width, height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msaaColor_);

        glGenRenderbuffers(1, &msaaDepth_);
        glBindRenderbuffer(GL_RENDERBUFFER, msaaDepth_);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, width, height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, msaaDepth_);

        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
            msaaSamples_ = samples;
        } else {
            OH_LOG_Print(LOG_APP, LOG_WARN, kLogDomain, kLogTag, "MSAA framebuffer incomplete; using single sample");
            glDeleteFramebuffers(1, &msaaFbo_);
            glDeleteRenderbuffers(1, &msaaColor_);
            glDeleteRenderbuffers(1, &msaaDepth_);
            msaaFbo_ = msaaColor_ = msaaDepth_ = 0;
        }
    }

    // A texture + framebuffer pair for a fullscreen post pass.
    auto makeTarget = [](GLuint& texture, GLuint& fbo, int w, int h, const char* name, int index) {
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                         "%{public}s framebuffer %{public}d incomplete", name, index);
        }
    };

    int levelWidth = std::max(1, width / 2);
    int levelHeight = std::max(1, height / 2);
    for (int i = 0; i < kBloomLevels; ++i) {
        bloomWidth_[i] = levelWidth;
        bloomHeight_[i] = levelHeight;
        makeTarget(bloomTexture_[i], bloomFbo_[i], levelWidth, levelHeight, "Bloom", i);
        // Horizontal blur scratch, same size as the level it serves.
        makeTarget(bloomTempTexture_[i], bloomTempFbo_[i], levelWidth, levelHeight, "Bloom temp", i);
        levelWidth = std::max(1, levelWidth / 2);
        levelHeight = std::max(1, levelHeight / 2);
    }

    // Quarter-res AO target: the pass is bandwidth bound (every tap is a
    // scattered depth fetch), so a quarter-sized buffer keeps it around 2 ms
    // while the soft, low-frequency result survives the upsample.
    aoWidth_ = std::max(1, width / 4);
    aoHeight_ = std::max(1, height / 4);
    makeTarget(aoTexture_, aoFbo_, aoWidth_, aoHeight_, "AO", 0);

    shaftWidth_ = std::max(1, width / 4);
    shaftHeight_ = std::max(1, height / 4);
    makeTarget(shaftTexture_, shaftFbo_, shaftWidth_, shaftHeight_, "Shaft", 0);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                 "Render targets: %{public}dx%{public}d (bloom %{public}dx%{public}d -> %{public}dx%{public}d) MSAA %{public}dx",
                 width, height, bloomWidth_[0], bloomHeight_[0],
                 bloomWidth_[kBloomLevels - 1], bloomHeight_[kBloomLevels - 1], msaaSamples_);
}

void Scene::ReleaseTargets() {
    if (sceneFbo_ != 0) {
        glDeleteFramebuffers(1, &sceneFbo_);
        sceneFbo_ = 0;
    }
    if (sceneTexture_ != 0) {
        glDeleteTextures(1, &sceneTexture_);
        sceneTexture_ = 0;
    }
    if (sceneDepth_ != 0) {
        glDeleteTextures(1, &sceneDepth_);
        sceneDepth_ = 0;
    }
    if (msaaFbo_ != 0) {
        glDeleteFramebuffers(1, &msaaFbo_);
        msaaFbo_ = 0;
    }
    if (msaaColor_ != 0) {
        glDeleteRenderbuffers(1, &msaaColor_);
        msaaColor_ = 0;
    }
    if (msaaDepth_ != 0) {
        glDeleteRenderbuffers(1, &msaaDepth_);
        msaaDepth_ = 0;
    }
    msaaSamples_ = 0;
    for (int i = 0; i < kBloomLevels; ++i) {
        if (bloomFbo_[i] != 0) {
            glDeleteFramebuffers(1, &bloomFbo_[i]);
            bloomFbo_[i] = 0;
        }
        if (bloomTexture_[i] != 0) {
            glDeleteTextures(1, &bloomTexture_[i]);
            bloomTexture_[i] = 0;
        }
        if (bloomTempFbo_[i] != 0) {
            glDeleteFramebuffers(1, &bloomTempFbo_[i]);
            bloomTempFbo_[i] = 0;
        }
        if (bloomTempTexture_[i] != 0) {
            glDeleteTextures(1, &bloomTempTexture_[i]);
            bloomTempTexture_[i] = 0;
        }
        bloomWidth_[i] = bloomHeight_[i] = 0;
    }
    if (aoFbo_ != 0) {
        glDeleteFramebuffers(1, &aoFbo_);
        aoFbo_ = 0;
    }
    if (aoTexture_ != 0) {
        glDeleteTextures(1, &aoTexture_);
        aoTexture_ = 0;
    }
    aoWidth_ = aoHeight_ = 0;
    aoValid_ = false;
    if (shaftFbo_ != 0) {
        glDeleteFramebuffers(1, &shaftFbo_);
        shaftFbo_ = 0;
    }
    if (shaftTexture_ != 0) {
        glDeleteTextures(1, &shaftTexture_);
        shaftTexture_ = 0;
    }
    shaftWidth_ = shaftHeight_ = 0;
    targetWidth_ = targetHeight_ = 0;
}

void Scene::Render(Aquarium& aquarium, float time, float night, const Camera& camera, int width, int height) {
    if (!ready_ || width <= 0 || height <= 0) {
        return;
    }

    EnsureTargets(width, height);

    // Depth-only casters are rendered before the scene target is bound.
    DrawShadowMap(aquarium, time);

    glBindFramebuffer(GL_FRAMEBUFFER, msaaSamples_ > 1 ? msaaFbo_ : sceneFbo_);
    glViewport(0, 0, width, height);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glClearColor(0.01f, 0.06f, 0.09f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    DrawBackground(time, night, width, height);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);

    DrawStaticDecor(aquarium, camera, time, night);
    UpdateVisitors(time);

    // Contact shadows multiply into the sand. Depth test stays on so rocks and
    // foreground plants can occlude them, but they must not write depth.
    glEnable(GL_BLEND);
    glBlendFunc(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    DrawShadowBlobs(aquarium, camera, time);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    DrawCritters(camera, time, night);
    DrawFish(aquarium, camera, time, night);
    DrawManta(camera, time, night);
    DrawVisitors(camera, time, night);

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    DrawBubbles(camera, time, night, width, height);
    DrawParticles(aquarium, camera, time, night, height);

    // Near-lens fronds are in front of everything already drawn, so blending
    // them last gives the correct order with no sorting pass.
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    DrawForeground(camera, time, night);

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);

    // Resolve the multisampled scene into the single-sample texture that the
    // bloom/composite passes sample from. The depth attachment is resolved too,
    // because the height-fog pass needs a per-pixel scene distance.
    if (msaaSamples_ > 1) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, msaaFbo_);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, sceneFbo_);
        glBlitFramebuffer(0, 0, width, height, 0, 0, width, height,
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBlitFramebuffer(0, 0, width, height, 0, 0, width, height,
                          GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        static bool loggedResolve = false;
        if (!loggedResolve) {
            loggedResolve = true;
            GLenum err = glGetError();
            if (err != GL_NO_ERROR) {
                OH_LOG_Print(LOG_APP, LOG_WARN, kLogDomain, kLogTag,
                             "MSAA depth resolve failed: 0x%{public}x", err);
            }
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    // Contact occlusion is computed from the resolved depth before the
    // composite reads it. The camera is fixed and AO is a low-frequency term,
    // so refreshing it on alternate frames keeps the pass off the critical
    // path with no visible lag.
    if (!aoValid_ || (aoTick_++ % 2) == 0) {
        DrawSSAO(width, height, camera);
        aoValid_ = true;
    }

    DrawShafts(width, height, camera, time, night);

    DrawPost(width, height, time, night, camera);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindVertexArray(0);
    glUseProgram(0);
}

void Scene::DrawBackground(float time, float night, int width, int height) {
    bgProgram_.use();
    U2f(bgProgram_, "uResolution", static_cast<float>(width), static_cast<float>(height));
    U1f(bgProgram_, "uTime", time);
    U1f(bgProgram_, "uNight", night);
    U3f(bgProgram_, "uLightDir", LightDirection());
    U3f(bgProgram_, "uFogColor", FogColor(night));
    glBindVertexArray(emptyVao_.vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void Scene::DrawStaticDecor(const Aquarium& aquarium, const Camera& camera, float time, float night) {
    Vec3 fog = FogColor(night);
    Vec3 light = LightDirection();

    // The sun is weaker at night, so the cast shadows soften instead of
    // punching black holes into the moonlit sand.
    const float shadowStrength = lerpf(1.0f, 0.42f, night);
    auto bindShadow = [&](const Program& program) {
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D, shadowTexture_);
        glUniform1i(glGetUniformLocation(program.id, "uShadowMap"), 4);
        UMat4(program, "uLightVp", shadowViewProj_);
        U2f(program, "uShadowTexel", 1.0f / static_cast<float>(kShadowSize),
            1.0f / static_cast<float>(kShadowSize));
        U1f(program, "uShadowStrength", shadowStrength);
        glActiveTexture(GL_TEXTURE0);
    };

    floorProgram_.use();
    UMat4(floorProgram_, "uVp", camera.viewProj);
    U3f(floorProgram_, "uCamPos", camera.eye);
    U1f(floorProgram_, "uTime", time);
    U1f(floorProgram_, "uNight", night);
    U3f(floorProgram_, "uLightDir", light);
    U3f(floorProgram_, "uFogColor", fog);
    bindShadow(floorProgram_);
    DrawMesh(floorMesh_);

    rockProgram_.use();
    UMat4(rockProgram_, "uVp", camera.viewProj);
    U3f(rockProgram_, "uCamPos", camera.eye);
    U1f(rockProgram_, "uTime", time);
    U1f(rockProgram_, "uNight", night);
    U3f(rockProgram_, "uLightDir", light);
    U3f(rockProgram_, "uFogColor", fog);
    bindShadow(rockProgram_);
    DrawMesh(rockMesh_);

    coralProgram_.use();
    UMat4(coralProgram_, "uVp", camera.viewProj);
    U3f(coralProgram_, "uCamPos", camera.eye);
    U1f(coralProgram_, "uTime", time);
    U1f(coralProgram_, "uNight", night);
    U3f(coralProgram_, "uLightDir", light);
    U3f(coralProgram_, "uFogColor", fog);
    bindShadow(coralProgram_);
    DrawMesh(coralMesh_);

    plantProgram_.use();
    UMat4(plantProgram_, "uVp", camera.viewProj);
    U3f(plantProgram_, "uCamPos", camera.eye);
    U1f(plantProgram_, "uTime", time);
    U1f(plantProgram_, "uNight", night);
    U3f(plantProgram_, "uLightDir", light);
    U3f(plantProgram_, "uFogColor", fog);
    DrawMesh(plantMesh_);

    DrawAnemone(aquarium, camera, time, night);
}

void Scene::DrawAnemone(const Aquarium& aquarium, const Camera& camera, float time, float night) {
    if (anemoneMesh_.vao == 0) {
        return;
    }
    anemoneProgram_.use();
    UMat4(anemoneProgram_, "uVp", camera.viewProj);
    U3f(anemoneProgram_, "uCamPos", camera.eye);
    U3f(anemoneProgram_, "uCenter", Vec3(-2.95f, -3.58f, 0.90f));
    U1f(anemoneProgram_, "uTime", time);
    U1f(anemoneProgram_, "uNight", night);
    U3f(anemoneProgram_, "uLightDir", LightDirection());
    U3f(anemoneProgram_, "uFogColor", FogColor(night));

    // The three clownfish drive the tentacle curl. Empty slots are parked far
    // below the sand so their influence is zero.
    float fishPos[9] = {0.0f, -99.0f, 0.0f,
                        0.0f, -99.0f, 0.0f,
                        0.0f, -99.0f, 0.0f};
    int slot = 0;
    for (const Fish& fish : aquarium.Fishes()) {
        if (fish.species != SPECIES_CLOWNFISH || slot >= 3) {
            continue;
        }
        fishPos[slot * 3 + 0] = fish.pos.x;
        fishPos[slot * 3 + 1] = fish.pos.y;
        fishPos[slot * 3 + 2] = fish.pos.z;
        ++slot;
    }
    glUniform3fv(glGetUniformLocation(anemoneProgram_.id, "uFishPos"), 3, fishPos);

    DrawMesh(anemoneMesh_);
}

void Scene::DrawShadowMap(const Aquarium& aquarium, float time) {
    if (shadowFbo_ == 0) {
        return;
    }

    Vec3 light = normalize(LightDirection());
    // The orthographic box is centred on the open sand in front of the reef and
    // sized to hold the whole school plus the crab's route. 23 x 14 world units
    // at 1536² gives about 1.5 cm per texel, enough to keep a fish silhouette
    // readable after the 3x3 PCF.
    Vec3 center(0.0f, -1.3f, -0.5f);
    // LightDirection() points from the water toward the sun, so the shadow
    // camera sits on the sun side of the tank and looks back down at it.
    Vec3 eye = center + light * 22.0f;
    Mat4 view = makeLookAt(eye, center, Vec3(0.0f, 0.0f, 1.0f));
    Mat4 projection = makeOrtho(-11.5f, 11.5f, -7.0f, 7.0f, 1.0f, 46.0f);
    shadowViewProj_ = projection * view;

    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glViewport(0, 0, kShadowSize, kShadowSize);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glClear(GL_DEPTH_BUFFER_BIT);

    const GLfloat noCam[3] = {0.0f, 0.0f, 0.0f};

    if (!aquarium.Fishes().empty()) {
        // Exactly the transform and swim wiggle used by DrawFish, so the depth
        // silhouette matches the visible body (including the tail beat).
        shadowFishProgram_.use();
        UMat4(shadowFishProgram_, "uVp", shadowViewProj_);
        glUniform3fv(glGetUniformLocation(shadowFishProgram_.id, "uCamPos"), 1, noCam);
        glUniform1f(glGetUniformLocation(shadowFishProgram_.id, "uTime"), time);
        glUniform1f(glGetUniformLocation(shadowFishProgram_.id, "uWiggle"), 0.052f);
        GLint phaseLoc = glGetUniformLocation(shadowFishProgram_.id, "uPhase");
        GLint speedLoc = glGetUniformLocation(shadowFishProgram_.id, "uSpeed");
        GLint modelLoc = glGetUniformLocation(shadowFishProgram_.id, "uModel");

        glBindVertexArray(fishMesh_.vao);
        for (const Fish& fish : aquarium.Fishes()) {
            Vec3 forward = normalize(fish.vel);
            if (length2(forward) < 1e-4f) {
                forward = fish.forward;
            }
            Vec3 right = normalize(cross(Vec3(0.0f, 1.0f, 0.0f), forward));
            if (length2(right) < 1e-4f) {
                right = Vec3(1.0f, 0.0f, 0.0f);
            }
            Vec3 up = normalize(cross(forward, right));

            float ca = std::cos(fish.bank);
            float sa = std::sin(fish.bank);
            Vec3 bankedRight = right * ca + up * sa;
            Vec3 bankedUp = up * ca - right * sa;

            float scale = fish.meshScale;
            Mat4 model = Mat4::fromBasis(bankedRight * scale,
                                         bankedUp * (scale * fish.heightMul),
                                         forward * scale,
                                         fish.pos);
            glUniformMatrix4fv(modelLoc, 1, GL_FALSE, model.m);
            glUniform1f(phaseLoc, fish.phase);
            glUniform1f(speedLoc, fish.speed01);
            glDrawElements(GL_TRIANGLES, fishMesh_.count, GL_UNSIGNED_INT, nullptr);
        }
    }

    // Crab and shrimp only: the starfish lies flat and keeps its painted blob.
    shadowCritterProgram_.use();
    UMat4(shadowCritterProgram_, "uVp", shadowViewProj_);
    glUniform3fv(glGetUniformLocation(shadowCritterProgram_.id, "uCamPos"), 1, noCam);
    glUniform1f(glGetUniformLocation(shadowCritterProgram_.id, "uTime"), time);
    GLint critterPhaseLoc = glGetUniformLocation(shadowCritterProgram_.id, "uPhase");
    GLint critterModelLoc = glGetUniformLocation(shadowCritterProgram_.id, "uModel");

    for (const CritterInstance& critter : critters_) {
        if (critter.kind == 2) {
            continue;
        }
        Vec3 pos = critter.kind == 0 ? CrabPosition(critter, time)
                                     : ShrimpPosition(critter, time);
        float yaw = critter.yaw;
        Vec3 ahead = critter.kind == 0 ? CrabPosition(critter, time + 0.06f)
                                       : ShrimpPosition(critter, time + 0.05f);
        float dx = ahead.x - pos.x;
        float dz = ahead.z - pos.z;
        if (std::fabs(dx) + std::fabs(dz) > 1e-5f) {
            yaw = std::atan2(dx, dz);
        }

        Vec3 forward(std::sin(yaw), 0.0f, std::cos(yaw));
        Vec3 right = normalize(cross(Vec3(0.0f, 1.0f, 0.0f), forward));
        Vec3 up = normalize(cross(forward, right));
        float depthNear = clampf((pos.z + 1.30f) / 2.70f, 0.0f, 1.0f);
        float depthScale = (critter.kind == 0) ? lerpf(0.92f, 1.07f, depthNear) : 1.0f;
        float scale = critter.scale * depthScale;
        Mat4 model = Mat4::fromBasis(right * scale, up * scale, forward * scale, pos);

        glUniformMatrix4fv(critterModelLoc, 1, GL_FALSE, model.m);
        glUniform1f(critterPhaseLoc, critter.phase);
        if (critter.kind == 0) {
            glBindVertexArray(crabMesh_.vao);
            glDrawElements(GL_TRIANGLES, crabMesh_.count, GL_UNSIGNED_INT, nullptr);
        } else {
            glBindVertexArray(shrimpMesh_.vao);
            glDrawElements(GL_TRIANGLES, shrimpMesh_.count, GL_UNSIGNED_INT, nullptr);
        }
    }

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindVertexArray(0);
}

void Scene::DrawShadowBlobs(const Aquarium& aquarium, const Camera& camera, float time) {
    if (shadowQuad_.vao == 0) {
        return;
    }
    const float floorY = -3.6f;
    const float shadowY = floorY + 0.006f;
    Vec3 light = LightDirection();
    float invY = 1.0f / std::max(light.y, 0.15f);
    // Shadows are cast away from the light; the factor keeps the displacement
    // gentle so tall fish do not push their blob halfway across the tank.
    float offX = -light.x * invY * 0.55f;
    float offZ = -light.z * invY * 0.55f;

    shadowProgram_.use();
    UMat4(shadowProgram_, "uVp", camera.viewProj);
    glBindVertexArray(shadowQuad_.vao);

    auto blob = [&](const Vec3& anchor, float height, float radiusX, float radiusZ,
                    float yaw, float strength) {
        if (strength <= 0.004f) {
            return;
        }
        float h = std::max(0.0f, height);
        float spread = 1.0f + h * 0.14f;
        Vec3 center(anchor.x + offX * h, shadowY, anchor.z + offZ * h);
        Vec3 fwd(std::sin(yaw), 0.0f, std::cos(yaw));
        Vec3 rgt = normalize(cross(Vec3(0.0f, 1.0f, 0.0f), fwd));
        Mat4 model = Mat4::fromBasis(rgt * radiusX * spread, Vec3(0.0f, 1.0f, 0.0f),
                                     fwd * radiusZ * spread, center);
        UMat4(shadowProgram_, "uModel", model);
        U1f(shadowProgram_, "uStrength", strength);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, shadowQuad_.count);
    };

    // Fish, crab and shrimp now cast real depth-map shadows, so only the static
    // decor and the giant visitor keep their soft blobs here.

    // Ground critters: only the flat starfish still needs a blob; the walking
    // crab and the shrimp are in the shadow map.
    for (const CritterInstance& critter : critters_) {
        if (critter.kind == 2) {
            blob(critter.base, 0.0f, 0.36f * critter.scale, 0.36f * critter.scale,
                 critter.yaw, 0.26f);
        }
    }

    // Static decor: the anemone body and each coral cluster get a soft pad so
    // they sit on the sand instead of hovering above it.
    blob(Vec3(-2.95f, floorY, 0.90f), 0.0f, 1.02f, 0.88f, 0.35f, 0.30f);

    struct CoralShadow {
        Vec3 base;
        float height;
    };
    const CoralShadow coralShadows[] = {
        {{ 1.50f, 0.0f, -3.15f}, 1.75f},
        {{-0.85f, 0.0f, -2.45f}, 1.05f},
        {{-4.10f, 0.0f, -3.55f}, 1.50f},
        {{ 3.95f, 0.0f, -3.80f}, 1.30f},
        {{-6.60f, 0.0f, -3.60f}, 1.45f},
        {{ 7.05f, 0.0f, -3.70f}, 1.30f},
        {{-8.40f, 0.0f, -2.80f}, 1.10f},
        {{ 8.30f, 0.0f, -3.00f}, 1.20f},
    };
    for (const CoralShadow& coral : coralShadows) {
        blob(Vec3(coral.base.x, floorY, coral.base.z), 0.0f,
             coral.height * 0.34f, coral.height * 0.28f, 0.0f, 0.22f);
    }

    // The giant ray's silhouette is projected separately so it keeps the wing
    // outline instead of dissolving into a round blob. It lands on the open sand
    // in front of the reef, with a wide penumbra grounding the animal.
    {
        Vec3 pos;
        Vec3 forward;
        float bank;
        MantaPose(camera, time, pos, forward, bank);
        Vec3 center(pos.x, shadowY, kMantaShadowZ);
        blob(center, 0.0f, 2.85f, 1.70f, std::atan2(forward.x, forward.z), 0.15f);
    }
    DrawMantaShadow(camera, time);
}

void Scene::DrawMantaShadow(const Camera& camera, float time) {
    if (mantaMesh_.vao == 0) {
        return;
    }
    Vec3 pos;
    Vec3 forward;
    float bank;
    MantaPose(camera, time, pos, forward, bank);

    Vec3 right = normalize(cross(Vec3(0.0f, 1.0f, 0.0f), forward));
    Vec3 up = normalize(cross(forward, right));
    float ca = std::cos(bank);
    float sa = std::sin(bank);
    Vec3 bankedRight = right * ca + up * sa;
    Vec3 bankedUp = up * ca - right * sa;
    const float scale = 1.95f;
    Mat4 model = Mat4::fromBasis(bankedRight * scale, bankedUp * scale, forward * scale, pos);

    mantaShadowProgram_.use();
    UMat4(mantaShadowProgram_, "uModel", model);
    UMat4(mantaShadowProgram_, "uVp", camera.viewProj);
    U3f(mantaShadowProgram_, "uPose", pos);
    U2f(mantaShadowProgram_, "uSpanScale", 0.90f, 0.58f);
    U1f(mantaShadowProgram_, "uAnchorZ", kMantaShadowZ);
    U1f(mantaShadowProgram_, "uFloorY", -3.593f);
    U1f(mantaShadowProgram_, "uTime", time);
    U1f(mantaShadowProgram_, "uStrength", 0.22f);
    DrawMesh(mantaMesh_);
}

void Scene::DrawCritters(const Camera& camera, float time, float night) {
    if (critters_.empty()) {
        return;
    }
    critterProgram_.use();
    UMat4(critterProgram_, "uVp", camera.viewProj);
    U3f(critterProgram_, "uCamPos", camera.eye);
    U1f(critterProgram_, "uTime", time);
    U1f(critterProgram_, "uNight", night);
    U3f(critterProgram_, "uLightDir", LightDirection());
    U3f(critterProgram_, "uFogColor", FogColor(night));

    for (const CritterInstance& critter : critters_) {
        Vec3 pos = critter.base;
        float yaw = critter.yaw;
        if (critter.kind == 0) {
            // The crab wanders in both axes: a wide left/right sweep combined
            // with a slower depth sweep that carries it from the near glass to
            // the far sand. CrabPosition also bends the route around the
            // clownfish anemone on the lower-left.
            pos = CrabPosition(critter, time);
            Vec3 ahead = CrabPosition(critter, time + 0.06f);
            float dx = ahead.x - pos.x;
            float dz = ahead.z - pos.z;
            if (std::fabs(dx) + std::fabs(dz) > 1e-5f) {
                yaw = std::atan2(dx, dz);
            }
        } else if (critter.kind == 1) {
            // Shrimp trace small looping paths instead of idling in place.
            pos = ShrimpPosition(critter, time);
            Vec3 ahead = ShrimpPosition(critter, time + 0.05f);
            float dx = ahead.x - pos.x;
            float dz = ahead.z - pos.z;
            if (std::fabs(dx) + std::fabs(dz) > 1e-5f) {
                yaw = std::atan2(dx, dz);
            }
        }

        Vec3 forward(std::sin(yaw), 0.0f, std::cos(yaw));
        Vec3 right = normalize(cross(Vec3(0.0f, 1.0f, 0.0f), forward));
        Vec3 up = normalize(cross(forward, right));
        // Depth cues for the crab: perspective already shrinks distant points,
        // and a little extra scale plus water haze makes the near/far travel
        // read at a glance. Shrimp and starfish keep their fixed look.
        float depthNear = clampf((pos.z + 1.30f) / 2.70f, 0.0f, 1.0f);
        float depthScale = (critter.kind == 0) ? lerpf(0.92f, 1.07f, depthNear) : 1.0f;
        float depthFade = (critter.kind == 0) ? lerpf(0.26f, 0.02f, depthNear) : 0.0f;
        float scale = critter.scale * depthScale;
        Mat4 model = Mat4::fromBasis(right * scale, up * scale, forward * scale, pos);
        Mat3 normalMat = Mat3::fromColumns(right, up, forward);

        UMat4(critterProgram_, "uModel", model);
        UMat3(critterProgram_, "uNormalMat", normalMat);
        U1f(critterProgram_, "uPhase", critter.phase);
        U1f(critterProgram_, "uDepthFade", depthFade);
        U3f(critterProgram_, "uTint", critter.tint);
        if (critter.kind == 0) {
            DrawMesh(crabMesh_);
        } else if (critter.kind == 1) {
            DrawMesh(shrimpMesh_);
        } else {
            DrawMesh(starfishMesh_);
        }
    }
}

void Scene::DrawFish(const Aquarium& aquarium, const Camera& camera, float time, float night) {
    if (aquarium.Fishes().empty()) {
        return;
    }
    fishProgram_.use();
    glUniformMatrix4fv(fishLocs_.vp, 1, GL_FALSE, camera.viewProj.m);
    glUniform3f(fishLocs_.camPos, camera.eye.x, camera.eye.y, camera.eye.z);
    glUniform1f(fishLocs_.time, time);
    glUniform1f(fishLocs_.night, night);
    Vec3 light = LightDirection();
    glUniform3f(fishLocs_.lightDir, light.x, light.y, light.z);
    Vec3 fog = FogColor(night);
    glUniform3f(fishLocs_.fogColor, fog.x, fog.y, fog.z);
    glUniform1f(fishLocs_.ghost, 0.0f);
    glUniform1f(fishLocs_.ghostRim, 0.0f);

    glBindVertexArray(fishMesh_.vao);

    for (const Fish& fish : aquarium.Fishes()) {
        Vec3 forward = normalize(fish.vel);
        if (length2(forward) < 1e-4f) {
            forward = fish.forward;
        }
        Vec3 right = normalize(cross(Vec3(0.0f, 1.0f, 0.0f), forward));
        if (length2(right) < 1e-4f) {
            right = Vec3(1.0f, 0.0f, 0.0f);
        }
        Vec3 up = normalize(cross(forward, right));

        float ca = std::cos(fish.bank);
        float sa = std::sin(fish.bank);
        Vec3 bankedRight = right * ca + up * sa;
        Vec3 bankedUp = up * ca - right * sa;

        float scale = fish.meshScale;
        Mat4 model = Mat4::fromBasis(bankedRight * scale,
                                     bankedUp * (scale * fish.heightMul),
                                     forward * scale,
                                     fish.pos);
        Mat3 normalMatrix = Mat3::fromColumns(bankedRight / scale,
                                              bankedUp / (scale * fish.heightMul),
                                              forward / scale);

        glUniformMatrix4fv(fishLocs_.model, 1, GL_FALSE, model.m);
        glUniformMatrix3fv(fishLocs_.normalMat, 1, GL_FALSE, normalMatrix.m);
        glUniform3f(fishLocs_.baseColor, fish.colorBase.x, fish.colorBase.y, fish.colorBase.z);
        glUniform3f(fishLocs_.bellyColor, fish.colorBelly.x, fish.colorBelly.y, fish.colorBelly.z);
        glUniform3f(fishLocs_.accentColor, fish.colorAccent.x, fish.colorAccent.y, fish.colorAccent.z);
        glUniform3f(fishLocs_.finColor, fish.colorFin.x, fish.colorFin.y, fish.colorFin.z);
        glUniform1f(fishLocs_.pattern, static_cast<float>(GetSpecies(fish.species).pattern));
        glUniform1f(fishLocs_.glow, fish.glow);
        glUniform1f(fishLocs_.phase, fish.phase);
        glUniform1f(fishLocs_.speed, fish.speed01);
        glUniform1f(fishLocs_.wiggle, 0.052f);

        glDrawElements(GL_TRIANGLES, fishMesh_.count, GL_UNSIGNED_INT, nullptr);
    }
}

void Scene::DrawManta(const Camera& camera, float time, float night) {
    if (mantaMesh_.vao == 0) {
        return;
    }
    Vec3 pos;
    Vec3 forward;
    float bank;
    MantaPose(camera, time, pos, forward, bank);

    Vec3 right = normalize(cross(Vec3(0.0f, 1.0f, 0.0f), forward));
    Vec3 up = normalize(cross(forward, right));
    float ca = std::cos(bank);
    float sa = std::sin(bank);
    Vec3 bankedRight = right * ca + up * sa;
    Vec3 bankedUp = up * ca - right * sa;
    const float scale = 1.95f;
    Mat4 model = Mat4::fromBasis(bankedRight * scale, bankedUp * scale, forward * scale, pos);
    Mat3 normalMat = Mat3::fromColumns(bankedRight, bankedUp, forward);

    mantaProgram_.use();
    UMat4(mantaProgram_, "uModel", model);
    UMat3(mantaProgram_, "uNormalMat", normalMat);
    UMat4(mantaProgram_, "uVp", camera.viewProj);
    U3f(mantaProgram_, "uCamPos", camera.eye);
    U1f(mantaProgram_, "uTime", time);
    U1f(mantaProgram_, "uNight", night);
    U3f(mantaProgram_, "uLightDir", LightDirection());
    U3f(mantaProgram_, "uFogColor", FogColor(night));
    DrawMesh(mantaMesh_);
}

void Scene::UpdateVisitors(float time) {
    visitors_.erase(std::remove_if(visitors_.begin(), visitors_.end(),
                                   [time](const Visitor& visitor) {
                                       return time > visitor.start + visitor.duration;
                                   }),
                    visitors_.end());

    if (time < nextVisitorTime_) {
        return;
    }
    nextVisitorTime_ = time + visitorRng_.range(20.0f, 34.0f);
    if (!visitors_.empty()) {
        return;
    }

    Visitor visitor;
    visitor.dir = visitorRng_.next() < 0.5f ? 1.0f : -1.0f;
    visitor.speed = visitorRng_.range(1.5f, 2.1f);
    visitor.start = time;
    visitor.duration = 32.0f / visitor.speed;
    visitor.y = visitorRng_.range(1.2f, 2.5f);
    // The giant stays deep in the haze, well behind the reef, so it reads as a
    // blurred silhouette instead of a foreground prop.
    visitor.z = visitorRng_.range(-13.4f, -11.8f);
    visitor.scale = visitorRng_.range(3.0f, 3.6f);
    visitor.phase = visitorRng_.range(0.0f, 2.0f * PI);
    visitors_.push_back(visitor);

    OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                 "Large visitor fish enters from the %{public}s",
                 visitor.dir > 0.0f ? "left" : "right");
}

void Scene::DrawVisitors(const Camera& camera, float time, float night) {
    if (visitors_.empty()) {
        return;
    }

    // The visiting giant lives deep in the haze, so it is never shaded: it is a
    // flat silhouette smeared with a small camera-plane kernel. The taps are
    // cheap (the fish mesh is only ~700 triangles). Keep the kernel tight: a
    // wide disc dilates the body until the whole animal turns into an
    // undifferentiated oval, which reads as a stain rather than a distant fish.
    Vec3 viewDir = normalize(camera.target - camera.eye);
    Vec3 camRight = normalize(cross(viewDir, Vec3(0.0f, 1.0f, 0.0f)));
    if (length2(camRight) < 1e-4f) {
        camRight = Vec3(1.0f, 0.0f, 0.0f);
    }
    Vec3 camUp = normalize(cross(camRight, viewDir));

    const int kTaps = 41;

    Vec3 fog = FogColor(night);
    // Day: a soft shade darker than the water it hangs in, light enough that a
    // bright shaft behind it does not turn the body into a black cut-out. Night:
    // the water is nearly black, so the ghost has to lift a touch instead.
    Vec3 ghostDay = fog * 0.34f + Vec3(0.002f, 0.006f, 0.008f);
    Vec3 ghostNight = fog * 3.00f + Vec3(0.004f, 0.010f, 0.014f);
    Vec3 ghostColor = lerp(ghostDay, ghostNight, night);
    // A faint scattering rim traces the outline, so the far body still reads as
    // a fish and not a blur.
    Vec3 rimColor = lerp(fog * 2.60f + Vec3(0.010f, 0.020f, 0.022f),
                         Vec3(0.070f, 0.100f, 0.130f), night);

    fishProgram_.use();
    glUniformMatrix4fv(fishLocs_.vp, 1, GL_FALSE, camera.viewProj.m);
    glUniform3f(fishLocs_.camPos, camera.eye.x, camera.eye.y, camera.eye.z);
    glUniform1f(fishLocs_.time, time);
    glUniform1f(fishLocs_.night, night);
    Vec3 light = LightDirection();
    glUniform3f(fishLocs_.lightDir, light.x, light.y, light.z);
    glUniform3f(fishLocs_.fogColor, fog.x, fog.y, fog.z);
    glUniform3f(fishLocs_.ghostColor, ghostColor.x, ghostColor.y, ghostColor.z);
    glUniform1f(fishLocs_.ghostRim, lerpf(0.60f, 0.85f, night));
    glUniform3f(fishLocs_.ghostRimColor, rimColor.x, rimColor.y, rimColor.z);
    glUniform1f(fishLocs_.glow, 0.0f);
    glUniform1f(fishLocs_.speed, 0.25f);
    glUniform1f(fishLocs_.wiggle, 0.018f);
    glUniform1f(fishLocs_.pattern, 0.0f);

    glBindVertexArray(fishMesh_.vao);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    for (const Visitor& visitor : visitors_) {
        float age = time - visitor.start;
        float x = (visitor.dir > 0.0f ? -15.0f : 15.0f) + visitor.dir * age * visitor.speed;
        Vec3 pos(x, visitor.y + std::sin(time * 0.6f + visitor.phase) * 0.08f, visitor.z);
        Vec3 forward(visitor.dir, 0.0f, 0.0f);
        Vec3 right = normalize(cross(Vec3(0.0f, 1.0f, 0.0f), forward));
        Vec3 up = normalize(cross(forward, right));
        float scale = visitor.scale;

        // Slow breathing alpha plus a soft fade at the ends of the sweep, so the
        // giant surfaces out of the haze and dissolves again instead of popping
        // in at the edge of the tank.
        float breathe = 0.5f + 0.5f * std::sin(time * 0.45f + visitor.phase * 1.7f);
        float target = (0.30f + 0.18f * breathe * breathe) * lerpf(0.85f, 1.0f, night);
        target *= smoothstepf(16.0f, 13.0f, std::fabs(x));
        if (target < 0.002f) {
            continue;
        }
        // Solve the per-tap alpha so the overlapped core lands near `target`.
        float tapAlpha = 1.0f - std::pow(1.0f - std::min(target, 0.92f), 1.0f / static_cast<float>(kTaps));
        // Tight kernel: just enough to soften the silhouette into haze. A wide
        // disc dilates the body until the whole animal reads as an oval stain.
        float blur = 0.048f * scale;

        glUniform1f(fishLocs_.phase, visitor.phase);
        glUniform1f(fishLocs_.ghost, tapAlpha);
        Mat3 normalMatrix = Mat3::fromColumns(right, up, forward);
        glUniformMatrix3fv(fishLocs_.normalMat, 1, GL_FALSE, normalMatrix.m);

        for (int i = 0; i < kTaps; ++i) {
            // Sunflower disc: even coverage without a visible tap lattice.
            float ang = static_cast<float>(i) * 2.39996f + visitor.phase;
            float rad = std::sqrt((static_cast<float>(i) + 0.5f) / static_cast<float>(kTaps)) * blur;
            Vec3 p = pos + camRight * (std::cos(ang) * rad) + camUp * (std::sin(ang) * rad);
            Mat4 model = Mat4::fromBasis(right * scale, up * scale, forward * scale, p);
            glUniformMatrix4fv(fishLocs_.model, 1, GL_FALSE, model.m);
            glDrawElements(GL_TRIANGLES, fishMesh_.count, GL_UNSIGNED_INT, nullptr);
        }
    }

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void Scene::DrawBubbles(const Camera& camera, float time, float night, int width, int height) {
    bubbleProgram_.use();
    UMat4(bubbleProgram_, "uVp", camera.viewProj);
    U3f(bubbleProgram_, "uCamPos", camera.eye);
    U1f(bubbleProgram_, "uTime", time);
    U1f(bubbleProgram_, "uNight", night);
    U2f(bubbleProgram_, "uResolution", static_cast<float>(width), static_cast<float>(height));

    // The lens pass samples last frame's resolved scene. Waiting for a resolve
    // of the current frame is not possible mid-render, and the fixed camera
    // makes the one-frame-old image line up with the background. One draw with
    // premultiplied alpha carries both the lens and the additive rim.
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneTexture_);
    glUniform1i(glGetUniformLocation(bubbleProgram_.id, "uScene"), 0);

    glBindVertexArray(bubbleQuad_.vao);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 48);
    glBlendFunc(GL_ONE, GL_ONE);
}

void Scene::DrawForeground(const Camera& camera, float time, float night) {
    foregroundProgram_.use();
    UMat4(foregroundProgram_, "uVp", camera.viewProj);
    U1f(foregroundProgram_, "uTime", time);
    U1f(foregroundProgram_, "uNight", night);
    DrawMesh(foregroundMesh_);
}

void Scene::DrawParticles(Aquarium& aquarium, const Camera& camera, float time, float night, int height) {
    particleScratch_.clear();

    for (const Plankton& p : plankton_) {
        float t = time * 0.22f + p.phase;
        Vec3 pos = p.base + Vec3(std::sin(t * 0.7f) * 0.35f,
                                 std::sin(t * 0.51f + 1.3f) * 0.22f,
                                 std::cos(t * 0.63f) * 0.28f);
        float pulse = 0.55f + 0.45f * std::sin(t * 1.7f + p.phase);
        Vec3 color = lerp(Vec3(0.16f, 0.34f, 0.34f), Vec3(0.30f, 0.85f, 1.0f), night) * (0.35f + 0.5f * pulse);
        color = color * p.tint;
        float size = p.size * (0.85f + 0.35f * night);
        particleScratch_.push_back(pos.x);
        particleScratch_.push_back(pos.y);
        particleScratch_.push_back(pos.z);
        particleScratch_.push_back(size);
        particleScratch_.push_back(color.x);
        particleScratch_.push_back(color.y);
        particleScratch_.push_back(color.z);
    }

    // Marine snow: a steady, pale drift that wraps over an 8 m column. No
    // pulsing, so it reads as suspended detritus rather than bioluminescence.
    for (const Plankton& s : snow_) {
        constexpr float span = 8.6f;
        float fall = std::fmod(time * 0.058f + s.phase, span);
        float y = 4.9f - fall;
        float x = s.base.x + std::sin(time * 0.19f + s.phase * 1.7f) * 0.11f;
        float z = s.base.z + std::cos(time * 0.15f + s.phase) * 0.09f;
        Vec3 color = lerp(Vec3(0.32f, 0.37f, 0.35f), Vec3(0.30f, 0.46f, 0.60f), night)
                   * (0.55f + 0.45f * s.tint);
        float size = s.size * (0.9f + 0.3f * night);
        particleScratch_.push_back(x);
        particleScratch_.push_back(y);
        particleScratch_.push_back(z);
        particleScratch_.push_back(size);
        particleScratch_.push_back(color.x);
        particleScratch_.push_back(color.y);
        particleScratch_.push_back(color.z);
    }

    for (const Pellet& pellet : aquarium.Pellets()) {
        float wobble = std::sin(time * 2.0f + pellet.phase);
        Vec3 color(1.35f, 0.86f, 0.34f);
        color = color * (0.82f + 0.18f * wobble);
        particleScratch_.push_back(pellet.pos.x);
        particleScratch_.push_back(pellet.pos.y);
        particleScratch_.push_back(pellet.pos.z);
        particleScratch_.push_back(0.088f);
        particleScratch_.push_back(color.x);
        particleScratch_.push_back(color.y);
        particleScratch_.push_back(color.z);
    }

    GLsizei count = static_cast<GLsizei>(particleScratch_.size() / 7);
    if (count <= 0) {
        return;
    }
    if (count > particleCapacity_) {
        count = particleCapacity_;
    }

    particleProgram_.use();
    UMat4(particleProgram_, "uVp", camera.viewProj);
    float pointScale = static_cast<float>(height) * 0.5f / std::tan(camera.fovY * 0.5f);
    U1f(particleProgram_, "uPointScale", pointScale);

    glBindBuffer(GL_ARRAY_BUFFER, particleVbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(count) * 7 * sizeof(float),
                    particleScratch_.data());
    glBindVertexArray(particleVao_);
    glDrawArrays(GL_POINTS, 0, count);
}

void Scene::DrawSSAO(int width, int height, const Camera& camera) {
    if (aoFbo_ == 0) {
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, aoFbo_);
    glViewport(0, 0, aoWidth_, aoHeight_);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glBindVertexArray(emptyVao_.vao);

    ssaoProgram_.use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneDepth_);
    glUniform1i(glGetUniformLocation(ssaoProgram_.id, "uDepth"), 0);
    U2f(ssaoProgram_, "uTexel", 1.0f / static_cast<float>(aoWidth_),
        1.0f / static_cast<float>(aoHeight_));
    U4f(ssaoProgram_, "uProj", std::tan(camera.fovY * 0.5f), camera.aspect,
        0.1f, 70.0f);
    U1f(ssaoProgram_, "uRadius", 8.0f);
    U1f(ssaoProgram_, "uRange", 0.55f);
    U1f(ssaoProgram_, "uThickness", 0.50f);
    U1f(ssaoProgram_, "uStrength", 1.45f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void Scene::DrawShafts(int width, int height, const Camera& camera, float time, float night) {
    (void)width;
    (void)height;
    if (shaftFbo_ == 0) {
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, shaftFbo_);
    glViewport(0, 0, shaftWidth_, shaftHeight_);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glBindVertexArray(emptyVao_.vao);

    shaftProgram_.use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneDepth_);
    glUniform1i(glGetUniformLocation(shaftProgram_.id, "uDepth"), 0);
    UMat4(shaftProgram_, "uInvViewProj", inverse(camera.viewProj));
    U3f(shaftProgram_, "uCamPos", camera.eye);
    U4f(shaftProgram_, "uProj", std::tan(camera.fovY * 0.5f), camera.aspect,
        0.1f, 70.0f);
    U3f(shaftProgram_, "uLightDir", LightDirection());
    U1f(shaftProgram_, "uFogBaseY", -3.6f);
    U1f(shaftProgram_, "uTime", time);
    U1f(shaftProgram_, "uNight", night);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void Scene::DrawPost(int width, int height, float time, float night, const Camera& camera) {
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glBindVertexArray(emptyVao_.vao);

    // Level 0 is extracted straight from the resolved scene at half res; the
    // smaller levels are box-filtered down from the blurred level above them.
    int lw = bloomWidth_[0];
    int lh = bloomHeight_[0];
    glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[0]);
    glViewport(0, 0, lw, lh);
    brightProgram_.use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneTexture_);
    glUniform1i(glGetUniformLocation(brightProgram_.id, "uTex"), 0);
    U2f(brightProgram_, "uTexel", 1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height));
    float threshold = lerpf(0.92f, 0.62f, night);
    U1f(brightProgram_, "uThreshold", threshold);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    blurProgram_.use();
    glUniform1i(glGetUniformLocation(blurProgram_.id, "uTex"), 0);

    for (int level = 0; level < kBloomLevels; ++level) {
        lw = bloomWidth_[level];
        lh = bloomHeight_[level];

        if (level > 0) {
            // Seed this level from the (already blurred) level above it.
            downsampleProgram_.use();
            glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[level]);
            glViewport(0, 0, lw, lh);
            glBindTexture(GL_TEXTURE_2D, bloomTexture_[level - 1]);
            glUniform1i(glGetUniformLocation(downsampleProgram_.id, "uTex"), 0);
            U2f(downsampleProgram_, "uTexel",
                1.0f / static_cast<float>(bloomWidth_[level - 1]),
                1.0f / static_cast<float>(bloomHeight_[level - 1]));
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }

        // Separable Gaussian on this level's own texel grid, so the bloom
        // radius measured in screen pixels doubles with every step down.
        blurProgram_.use();
        glUniform1i(glGetUniformLocation(blurProgram_.id, "uTex"), 0);
        glBindFramebuffer(GL_FRAMEBUFFER, bloomTempFbo_[level]);
        glViewport(0, 0, lw, lh);
        glBindTexture(GL_TEXTURE_2D, bloomTexture_[level]);
        U2f(blurProgram_, "uDirection", 1.0f / static_cast<float>(lw), 0.0f);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[level]);
        glViewport(0, 0, lw, lh);
        glBindTexture(GL_TEXTURE_2D, bloomTempTexture_[level]);
        U2f(blurProgram_, "uDirection", 0.0f, 1.0f / static_cast<float>(lh));
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
    compositeProgram_.use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneTexture_);
    glUniform1i(glGetUniformLocation(compositeProgram_.id, "uScene"), 0);
    for (int level = 0; level < kBloomLevels; ++level) {
        glActiveTexture(GL_TEXTURE1 + level);
        glBindTexture(GL_TEXTURE_2D, bloomTexture_[level]);
        char name[16] = "uBloom0";
        name[6] = static_cast<char>('0' + level);
        glUniform1i(glGetUniformLocation(compositeProgram_.id, name), 1 + level);
    }
    glActiveTexture(GL_TEXTURE0);
    U2f(compositeProgram_, "uResolution", static_cast<float>(width), static_cast<float>(height));
    U1f(compositeProgram_, "uTime", time);
    U1f(compositeProgram_, "uNight", night);
    U1f(compositeProgram_, "uBloomStrength", 0.34f + 0.30f * night);

    // Height fog needs the scene distance per pixel, so the resolved depth
    // texture rides along on its own unit and the inverse view-projection
    // rebuilds the world position from the depth sample.
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, sceneDepth_);
    glUniform1i(glGetUniformLocation(compositeProgram_.id, "uDepth"), 5);
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, aoTexture_);
    glUniform1i(glGetUniformLocation(compositeProgram_.id, "uAo"), 6);
    glActiveTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_2D, shaftTexture_);
    glUniform1i(glGetUniformLocation(compositeProgram_.id, "uShaft"), 7);
    glActiveTexture(GL_TEXTURE0);
    UMat4(compositeProgram_, "uInvViewProj", inverse(camera.viewProj));
    U3f(compositeProgram_, "uCamPos", camera.eye);
    U2f(compositeProgram_, "uAoSize", 1.0f / static_cast<float>(aoWidth_),
        1.0f / static_cast<float>(aoHeight_));
    U1f(compositeProgram_, "uAoStrength", 1.0f);
    U1f(compositeProgram_, "uShaftStrength", lerpf(0.62f, 0.34f, night));
    U4f(compositeProgram_, "uProj", std::tan(camera.fovY * 0.5f), camera.aspect,
        0.1f, 70.0f);
    U3f(compositeProgram_, "uFogTint", FogColor(night) * 1.00f);
    U1f(compositeProgram_, "uFogDensity", 0.070f);
    U1f(compositeProgram_, "uFogBaseY", -3.6f);
    U1f(compositeProgram_, "uFogHeight", 2.4f);
    U1f(compositeProgram_, "uFogAmount", lerpf(0.85f, 0.70f, night));
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
}

} // namespace aq
