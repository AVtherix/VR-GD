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

            const float halfYaw = 0.68;
            const float halfPitch = 0.40;
            float curveAdjust = 1.0 - 0.12 * (rayYaw / halfYaw) * (rayYaw / halfYaw);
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

    GLuint g_screenTex = 0;
    int g_texW = 0;
    int g_texH = 0;
    bool g_hasBaseYaw = false;
    float g_baseYaw = 0.0f;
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
    compileShaders();
    m_initialized = true;
}

void StereoRenderer::renderFrame(CCScene* scene) {
    if (!scene || m_inRender) return;
    m_inRender = true;
    ensureInitialized();

    // Save Cocos2d-x GL state so the next frame draws normally
    GLint prevProgram = 0;
    GLint prevActiveTex = GL_TEXTURE0;
    GLint prevTex = 0;
    GLint prevArrayBuf = 0;
    GLint prevViewport[4] = {0, 0, 0, 0};
    GLboolean prevBlend = glIsEnabled(GL_BLEND);
    GLboolean prevDepth = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevScissor = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActiveTex);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prevArrayBuf);
    glGetIntegerv(GL_VIEWPORT, prevViewport);

    auto mode = GazeInput::get().detectSceneMode();
    bool isClassic = (mode == VrSceneMode::ClassicPlay);
    VrSensors::get().poll(GazeInput::get().isMotionJumpEnabled(), isClassic);
    GazeInput::get().updateMotionJump(isClassic);

    auto pose = VrSensors::get().pose();
    if (!g_hasBaseYaw) {
        g_baseYaw = pose.yaw;
        g_hasBaseYaw = true;
    }
    float viewYaw = pose.yaw - g_baseYaw;
    if (viewYaw > 3.14159265f) viewYaw -= 6.2831853f;
    if (viewYaw < -3.14159265f) viewYaw += 6.2831853f;
    viewYaw = std::max(-0.55f, std::min(0.55f, viewYaw));

    auto buttons = GazeInput::get().buildButtons(mode);
    GazeInput::get().raycast(viewYaw, 0.0f, buttons);

    auto frameSize = CCEGLView::sharedOpenGLView()->getFrameSize();
    int fullW = std::max(2, static_cast<int>(frameSize.width));
    int fullH = std::max(2, static_cast<int>(frameSize.height));
    int halfW = fullW / 2;

    glActiveTexture(GL_TEXTURE0);
    if (!g_screenTex || g_texW != fullW || g_texH != fullH) {
        if (g_screenTex) glDeleteTextures(1, &g_screenTex);
        glGenTextures(1, &g_screenTex);
        glBindTexture(GL_TEXTURE_2D, g_screenTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, fullW, fullH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        g_texW = fullW;
        g_texH = fullH;
    }

    // Copy the finished frame from CCDirector::drawScene()
    glBindTexture(GL_TEXTURE_2D, g_screenTex);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, fullW, fullH);

    // Draw curved VR theater screen side-by-side
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glViewport(0, 0, fullW, fullH);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(m_program);
    glUniform1i(m_uTex, 0);
    glUniform2f(m_uHeadAngles, viewYaw, 0.0f);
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

    // Restore Cocos2d-x GL state completely
    glBindBuffer(GL_ARRAY_BUFFER, prevArrayBuf);
    glBindTexture(GL_TEXTURE_2D, prevTex);
    glActiveTexture(prevActiveTex);
    glUseProgram(prevProgram);
    if (prevBlend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (prevDepth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (prevScissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);

    m_inRender = false;
}
