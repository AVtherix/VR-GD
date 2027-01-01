#include "stereo_renderer.hpp"
#include "gaze_input.hpp"
#include "sensors.hpp"
#include <GLES2/gl2.h>
#include <array>

using namespace geode::prelude;

namespace {
    const char* kVertSrc = R"(
        attribute vec2 a_pos;
        varying vec2 v_eyeUv;
        void main() {
            v_eyeUv = a_pos * 0.5 + 0.5;
            gl_Position = vec4(a_pos, 0.0, 1.0);
        }
    )";

    const char* kFragSrc = R"(
        precision mediump float;
        varying vec2 v_eyeUv;

        uniform sampler2D u_tex;
        uniform float u_eyeOffset;
        uniform vec2 u_headAngles;
        uniform float u_reticleScale;
        uniform vec4 u_buttons[8];
        uniform vec3 u_buttonColors[8];
        uniform int u_buttonCount;

        vec2 barrelDistort(vec2 p) {
            float r2 = dot(p, p);
            return p * (1.0 + 0.22 * r2 + 0.06 * r2 * r2);
        }

        void main() {
            vec2 centered = (v_eyeUv - 0.5) * 2.0;
            vec2 warped = barrelDistort(centered);
            if (abs(warped.x) > 1.0 || abs(warped.y) > 1.0) {
                gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0);
                return;
            }

            float rayYaw = u_headAngles.x + warped.x * 0.78 + u_eyeOffset;
            float rayPitch = u_headAngles.y + warped.y * 0.52;

            vec3 color = vec3(0.02, 0.02, 0.03);

            const float halfYaw = 0.62;
            const float halfPitch = 0.36;
            float curveAdjust = 1.0 - 0.14 * (rayYaw / halfYaw) * (rayYaw / halfYaw);
            if (abs(rayYaw) <= halfYaw && abs(rayPitch) <= halfPitch * curveAdjust) {
                float u = (rayYaw + halfYaw) / (2.0 * halfYaw);
                float v = (rayPitch + halfPitch * curveAdjust) / (2.0 * halfPitch * curveAdjust);
                color = texture2D(u_tex, vec2(u, v)).rgb;
            }

            for (int i = 0; i < 8; ++i) {
                if (i >= u_buttonCount) break;
                vec4 b = u_buttons[i];
                if (abs(rayYaw - b.x) <= b.z && abs(rayPitch - b.y) <= b.w) {
                    color = u_buttonColors[i];
                }
            }

            float dist = length(warped);
            float dotRadius = 0.018 * u_reticleScale;
            if (dist <= dotRadius) {
                color = vec3(1.0, 1.0, 1.0);
            }

            gl_FragColor = vec4(color, 1.0);
        }
    )";

    unsigned int compileOne(GLenum type, const char* src) {
        unsigned int sh = glCreateShader(type);
        glShaderSource(sh, 1, &src, nullptr);
        glCompileShader(sh);
        return sh;
    }

    bool g_didInitialRecenter = false;
    int g_warmupFrames = 0;
}

StereoRenderer& StereoRenderer::get() {
    static StereoRenderer instance;
    return instance;
}

void StereoRenderer::compileShaders() {
    unsigned int vs = compileOne(GL_VERTEX_SHADER, kVertSrc);
    unsigned int fs = compileOne(GL_FRAGMENT_SHADER, kFragSrc);
    m_program = glCreateProgram();
    glAttachShader(m_program, vs);
    glAttachShader(m_program, fs);
    glBindAttribLocation(m_program, 0, "a_pos");
    glLinkProgram(m_program);
    glDeleteShader(vs);
    glDeleteShader(fs);

    m_uTex = glGetUniformLocation(m_program, "u_tex");
    m_uEyeOffset = glGetUniformLocation(m_program, "u_eyeOffset");
    m_uHeadAngles = glGetUniformLocation(m_program, "u_headAngles");
    m_uReticleScale = glGetUniformLocation(m_program, "u_reticleScale");
    m_uButtons = glGetUniformLocation(m_program, "u_buttons");
    m_uButtonColors = glGetUniformLocation(m_program, "u_buttonColors");
    m_uButtonCount = glGetUniformLocation(m_program, "u_buttonCount");
}

void StereoRenderer::ensureInitialized() {
    if (m_initialized) return;
    auto winSize = CCDirector::sharedDirector()->getWinSize();
    int w = std::max(320, static_cast<int>(winSize.width + 0.5f));
    int h = std::max(240, static_cast<int>(winSize.height + 0.5f));

    m_capture = CCRenderTexture::create(w, h, kCCTexture2DPixelFormat_RGBA8888);
    m_capture->retain();
    compileShaders();
    m_initialized = true;
}

void StereoRenderer::renderFrame(CCScene* scene) {
    if (!scene || m_inRender) return;
    m_inRender = true;
    ensureInitialized();

    GLint prevFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    GLint prevViewport[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VIEWPORT, prevViewport);

    auto mode = GazeInput::get().detectSceneMode();
    bool isClassic = (mode == VrSceneMode::ClassicPlay);
    VrSensors::get().poll(GazeInput::get().isMotionJumpEnabled(), isClassic);

    if (!g_didInitialRecenter && ++g_warmupFrames >= 5) {
        VrSensors::get().recenter();
        g_didInitialRecenter = true;
    }

    GazeInput::get().updateMotionJump(isClassic);

    auto pose = VrSensors::get().pose();
    auto buttons = GazeInput::get().buildButtons(mode);
    GazeInput::get().raycast(pose.yaw, 0.0f, buttons);

    m_capture->beginWithClear(0.0f, 0.0f, 0.0f, 1.0f);
    scene->visit();
    m_capture->end();

    auto frameSize = CCEGLView::sharedOpenGLView()->getFrameSize();
    int fullW = static_cast<int>(frameSize.width);
    int fullH = static_cast<int>(frameSize.height);
    int halfW = fullW / 2;

    glBindFramebuffer(GL_FRAMEBUFFER, prevFbo);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glUseProgram(m_program);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_capture->getSprite()->getTexture()->getName());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glUniform1i(m_uTex, 0);
    glUniform2f(m_uHeadAngles, pose.yaw, 0.0f);
    glUniform1f(m_uReticleScale, GazeInput::get().isHoveringTarget() ? 1.4f : 1.0f);

    std::array<float, 32> btnRects{};
    std::array<float, 24> btnColors{};
    int count = std::min(static_cast<int>(buttons.size()), 8);
    for (int i = 0; i < count; ++i) {
        const auto& b = buttons[i];
        btnRects[i * 4 + 0] = b.yaw;
        btnRects[i * 4 + 1] = b.pitch;
        btnRects[i * 4 + 2] = b.halfW;
        btnRects[i * 4 + 3] = b.halfH;

        if (b.id == "motion_toggle") {
            btnColors[i * 3 + 0] = b.active ? 0.16f : 0.35f;
            btnColors[i * 3 + 1] = b.active ? 0.78f : 0.35f;
            btnColors[i * 3 + 2] = b.active ? 0.32f : 0.38f;
        } else {
            btnColors[i * 3 + 0] = b.active ? 0.98f : 0.18f;
            btnColors[i * 3 + 1] = b.active ? 0.72f : 0.45f;
            btnColors[i * 3 + 2] = b.active ? 0.16f : 0.88f;
        }
    }
    glUniform1i(m_uButtonCount, count);
    glUniform4fv(m_uButtons, 8, btnRects.data());
    glUniform3fv(m_uButtonColors, 8, btnColors.data());

    static const float kQuad[] = {
        -1.0f, -1.0f,
         1.0f, -1.0f,
        -1.0f,  1.0f,
         1.0f,  1.0f
    };
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, kQuad);

    glViewport(0, 0, halfW, fullH);
    glUniform1f(m_uEyeOffset, -0.025f);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glViewport(halfW, 0, fullW - halfW, fullH);
    glUniform1f(m_uEyeOffset, 0.025f);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    m_inRender = false;
}
