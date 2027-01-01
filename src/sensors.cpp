#include "sensors.hpp"
#include <android/looper.h>
#include <algorithm>
#include <cmath>

namespace {
    constexpr float kTriggerThreshold = 2.5f;
    constexpr float kReleaseThreshold = 0.8f;
    constexpr int64_t kCooldownNs = 120'000'000;
    constexpr float kShipPitchHoldRad = 0.28f;

    float wrapAngle(float a) {
        constexpr float kPi = 3.14159265f;
        while (a > kPi) a -= 2.0f * kPi;
        while (a < -kPi) a += 2.0f * kPi;
        return a;
    }
}

VrSensors& VrSensors::get() {
    static VrSensors instance;
    return instance;
}

void VrSensors::start() {
    if (m_queue) return;

    m_manager = ASensorManager_getInstance();
    if (!m_manager) return;

    ALooper* looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    m_queue = ASensorManager_createEventQueue(m_manager, looper, ALOOPER_POLL_CALLBACK, nullptr, nullptr);
    if (!m_queue) return;

    m_rotSensor = ASensorManager_getDefaultSensor(m_manager, ASENSOR_TYPE_ROTATION_VECTOR);
    if (m_rotSensor) {
        ASensorEventQueue_enableSensor(m_queue, m_rotSensor);
        ASensorEventQueue_setEventRate(m_queue, m_rotSensor, 16'666);
    }

    m_accelSensor = ASensorManager_getDefaultSensor(m_manager, ASENSOR_TYPE_ACCELEROMETER);
    if (m_accelSensor) {
        ASensorEventQueue_enableSensor(m_queue, m_accelSensor);
        ASensorEventQueue_setEventRate(m_queue, m_accelSensor, 16'666);
    }
}

void VrSensors::stop() {
    if (!m_queue || !m_manager) return;
    if (m_rotSensor) ASensorEventQueue_disableSensor(m_queue, m_rotSensor);
    if (m_accelSensor) ASensorEventQueue_disableSensor(m_queue, m_accelSensor);
    ASensorManager_destroyEventQueue(m_manager, m_queue);
    m_queue = nullptr;
}

void VrSensors::recenter() {
    m_yawOffset = wrapAngle(m_pose.yaw + m_yawOffset);
}

void VrSensors::resetMotionJump() {
    m_motionJumping = false;
    m_pitchHolding = false;
    m_pendingPress = false;
    m_pendingRelease = false;
    m_lastTriggerNs = 0;
}

bool VrSensors::consumeMotionJumpPress() {
    bool v = m_pendingPress;
    m_pendingPress = false;
    return v;
}

bool VrSensors::consumeMotionJumpRelease() {
    bool v = m_pendingRelease;
    m_pendingRelease = false;
    return v;
}

void VrSensors::poll(bool motionJumpEnabled, bool isClassicLevel) {
    if (!m_queue) start();
    if (!m_queue) return;

    ASensorEvent event;
    while (ASensorEventQueue_getEvents(m_queue, &event, 1) > 0) {
        if (event.type == ASENSOR_TYPE_ROTATION_VECTOR) {
            float qx = event.data[0];
            float qy = event.data[1];
            float qz = event.data[2];
            float qw = std::sqrt(std::max(0.0f, 1.0f - (qx * qx + qy * qy + qz * qz)));
            m_pose.quat = {qx, qy, qz, qw};

            // Back of the phone (device -Z) rotated into world space = where your eyes look
            float fx = -2.0f * (qx * qz + qw * qy);
            float fy = -2.0f * (qy * qz - qw * qx);
            float fz = -(1.0f - 2.0f * (qx * qx + qy * qy));

            // Turn left -> negative yaw, turn right -> positive yaw
            float rawYaw = -std::atan2(fx, fy);
            // Look up -> positive pitch, look down -> negative pitch (works in landscape VR)
            float pitch = std::asin(std::clamp(fz, -1.0f, 1.0f));

            m_pose.yaw = wrapAngle(rawYaw - m_yawOffset);
            m_pose.pitch = pitch;
            m_pose.roll = 0.0f;
        } else if (event.type == ASENSOR_TYPE_ACCELEROMETER && motionJumpEnabled && isClassicLevel) {
            auto [qx, qy, qz, qw] = m_pose.quat;
            float ax = event.acceleration.x;
            float ay = event.acceleration.y;
            float az = event.acceleration.z;

            float rawUp =
                2.0f * (qx * qz - qw * qy) * ax +
                2.0f * (qy * qz + qw * qx) * ay +
                (1.0f - 2.0f * (qx * qx + qy * qy)) * az;

            m_gravityUp = 0.9f * m_gravityUp + 0.1f * rawUp;
            float verticalImpulse = rawUp - m_gravityUp;

            if (!m_motionJumping && verticalImpulse > kTriggerThreshold &&
                (event.timestamp - m_lastTriggerNs) > kCooldownNs) {
                m_motionJumping = true;
                m_pendingPress = true;
                m_lastTriggerNs = event.timestamp;
            } else if (m_motionJumping && verticalImpulse < kReleaseThreshold) {
                m_motionJumping = false;
                m_pendingRelease = true;
            }

            m_pitchHolding = (m_pose.pitch > kShipPitchHoldRad);
        }
    }
}
