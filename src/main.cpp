#include <Geode/Geode.hpp>
#include <Geode/modify/CCDirector.hpp>
#include <Geode/modify/CCTouchDispatcher.hpp>
#include "gaze_input.hpp"
#include "sensors.hpp"
#include "stereo_renderer.hpp"

using namespace geode::prelude;

namespace {
    bool g_forwardingGazeTouch = false;
}

class $modify(VrDirector, CCDirector) {
    void drawScene() {
        auto* scene = this->getRunningScene();
        if (!scene) {
            CCDirector::drawScene();
            return;
        }
        StereoRenderer::get().renderFrame(scene);
    }
};

class $modify(VrTouchDispatcher, CCTouchDispatcher) {
    void touchesBegan(CCSet* touches, CCEvent* event) {
        if (g_forwardingGazeTouch) {
            CCTouchDispatcher::touchesBegan(touches, event);
            return;
        }
        auto pose = VrSensors::get().pose();
        g_forwardingGazeTouch = true;
        GazeInput::get().onTriggerDown(pose.yaw, pose.pitch);
        g_forwardingGazeTouch = false;
    }

    void touchesMoved(CCSet* touches, CCEvent* event) {
        if (g_forwardingGazeTouch) {
            CCTouchDispatcher::touchesMoved(touches, event);
            return;
        }
        auto pose = VrSensors::get().pose();
        g_forwardingGazeTouch = true;
        GazeInput::get().onTriggerMove(pose.yaw, pose.pitch);
        g_forwardingGazeTouch = false;
    }

    void touchesEnded(CCSet* touches, CCEvent* event) {
        if (g_forwardingGazeTouch) {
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
