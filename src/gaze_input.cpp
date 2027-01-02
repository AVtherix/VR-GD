#include "gaze_input.hpp"
#include "sensors.hpp"
#include <algorithm>
#include <cmath>

using namespace geode::prelude;

namespace {
    constexpr float kScreenHalfYaw = 0.88f;
    constexpr float kScreenHalfPitch = 0.34f;
    constexpr float kCurveStrength = 0.10f;
    constexpr float kButtonPad = 0.03f;
    constexpr float kEditorDeadzoneRad = 0.002618f;

    PauseLayer* getActivePauseLayer() {
        auto* scene = CCDirector::sharedDirector()->getRunningScene();
        if (!scene) return nullptr;
        return scene->getChildByType<PauseLayer>(0);
    }

    EndLevelLayer* getActiveEndLevelLayer() {
        if (auto* scene = CCDirector::sharedDirector()->getRunningScene()) {
            if (auto* endLayer = scene->getChildByType<EndLevelLayer>(0)) {
                return endLayer;
            }
        }
        if (auto* play = PlayLayer::get()) {
            if (auto* endLayer = play->getChildByType<EndLevelLayer>(0)) {
                return endLayer;
            }
        }
        return nullptr;
    }

    bool isOnMainMenu() {
        auto* scene = CCDirector::sharedDirector()->getRunningScene();
        if (!scene) return false;
        return scene->getChildByType<MenuLayer>(0) != nullptr;
    }

    void callEditorMode(EditorUI* ui, int tag) {
        auto* dummy = CCNode::create();
        dummy->setTag(tag);
        ui->toggleMode(dummy);
    }

    void dispatchScreenTap(float u, float v) {
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        CCPoint pt{u * winSize.width, (1.0f - v) * winSize.height};
        auto* touch = new CCTouch();
        touch->autorelease();
        touch->setTouchInfo(0, pt.x, pt.y);
        CCSet set;
        set.addObject(touch);
        auto* dispatcher = CCDirector::sharedDirector()->getTouchDispatcher();
        dispatcher->touchesBegan(&set, nullptr);
        dispatcher->touchesEnded(&set, nullptr);
    }
}

GazeInput::GazeInput() {
    m_vrEnabled = Mod::get()->getSavedValue<bool>("vr-enabled", true);
    m_motionJumpEnabled = Mod::get()->getSavedValue<bool>("motion-jump", false);
}

GazeInput& GazeInput::get() {
    static GazeInput instance;
    return instance;
}

void GazeInput::toggleVrEnabled() {
    m_vrEnabled = !m_vrEnabled;
    Mod::get()->setSavedValue<bool>("vr-enabled", m_vrEnabled);
    m_draggingScreen = false;
    m_holdingJump = false;
    m_pitchWasHolding = false;
    VrSensors::get().resetMotionJump();
}

VrSceneMode GazeInput::detectSceneMode() const {
    if (getActivePauseLayer() || getActiveEndLevelLayer()) {
        return VrSceneMode::Menu;
    }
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
    if (mode == VrSceneMode::Menu) {
        if (getActivePauseLayer()) {
            out.push_back({"resume", "RESUME", 0.0f, -0.44f, 0.14f, 0.055f, false});
        } else if (isOnMainMenu()) {
            out.push_back({"vr_toggle", "VR OFF", 0.0f, -0.44f, 0.16f, 0.055f, m_vrEnabled});
        } else if (!getActiveEndLevelLayer()) {
            out.push_back({"back", "BACK", 0.0f, -0.44f, 0.14f, 0.055f, false});
        }
    } else if (mode == VrSceneMode::ClassicPlay) {
        out.push_back({"jump", "JUMP", -0.26f, -0.44f, 0.13f, 0.055f, m_holdingJump});
        out.push_back({
            "motion_toggle",
            m_motionJumpEnabled ? "MOTION: ON" : "MOTION: OFF",
            0.02f, -0.44f, 0.13f, 0.055f, m_motionJumpEnabled
        });
        out.push_back({"pause", "PAUSE", 0.30f, -0.44f, 0.12f, 0.055f, false});
    } else if (mode == VrSceneMode::PlatformerPlay) {
        out.push_back({"pause", "PAUSE", 0.0f, -0.44f, 0.14f, 0.055f, false});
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

    if (hit.buttonIndex < 0 && !hit.onScreen) {
        VrSensors::get().recenter();
        return;
    }

    if (hit.buttonIndex >= 0) {
        const auto& id = buttons[hit.buttonIndex].id;
        if (id == "vr_toggle") {
            toggleVrEnabled();
            return;
        }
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
        if (id == "pause") {
            if (auto* play = PlayLayer::get()) {
                play->pauseGame(false);
            }
            return;
        }
        if (id == "resume") {
            if (auto* pause = getActivePauseLayer()) {
                pause->onResume(nullptr);
            }
            return;
        }
        if (id == "back") {
            dispatchScreenTap(0.055f, 0.915f);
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

    bool inPauseCorner = (mode == VrSceneMode::ClassicPlay && hit.u > 0.84f && hit.v > 0.80f);
    if (mode == VrSceneMode::ClassicPlay && hit.onScreen && !inPauseCorner) {
        if (auto* play = PlayLayer::get()) {
            play->handleButton(true, 1, true);
            m_holdingJump = true;
        }
        return;
    }

    if (hit.onScreen) {
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        CCPoint pt{hit.u * winSize.width, (1.0f - hit.v) * winSize.height};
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

