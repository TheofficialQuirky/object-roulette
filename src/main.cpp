#include <Geode/Geode.hpp>
#include <Geode/modify/CCNode.hpp>
#include <Geode/modify/CCSprite.hpp>
#include <Geode/modify/CCLabelBMFont.hpp>
#include <Geode/modify/CCLabelTTF.hpp>
#include <Geode/modify/CCLayerColor.hpp>
#include <Geode/modify/CCLayerGradient.hpp>
#include <Geode/modify/CCScale9Sprite.hpp>
using namespace geode::prelude;
static float hashPtr(void* ptr) {
    static uintptr_t salt = reinterpret_cast<uintptr_t>(&salt) ^ std::random_device{}();
    auto x = reinterpret_cast<uintptr_t>(ptr) ^ salt;
    x ^= x >> 16;
    x *= 0x45d9f3b;
    x ^= x >> 16;
    return (x & 0xFFFF) / 65535.0f;
}
static ccColor3B getRandomColor(void* ptr) {
    float h = hashPtr(ptr) * 6.0f;
    int i = static_cast<int>(h);
    float f = h - i;
    GLubyte q = static_cast<GLubyte>((1.0f - f) * 255);
    GLubyte t = static_cast<GLubyte>(f * 255);
    switch (i % 6) {
        case 0: return {255, t, 0};
        case 1: return {q, 255, 0};
        case 2: return {0, 255, t};
        case 3: return {0, q, 255};
        case 4: return {t, 0, 255};
        default: return {255, 0, q};
    }
}
static CCGLProgram* getHueShader() {
    static CCGLProgram* prog = nullptr;
    if (prog) return prog;
    const char* vert = R"(
        attribute vec4 a_position;
        attribute vec2 a_texCoord;
        attribute vec4 a_color;
        varying vec4 v_fragmentColor;
        varying vec2 v_texCoord;
        void main() {
            gl_Position = CC_MVPMatrix * a_position;
            v_fragmentColor = a_color;
            v_texCoord = a_texCoord;
        }
    )";
    const char* frag = R"(
        varying vec4 v_fragmentColor;
        varying vec2 v_texCoord;
        uniform sampler2D CC_Texture0;
        uniform float u_hue;
        vec3 shiftHue(vec3 col, float angle) {
            const vec3 k = vec3(0.57735);
            float c = cos(angle);
            return col * c + cross(k, col) * sin(angle) + k * dot(k, col) * (1.0 - c);
        }
        void main() {
            vec4 tex = texture2D(CC_Texture0, v_texCoord) * v_fragmentColor;
            if (tex.a < 0.01) discard;
            // Unpremultiply, shift, repremultiply
            vec3 rgb = shiftHue(tex.rgb / tex.a, u_hue);
            gl_FragColor = vec4(rgb * tex.a, tex.a);
        }
    )";
    prog = new CCGLProgram();
    prog->initWithVertexShaderByteArray(vert, frag);
    prog->addAttribute(kCCAttributeNamePosition, kCCVertexAttrib_Position);
    prog->addAttribute(kCCAttributeNameColor, kCCVertexAttrib_Color);
    prog->addAttribute(kCCAttributeNameTexCoord, kCCVertexAttrib_TexCoords);
    prog->link();
    prog->updateUniforms();
    return prog;
}
static bool shouldSkip(CCNode* node) {
    if (!node) return true;
    if (!PlayLayer::get() && !LevelEditorLayer::get()) return false;
    for (auto* p = node; p; p = p->getParent()) {
        if (typeinfo_cast<FLAlertLayer*>(p) ||
            typeinfo_cast<PauseLayer*>(p) ||
            typeinfo_cast<EditorPauseLayer*>(p) ||
            typeinfo_cast<EditorUI*>(p)) {
            return false;
        }
        if (typeinfo_cast<GJBaseGameLayer*>(p)) return true;
    }
    return false;
}
static void applyRandomTint(CCNode* node) {
    if (shouldSkip(node)) return;
    if (auto* lbl = typeinfo_cast<CCLabelBMFont*>(node)) {
        lbl->setCascadeColorEnabled(false);
        auto* fnt = lbl->getFntFile();
        auto col = getRandomColor((fnt && std::strstr(fnt, "goldFont"))
            ? reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(lbl) + 1)
            : lbl);
        lbl->CCLabelBMFont::setColor(col);
        for (auto* child : CCArrayExt<CCSprite*>(lbl->getChildren())) {
            if (child) child->setColor(col);
        }
    }
    else if (auto* ttf = typeinfo_cast<CCLabelTTF*>(node)) {
        ttf->setCascadeColorEnabled(false);
        ttf->CCLabelTTF::setColor(getRandomColor(ttf));
    }
    else if (auto* s9 = typeinfo_cast<CCScale9Sprite*>(node)) {
        s9->CCScale9Sprite::setColor(getRandomColor(s9));
    }
    else if (auto* lc = typeinfo_cast<CCLayerColor*>(node)) {
        if (!typeinfo_cast<CCLayerGradient*>(lc)) {
            lc->CCLayerColor::setColor(getRandomColor(lc));
        }
    }
    else if (auto* spr = typeinfo_cast<CCSprite*>(node)) {
        if (!spr->getBatchNode() && !typeinfo_cast<CCLabelBMFont*>(spr->getParent())) {
            spr->setShaderProgram(getHueShader());
        }
    }
}
class $modify(MyNode, CCNode) {
    void onEnter() {
        CCNode::onEnter();
        applyRandomTint(this);
    }
};
class $modify(MyBMFont, CCLabelBMFont) {
    void setString(char const* text) {
        CCLabelBMFont::setString(text);
        applyRandomTint(this);
    }
    void setColor(ccColor3B const& col) {
        if (!shouldSkip(this)) applyRandomTint(this);
        else CCLabelBMFont::setColor(col);
    }
};
class $modify(MyTTF, CCLabelTTF) {
    void setString(char const* text) {
        CCLabelTTF::setString(text);
        applyRandomTint(this);
    }
    void setColor(ccColor3B const& col) {
        if (!shouldSkip(this)) applyRandomTint(this);
        else CCLabelTTF::setColor(col);
    }
};
class $modify(MyScale9, CCScale9Sprite) {
    void setColor(ccColor3B const& col) {
        if (!shouldSkip(this)) applyRandomTint(this);
        else CCScale9Sprite::setColor(col);
    }
};
class $modify(MyLayerColor, CCLayerColor) {
    void setColor(ccColor3B const& col) {
        if (!shouldSkip(this) && !typeinfo_cast<CCLayerGradient*>(this)) {
            applyRandomTint(this);
        } else {
            CCLayerColor::setColor(col);
        }
    }
};
class $modify(MyGradient, CCLayerGradient) {
    bool initWithColor(ccColor4B const& start, ccColor4B const& end, CCPoint const& v) {
        if (!CCLayerGradient::initWithColor(start, end, v)) return false;
        if (!shouldSkip(this)) {
            setStartColor(getRandomColor(this));
            setEndColor(getRandomColor(&m_endColor));
        }
        return true;
    }
};
class $modify(MySprite, CCSprite) {
    void draw() {
        auto* shader = getHueShader();
        if (getShaderProgram() == shader) {
            // Note: In Cocos2d-x, uniforms set before CCSprite::draw() only stick
            // if setUniformsForBuiltins() doesn't clobber state, or via a custom uniform callback
            shader->use();
            static GLint uHue = glGetUniformLocation(shader->getProgram(), "u_hue");
            glUniform1f(uHue, hashPtr(this) * 6.2831853f);
        }
        CCSprite::draw();
    }
};
