#pragma once

#include <android/sensor.h>
#include <array>

struct HeadPose {
    // Unit quaternion (x, y, z, w) representing head orientation
    std::array<float, 4> quat{0.0f, 0.0f, 0.0f, 1.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    float roll = 0.0f;
};

class VrSensors {
public:
    static VrSensors& get();

    void start();
    void stop();
    void poll(bool motionJumpEnabled, bool isClassicLevel);
    void recenter();
    void resetMotionJump();

    HeadPose pose() const { return m_pose; }
    bool consumeMotionJumpPress();
    bool consumeMotionJumpRelease();
    bool isPitchHolding() const { return m_pitchHolding; }

private:
    VrSensors() = default;

    ASensorManager* m_manager = nullptr;
    ASensorEventQueue* m_queue = nullptr;
    const ASensor* m_rotSensor = nullptr;
    const ASensor* m_accelSensor = nullptr;

    HeadPose m_pose;
    float m_yawOffset = 0.0f;
    float m_pitchOffset = 0.0f;

    float m_gravityUp = 9.81f;
    bool m_motionJumping = false;
    bool m_pitchHolding = false;
    bool m_pendingPress = false;
    bool m_pendingRelease = false;
    int64_t m_lastTriggerNs = 0;
};
