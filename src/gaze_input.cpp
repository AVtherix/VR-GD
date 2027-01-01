#include "gaze_input.hpp"
#include "sensors.hpp"
#include <algorithm>
#include <cmath>

using namespace geode::prelude;

namespace {
    // Exact match to stereo_renderer.cpp so the dot clicks dead-center on every button
    constexpr float kScreenHalfYaw = 0.88f;
    constexpr float kScreenHalfPitch = 0.34f;
    constexpr float kCurveStrength = 0.10f;
    // Small magnet padding around floating buttons so you don't have to pixel-hunt
    constexpr float kButtonPad = 0.025f;
    constexpr float kEditorDeadzoneRad = 0.002618f;

    void callEditorMode(EditorUI* ui, int tag) {
        auto* dummy = CCNode::create();
        dummy->setTag(tag);
        ui->toggleMode(dummy);
    }
}

GazeInput::GazeInput() {
    m_motionJumpEnabled = Mod::get()->getSavedValue<bool>("motion-jump", false);
}

GazeInput& GazeInput::get() {
    static GazeInput instance;
    return instance;
}

VrSceneMode GazeInput::detectSceneMode() const {
    if (auto* play = PlayLayer::get()) {
        if (play->m_level && play->m_level->isPlatformer()) {
            return VrSceneMode::PlatformerPlay;
        }
        return VrSceneMode::ClassicPlay;
    }
    if (LevelEditorLayer::get()) {
        return VrSceneMode::Editor;
    }
    return VrSceneMode::Menu;
}

std::vector<FloatingButton> GazeInput::buildButtons(VrSceneMode mode) const {
    std::vector<FloatingButton> out;
    if (mode == VrSceneMode::ClassicPlay) {
        out.push_back({"jump", "JUMP", -0.18f, -0.44f, 0.14f, 0.055f, m_holdingJump});
        out.push_back({
            "motion_toggle",
            m_motionJumpEnabled ? "MOTION: ON" : "MOTION: OFF",
            0.18f, -0.44f, 0.15f, 0.055f, m_motionJumpEnabled
        });
    } else if (mode == VrSceneMode::Editor) {
        const char* ids[] = {"build", "edit", "delete", "swipe", "rotate", "zoom_in", "zoom_out", "playtest"};
        const char* labels[] = {"BUILD", "EDIT", "DEL", "SWIPE", "ROT", "Z+", "Z-", "TEST"};
        constexpr int kCount = 8;
        for (int i = 0; i < kCount; ++i) {
            float yaw = -0.63f + i * 0.18f;
            out.push_back({ids[i], labels[i], yaw, -0.44f, 0.08f, 0.045f, false});
        }
    }
    return out;
}

GazeHit GazeInput::raycast(float yaw, float pitch, const std::vector<FloatingButton>& buttons) {
    GazeHit hit;

    for (size_t i = 0; i < buttons.size(); ++i) {
        const auto& b = buttons[i];
        if (std::fabs(yaw - b.yaw) <= (b.halfW + kButtonPad) &&
            std::fabs(pitch - b.pitch) <= (b.halfH + kButtonPad)) {
            hit.buttonIndex = static_cast<int>(i);
            m_hovering = true;
            return hit;
        }
    }

    float nx = std::clamp(yaw / kScreenHalfYaw, -1.0f, 1.0f);
    float curvedHalfPitch = kScreenHalfPitch * (1.0f - kCurveStrength * nx * nx);
    if (std::fabs(yaw) <= kScreenHalfYaw && std::fabs(pitch) <= curvedHalfPitch) {
        hit.onScreen = true;
        hit.u = std::clamp((yaw + kScreenHalfYaw) / (2.0f * kScreenHalfYaw), 0.0f, 1.0f);
        hit.v = std::clamp((pitch + curvedHalfPitch) / (2.0f * curvedHalfPitch), 0.0f, 1.0f);
        m_hovering = true;
        return hit;
    }

    m_hovering = false;
    return hit;
}

void GazeInput::toggleMotionJump() {
    m_motionJumpEnabled = !m_motionJumpEnabled;
    Mod::get()->setSavedValue<bool>("motion-jump", m_motionJumpEnabled);
    Mod::get()->setSettingValue<bool>("motion-jump", m_motionJumpEnabled);
    VrSensors::get().resetMotionJump();

    if (auto* play = PlayLayer::get()) {
        play->handleButton(false, 1, true);
    }
    m_holdingJump = false;
    m_pitchWasHolding = false;
}

void GazeInput::updateMotionJump(bool isClassicLevel) {
    if (!m_motionJumpEnabled || !isClassicLevel) return;
    auto* play = PlayLayer::get();
    if (!play) return;

    auto& sensors = VrSensors::get();
    if (sensors.consumeMotionJumpPress()) {
        play->handleButton(true, 1, true);
        m_holdingJump = true;
    }
    if (sensors.consumeMotionJumpRelease() && !sensors.isPitchHolding()) {
        play->handleButton(false, 1, true);
        m_holdingJump = false;
    }

    bool pitchHold = sensors.isPitchHolding();
    if (pitchHold && !m_pitchWasHolding) {
        play->handleButton(true, 1, true);
        m_holdingJump = true;
    } else if (!pitchHold && m_pitchWasHolding) {
        play->handleButton(false, 1, true);
        m_holdingJump = false;
    }
    m_pitchWasHolding = pitchHold;
}

void GazeInput::onTriggerDown(float yaw, float pitch) {
    auto mode = detectSceneMode();
    auto buttons = buildButtons(mode);
    auto hit = raycast(yaw, pitch, buttons);

    // Clicking empty space outside the screen and buttons shifts the theater screen here
    if (hit.buttonIndex < 0 && !hit.onScreen) {
        VrSensors::get().recenter();
        return;
    }

    if (hit.buttonIndex >= 0) {
        const auto& id = buttons[hit.buttonIndex].id;
        if (id == "jump" && mode == VrSceneMode::ClassicPlay) {
            if (auto* play = PlayLayer::get()) {
                play->handleButton(true, 1, true);
                m_holdingJump = true;
            }
            return;
        }
        if (id == "motion_toggle") {
            toggleMotionJump();
            return;
        }
        if (auto* editor = LevelEditorLayer::get()) {
            if (auto* ui = editor->m_editorUI) {
                if (id == "build") callEditorMode(ui, 2);
                else if (id == "edit") callEditorMode(ui, 3);
                else if (id == "delete") callEditorMode(ui, 1);
                else if (id == "swipe") ui->toggleSwipe(nullptr);
                else if (id == "rotate") ui->rotateObjects(ui->getSelectedObjects(), 90.0f, {0.0f, 0.0f}, false);
                else if (id == "zoom_in") ui->zoomIn(nullptr);
                else if (id == "zoom_out") ui->zoomOut(nullptr);
                else if (id == "playtest") ui->onPlaytest(nullptr);
            }
        }
        return;
    }

    if (mode == VrSceneMode::ClassicPlay && hit.onScreen) {
        if (auto* play = PlayLayer::get()) {
            play->handleButton(true, 1, true);
            m_holdingJump = true;
        }
        return;
    }

    if (hit.onScreen) {
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        CCPoint pt{hit.u * winSize.width, hit.v * winSize.height};
        m_lastYaw = yaw;
        m_lastPitch = pitch;
        m_draggingScreen = true;

        if (!m_fakeTouch) {
            m_fakeTouch = new CCTouch();
        }
        m_fakeTouch->setTouchInfo(0, pt.x, pt.y);
        CCSet set;
        set.addObject(m_fakeTouch);
        CCDirector::sharedDirector()->getTouchDispatcher()->touchesBegan(&set, nullptr);
    }
}

void GazeInput::onTriggerMove(float yaw, float pitch) {
    if (!m_draggingScreen || !m_fakeTouch) return;

    auto mode = detectSceneMode();
    if (mode == VrSceneMode::Editor) {
        if (std::fabs(yaw - m_lastYaw) < kEditorDeadzoneRad &&
            std::fabs(pitch - m_lastPitch) < kEditorDeadzoneRad) {
            return;
        }
    }
    m_lastYaw = yaw;
    m_lastPitch = pitch;

    auto buttons = buildButtons(mode);
    auto hit = raycast(yaw, pitch, buttons);
    if (!hit.onScreen) return;

    auto winSize = CCDirector::sharedDirector()->getWinSize();
    CCPoint pt{hit.u * winSize.width, hit.v * winSize.height};
    m_fakeTouch->setTouchInfo(0, pt.x, pt.y);
    CCSet set;
    set.addObject(m_fakeTouch);
    CCDirector::sharedDirector()->getTouchDispatcher()->touchesMoved(&set, nullptr);
}

void GazeInput::onTriggerUp(float yaw, float pitch) {
    if (m_holdingJump) {
        if (auto* play = PlayLayer::get()) {
            play->handleButton(false, 1, true);
        }
        m_holdingJump = false;
    }

    if (m_draggingScreen && m_fakeTouch) {
        m_draggingScreen = false;
        CCSet set;
        set.addObject(m_fakeTouch);
        CCDirector::sharedDirector()->getTouchDispatcher()->touchesEnded(&set, nullptr);
    }
}
