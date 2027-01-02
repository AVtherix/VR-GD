#include <Geode/Geode.hpp>
#include <Geode/modify/CCDirector.hpp>
#include <Geode/modify/CCTouchDispatcher.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include "gaze_input.hpp"
#include "sensors.hpp"
#include "stereo_renderer.hpp"

using namespace geode::prelude;

namespace {
    bool g_forwardingGazeTouch = false;
}

class $modify(VrMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;

        if (auto* bottomMenu = this->getChildByID("bottom-menu")) {
            auto* spr = ButtonSprite::create("VR", "bigFont.fnt", "GJ_button_01.png", 0.7f);
            auto* btn = CCMenuItemSpriteExtra::create(
                spr,
                this,
                menu_selector(VrMenuLayer::onToggleVr)
            );
            btn->setID("vr-toggle-button"_spr);
            bottomMenu->addChild(btn);
            bottomMenu->updateLayout();
        }
        return true;
    }

    void onToggleVr(CCObject*) {
        GazeInput::get().toggleVrEnabled();
    }
};

class $modify(VrDirector, CCDirector) {
    void drawScene() {
        CCDirector::drawScene();
        if (!GazeInput::get().isVrEnabled()) return;
        if (auto* scene = this->getRunningScene()) {
            StereoRenderer::get().renderFrame(scene);
        }
    }
};

class $modify(VrTouchDispatcher, CCTouchDispatcher) {
    void touchesBegan(CCSet* touches, CCEvent* event) {
        if (g_forwardingGazeTouch || !GazeInput::get().isVrEnabled()) {
            CCTouchDispatcher::touchesBegan(touches, event);
            return;
        }
        auto pose = VrSensors::get().pose();
        g_forwardingGazeTouch = true;
        GazeInput::get().onTriggerDown(pose.yaw, pose.pitch);
        g_forwardingGazeTouch = false;
    }

    void touchesMoved(CCSet* touches, CCEvent* event) {
        if (g_forwardingGazeTouch || !GazeInput::get().isVrEnabled()) {
            CCTouchDispatcher::touchesMoved(touches, event);
            return;
        }
        auto pose = VrSensors::get().pose();
        g_forwardingGazeTouch = true;
        GazeInput::get().onTriggerMove(pose.yaw, pose.pitch);
        g_forwardingGazeTouch = false;
    }

    void touchesEnded(CCSet* touches, CCEvent* event) {
        if (g_forwardingGazeTouch || !GazeInput::get().isVrEnabled()) {
            CCTouchDispatcher::touchesEnded(touches, event);
            return;
        }
        auto pose = VrSensors::get().pose();
        g_forwardingGazeTouch = true;
        GazeInput::get().onTriggerUp(pose.yaw, pose.pitch);
        g_forwardingGazeTouch = false;
    }
};

$on_mod(Loaded) {
    VrSensors::get().start();
}
