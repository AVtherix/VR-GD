#pragma once

#include <Geode/Geode.hpp>
#include <string>
#include <vector>

enum class VrSceneMode {
    Menu,
    Editor,
    ClassicPlay,
    PlatformerPlay
};

struct FloatingButton {
    std::string id;
    std::string label;
    // Normalized yaw/pitch center and half-size in radians relative to forward
    float yaw = 0.0f;
    float pitch = 0.0f;
    float halfW = 0.09f;
    float halfH = 0.045f;
    bool active = false;
};

struct GazeHit {
    bool onScreen = false;
    float u = 0.5f; // 0..1 left to right on curved screen
    float v = 0.5f; // 0..1 top to bottom on curved screen
    int buttonIndex = -1;
};

class GazeInput {
public:
    static GazeInput& get();

    VrSceneMode detectSceneMode() const;
    std::vector<FloatingButton> buildButtons(VrSceneMode mode) const;

    GazeHit raycast(float yaw, float pitch, const std::vector<FloatingButton>& buttons);
    void onTriggerDown(float yaw, float pitch);
    void onTriggerMove(float yaw, float pitch);
    void onTriggerUp(float yaw, float pitch);
    void updateMotionJump(bool isClassicLevel);

    bool isMotionJumpEnabled() const { return m_motionJumpEnabled; }
    void toggleMotionJump();
    bool isHoveringTarget() const { return m_hovering; }

private:
    GazeInput();

    bool m_motionJumpEnabled = false;
    bool m_hovering = false;
    bool m_draggingScreen = false;
    bool m_holdingJump = false;
    bool m_pitchWasHolding = false;

    float m_lastYaw = 0.0f;
    float m_lastPitch = 0.0f;
    cocos2d::CCTouch* m_fakeTouch = nullptr;
};
