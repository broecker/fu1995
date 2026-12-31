#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "fu/Mesh.h"

namespace fu {

// Orbits a target point; yaw/pitch in degrees.
struct OrbitCamera {
  // Where in the scene the camera's coordinates start: target, pose->eye and
  // eye() are measured from here. Close to the eye in a large area, where a
  // float is too coarse for a cockpit around it (2 mm at 16 km). In whole
  // units, which a float holds exactly.
  glm::vec3 origin{0.f};
  glm::vec3 target{0.f};
  float distance = 10.f;
  float yaw = 35.f;
  float pitch = 18.f;
  float fovY = 45.f;
  float sceneRadius = 5.f;
  float viewRange = 0.f; // if set, see at least this far beyond the target

  // A first-person camera: when set, it replaces the orbit. axes are the
  // camera's right, up and back (it looks along -back) in world space.
  struct Pose {
    glm::vec3 eye{0.f};
    glm::mat3 axes{1.f};
    float fovY = 70.f;
    float nearPlane = 0.5f, farPlane = 1000.f;
    // The cockpit pass: a separate depth range for the model around the eye.
    float cockpitNear = 0.02f, cockpitFar = 30.f;
  };
  std::optional<Pose> pose;

  // Centres the box and picks the distance at which all its corners stay in
  // view while orbiting at the current pitch (sampled every 15 degrees of yaw).
  void frame(const Bounds &b, float aspect) {
    target = b.center();
    sceneRadius = std::max(b.radius(), 0.01f);
    const float tanV = std::tan(glm::radians(fovY) * 0.5f),
                tanH = tanV * aspect;
    const float savedYaw = yaw;
    float needed = 0.f;
    for (int step = 0; step < 24; ++step) {
      yaw = step * 15.f;
      const glm::vec3 back =
          glm::normalize(eye() - target); // from target toward the eye
      const glm::vec3 right =
          glm::normalize(glm::cross(glm::vec3(0, 1, 0), back));
      const glm::vec3 up = glm::cross(back, right);
      for (int k = 0; k < 8; ++k) {
        const glm::vec3 p =
            glm::vec3(k & 1 ? b.max.x : b.min.x, k & 2 ? b.max.y : b.min.y,
                      k & 4 ? b.max.z : b.min.z) -
            target;
        const float toward =
            glm::dot(p, back); // how far the corner sticks out toward the eye
        needed = std::max({needed, toward + std::abs(glm::dot(p, right)) / tanH,
                           toward + std::abs(glm::dot(p, up)) / tanV});
      }
    }
    yaw = savedYaw;
    distance = std::max(needed * 1.04f, sceneRadius * 0.1f);
  }

  void rotate(float dyaw, float dpitch) {
    yaw = std::fmod(yaw + dyaw, 360.f);
    pitch = std::clamp(pitch + dpitch, -89.f, 89.f);
  }

  // Close enough to skim over a terrain area, far enough to see all of it.
  void zoom(float factor) {
    distance =
        std::clamp(distance * factor, sceneRadius * 0.002f, sceneRadius * 50.f);
  }

  glm::vec3 eye() const {
    if (pose) return pose->eye;
    const float y = glm::radians(yaw), p = glm::radians(pitch);
    return target + distance * glm::vec3(std::cos(p) * std::sin(y), std::sin(p),
                                         std::cos(p) * std::cos(y));
  }

  glm::mat4 view() const {
    if (pose) {
      glm::mat4 world(pose->axes);
      world[3] = glm::vec4(pose->eye, 1.f);
      return glm::inverse(world);
    }
    return glm::lookAt(eye(), target, glm::vec3(0, 1, 0));
  }

  glm::mat4 projection(float aspect) const {
    if (pose)
      return glm::perspective(glm::radians(pose->fovY), aspect, pose->nearPlane,
                              pose->farPlane);
    const float nearPlane =
        std::max(distance - sceneRadius * 1.5f, distance * 0.01f);
    const float farPlane = distance + std::max(sceneRadius * 3.f, viewRange);
    return glm::perspective(glm::radians(fovY), aspect, nearPlane, farPlane);
  }

  // The projection for the cockpit pass (only with a pose).
  glm::mat4 cockpitProjection(float aspect) const {
    return glm::perspective(glm::radians(pose ? pose->fovY : fovY), aspect,
                            pose ? pose->cockpitNear : 0.02f,
                            pose ? pose->cockpitFar : 30.f);
  }
};

} // namespace fu
