#pragma once

#include <algorithm>
#include <cmath>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "fuview/Mesh.h"

namespace fu93::fuview {

// Orbits a target point; yaw/pitch in degrees.
struct OrbitCamera {
    glm::vec3 target{0.f};
    float distance = 10.f;
    float yaw = 35.f;
    float pitch = 18.f;
    float fovY = 45.f;
    float sceneRadius = 5.f;

    void frame(const Bounds &b) {
        const Vec3 c = b.center();
        target = {c.x, c.y, c.z};
        sceneRadius = std::max(b.radius(), 0.01f);
        // The bounding-box sphere overestimates flat shapes like aircraft; frame a bit tighter.
        distance = sceneRadius / std::tan(glm::radians(fovY) * 0.5f) * 0.8f;
    }

    void rotate(float dyaw, float dpitch) {
        yaw = std::fmod(yaw + dyaw, 360.f);
        pitch = std::clamp(pitch + dpitch, -89.f, 89.f);
    }

    void zoom(float factor) { distance = std::clamp(distance * factor, sceneRadius * 0.05f, sceneRadius * 50.f); }

    glm::vec3 eye() const {
        const float y = glm::radians(yaw), p = glm::radians(pitch);
        return target + distance * glm::vec3(std::cos(p) * std::sin(y), std::sin(p), std::cos(p) * std::cos(y));
    }

    glm::mat4 view() const { return glm::lookAt(eye(), target, glm::vec3(0, 1, 0)); }

    glm::mat4 projection(float aspect) const {
        const float nearPlane = std::max(distance - sceneRadius * 1.5f, distance * 0.01f);
        const float farPlane = distance + sceneRadius * 3.f;
        return glm::perspective(glm::radians(fovY), aspect, nearPlane, farPlane);
    }
};

} // namespace fu93::fuview
