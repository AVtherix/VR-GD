#pragma once

#include <Geode/Geode.hpp>

class StereoRenderer {
public:
    static StereoRenderer& get();

    void ensureInitialized();
    void renderFrame(cocos2d::CCScene* scene);

private:
    StereoRenderer() = default;
    void compileShaders();

    bool m_initialized = false;
    bool m_inRender = false;
    cocos2d::CCRenderTexture* m_capture = nullptr;
    unsigned int m_program = 0;
    int m_uTex = -1;
    int m_uEyeOffset = -1;
    int m_uHeadAngles = -1;
    int m_uReticleScale = -1;
    int m_uButtons = -1;
    int m_uButtonColors = -1;
    int m_uButtonCount = -1;
};
