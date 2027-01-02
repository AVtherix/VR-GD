#include "gaze_input.hpp"
#include "sensors.hpp"
#include <algorithm>
#include <cmath>
using namespace geode::prelude;

namespace {
    constexpr float kHalfY = 0.88f, kHalfP = 0.34f, kCurve = 0.10f;
    constexpr float kPad = 0.03f, kDead = 0.002618f;

    PauseLayer* pauseLayer() {
        auto* s = CCDirector::sharedDirector()->getRunningScene();
        return s ? s->getChildByType<PauseLayer>(0) : nullptr;
    }

    EndLevelLayer* endLayer() {
        if (auto* s = CCDirector::sharedDirector()->getRunningScene())
            if (auto* e = s->getChildByType<EndLevelLayer>(0)) return e;
        if (auto* p = PlayLayer::get())
            if (auto* e = p->getChildByType<EndLevelLayer>(0)) return e;
        return nullptr;
    }

    bool onMainMenu() {
        auto* s = CCDirector::sharedDirector()->getRunningScene();
        return s && s->getChildByType<MenuLayer>(0) != nullptr;
    }

    void edMode(EditorUI* ui, int tag) {
        auto* n = CCNode::create();
        n->setTag(tag);
        ui->toggleMode(n);
    }

    void sendTouch(CCTouch* t, float u, float v, int phase) {
        auto sz = CCDirector::sharedDirector()->getWinSize();
        t->setTouchInfo(0, u * sz.width, (1.0f - v) * sz.height);
        CCSet set;
        set.addObject(t);
        auto* d = CCDirector::sharedDirector()->getTouchDispatcher();
        if (phase == 0) d->touchesBegan(&set, nullptr);
        else if (phase == 1) d->touchesMoved(&set, nullptr);
        else d->touchesEnded(&set, nullptr);
    }
}

GazeInput::GazeInput() {
    m_vrEnabled = Mod::get()->getSavedValue<bool>("vr-enabled", true);
    m_motionJumpEnabled = Mod::get()->getSavedValue<bool>("motion-jump", false);
}

GazeInput& GazeInput::get() {
    static GazeInput inst;
    return inst;
}

void GazeInput::toggleVrEnabled() {
    m_vrEnabled = !m_vrEnabled;
    Mod::get()->setSavedValue<bool>("vr-enabled", m_vrEnabled);
    m_draggingScreen = m_holdingJump = m_pitchWasHolding = false;
    VrSensors::get().resetMotionJump();
}

VrSceneMode GazeInput::detectSceneMode() const {
    if (pauseLayer() || endLayer()) return VrSceneMode::Menu;
    if (auto* p = PlayLayer::get())
        return (p->m_level && p->m_level->isPlatformer())
            ? VrSceneMode::PlatformerPlay : VrSceneMode::ClassicPlay;
    return LevelEditorLayer::get() ? VrSceneMode::Editor : VrSceneMode::Menu;
}

std::vector<FloatingButton> GazeInput::buildButtons(VrSceneMode mode) const {
    std::vector<FloatingButton> out;
    if (mode == VrSceneMode::Menu) {
        if (pauseLayer()) out.push_back({"resume", "RESUME", 0.0f, -0.44f, 0.14f, 0.055f, false});
        else if (onMainMenu()) out.push_back({"vr_toggle", "VR OFF", 0.0f, -0.44f, 0.16f, 0.055f, m_vrEnabled});
        else if (!endLayer()) out.push_back({"back", "BACK", 0.0f, -0.44f, 0.14f, 0.055f, false});
    } else if (mode == VrSceneMode::ClassicPlay) {
        out.push_back({"jump", "JUMP", -0.26f, -0.44f, 0.13f, 0.055f, m_holdingJump});
        out.push_back({"motion_toggle", m_motionJumpEnabled ? "MOTION: ON" : "MOTION: OFF", 0.02f, -0.44f, 0.13f, 0.055f, m_motionJumpEnabled});
        out.push_back({"pause", "PAUSE", 0.30f, -0.44f, 0.12f, 0.055f, false});
    } else if (mode == VrSceneMode::PlatformerPlay) {
        out.push_back({"pause", "PAUSE", 0.0f, -0.44f, 0.14f, 0.055f, false});
    } else {
        const char* ids[] = {"build", "edit", "delete", "swipe", "rotate", "zoom_in", "zoom_out", "playtest"};
        const char* lbl[] = {"BUILD", "EDIT", "DEL", "SWIPE", "ROT", "Z+", "Z-", "TEST"};
        for (int i = 0; i < 8; ++i)
            out.push_back({ids[i], lbl[i], -0.63f + i * 0.18f, -0.44f, 0.08f, 0.045f, false});
    }
    return out;
}

GazeHit GazeInput::raycast(float yaw, float pitch, const std::vector<FloatingButton>& btns) {
    GazeHit hit;
    for (size_t i = 0; i < btns.size(); ++i) {
        if (std::fabs(yaw - btns[i].yaw) <= btns[i].halfW + kPad &&
            std::fabs(pitch - btns[i].pitch) <= btns[i].halfH + kPad) {
            hit.buttonIndex = static_cast<int>(i);
            m_hovering = true;
            return hit;
        }
    }
    float nx = std::clamp(yaw / kHalfY, -1.0f, 1.0f);
    float hp = kHalfP * (1.0f - kCurve * nx * nx);
    if (std::fabs(yaw) <= kHalfY && std::fabs(pitch) <= hp) {
        hit.onScreen = m_hovering = true;
        hit.u = std::clamp((yaw + kHalfY) / (2.0f * kHalfY), 0.0f, 1.0f);
        hit.v = std::clamp((pitch + hp) / (2.0f * hp), 0.0f, 1.0f);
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
    if (auto* p = PlayLayer::get()) p->handleButton(false, 1, true);
    m_holdingJump = m_pitchWasHolding = false;
}

void GazeInput::updateMotionJump(bool isClassic) {
    auto* p = PlayLayer::get();
    if (!m_motionJumpEnabled || !isClassic || !p) return;
    auto& s = VrSensors::get();
    if (s.consumeMotionJumpPress()) { p->handleButton(true, 1, true); m_holdingJump = true; }
    if (s.consumeMotionJumpRelease() && !s.isPitchHolding()) { p->handleButton(false, 1, true); m_holdingJump = false; }
    bool ph = s.isPitchHolding();
    if (ph != m_pitchWasHolding) {
        p->handleButton(ph, 1, true);
        m_holdingJump = m_pitchWasHolding = ph;
    }
}

void GazeInput::onTriggerDown(float yaw, float pitch) {
    auto mode = detectSceneMode();
    auto btns = buildButtons(mode);
    auto hit = raycast(yaw, pitch, btns);
    if (hit.buttonIndex < 0 && !hit.onScreen) { VrSensors::get().recenter(); return; }
    auto* p = PlayLayer::get();
    if (hit.buttonIndex >= 0) {
        const auto& id = btns[hit.buttonIndex].id;
        if (id == "vr_toggle") toggleVrEnabled();
        else if (id == "jump" && mode == VrSceneMode::ClassicPlay && p) { p->handleButton(true, 1, true); m_holdingJump = true; }
        else if (id == "motion_toggle") toggleMotionJump();
        else if (id == "pause" && p) p->pauseGame(false);
        else if (id == "resume") { if (auto* pl = pauseLayer()) pl->onResume(nullptr); }
        else if (id == "back") { auto* t = new CCTouch(); t->autorelease(); sendTouch(t, 0.055f, 0.915f, 0); sendTouch(t, 0.055f, 0.915f, 2); }
        else if (auto* ed = LevelEditorLayer::get(); ed && ed->m_editorUI) {
            auto* ui = ed->m_editorUI;
            if (id == "build") edMode(ui, 2);
            else if (id == "edit") edMode(ui, 3);
            else if (id == "delete") edMode(ui, 1);
            else if (id == "swipe") ui->toggleSwipe(nullptr);
            else if (id == "rotate") ui->rotateObjects(ui->getSelectedObjects(), 90.0f, {0.0f, 0.0f}, false);
            else if (id == "zoom_in") ui->zoomIn(nullptr);
            else if (id == "zoom_out") ui->zoomOut(nullptr);
            else if (id == "playtest") ui->onPlaytest(nullptr);
        }
        return;
    }
    bool pauseCorner = (mode == VrSceneMode::ClassicPlay && hit.u > 0.84f && hit.v > 0.80f);
    if (mode == VrSceneMode::ClassicPlay && hit.onScreen && !pauseCorner && p) {
        p->handleButton(true, 1, true);
        m_holdingJump = true;
        return;
    }
    if (hit.onScreen) {
        m_lastYaw = yaw;
        m_lastPitch = pitch;
        m_draggingScreen = true;
        if (!m_fakeTouch) m_fakeTouch = new CCTouch();
        sendTouch(m_fakeTouch, hit.u, hit.v, 0);
    }
}

void GazeInput::onTriggerMove(float yaw, float pitch) {
    if (!m_draggingScreen || !m_fakeTouch) return;
    auto mode = detectSceneMode();
    if (mode == VrSceneMode::Editor && std::fabs(yaw - m_lastYaw) < kDead && std::fabs(pitch - m_lastPitch) < kDead) return;
    m_lastYaw = yaw;
    m_lastPitch = pitch;
    auto hit = raycast(yaw, pitch, buildButtons(mode));
    if (hit.onScreen) sendTouch(m_fakeTouch, hit.u, hit.v, 1);
}

void GazeInput::onTriggerUp(float yaw, float pitch) {
    if (m_holdingJump) {
        if (auto* p = PlayLayer::get()) p->handleButton(false, 1, true);
        m_holdingJump = false;
    }
    if (m_draggingScreen && m_fakeTouch) {
        m_draggingScreen = false;
        CCSet set;
        set.addObject(m_fakeTouch);
        CCDirector::sharedDirector()->getTouchDispatcher()->touchesEnded(&set, nullptr);
    }
}
