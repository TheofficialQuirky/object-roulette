#include <Geode/Geode.hpp>
#include <Geode/modify/CCNode.hpp>
#include <Geode/modify/CCNodeRGBA.hpp>
#include <Geode/modify/CCSprite.hpp>
#include <Geode/modify/CCLabelBMFont.hpp>
#include <Geode/modify/CCLabelTTF.hpp>
#include <Geode/modify/CCLayerColor.hpp>
#include <Geode/modify/CCLayerGradient.hpp>
#include <Geode/modify/CCScale9Sprite.hpp>
#include <random>
using namespace geode::prelude;
static float getHueForNode(void* ptr) {
    static const size_t seed = std::random_device{}();
    size_t h = std::hash<void*>{}(ptr) ^ (seed + 0x9e3779b9 + (seed << 6) + (seed >> 2));
    return static_cast<float>(h % 10000) / 10000.0f;
}
static ccColor3B randomBrightColor(void* ptr) {
    float h = getHueForNode(ptr) * 360.0f;
    float x = 1.0f - std::abs(std::fmod(h / 60.0f, 2.0f) - 1.0f);
    float r = 0, g = 0, b = 0;
    if (h < 60)       { r = 1; g = x; }
    else if (h < 120) { r = x; g = 1; }
    else if (h < 180) { g = 1; b = x; }
    else if (h < 240) { g = x; b = 1; }
    else if (h < 300) { r = x; b = 1; }
    else              { r = 1; b = x; }
    return {
        static_cast<GLubyte>(r * 255),
        static_cast<GLubyte>(g * 255),
        static_cast<GLubyte>(b * 255)
    };
}
static CCGLProgram* getHueShader() {
    static constexpr auto SHADER_KEY = "geode_hue_shift_shader";
    if (auto* cached = CCShaderCache::sharedShaderCache()->programForKey(SHADER_KEY)) {
        return cached;
    }
    static const char* vert = R"(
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
    static const char* frag = R"(
        #ifdef GL_ES
        precision mediump float;
        #endif
        varying vec4 v_fragmentColor;
        varying vec2 v_texCoord;
        uniform sampler2D CC_Texture0;
        uniform float u_hueShift;
        vec3 rgb2hsv(vec3 c) {
            vec4 K = vec4(0.0, -1.0 / 3.0, 2.0 / 3.0, -1.0);
            vec4 p = mix(vec4(c.bg, K.wz), vec4(c.gb, K.xy), step(c.b, c.g));
            vec4 q = mix(vec4(p.xyw, c.r), vec4(c.r, p.yzx), step(p.x, c.r));
            float d = q.x - min(q.w, q.y);
            return vec3(abs(q.z + (q.w - q.y) / (6.0 * d + 1e-10)), d / (q.x + 1e-10), q.x);
        }
        vec3 hsv2rgb(vec3 c) {
            vec4 K = vec4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
            vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
            return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
        }
        void main() {
            vec4 tex = texture2D(CC_Texture0, v_texCoord) * v_fragmentColor;
            if (tex.a <= 0.001) {
                gl_FragColor = vec4(0.0);
                return;
            }
            vec3 unpremult = tex.rgb / tex.a;
            vec3 hsv = rgb2hsv(unpremult);
            hsv.x = fract(hsv.x + u_hueShift);
            gl_FragColor = vec4(hsv2rgb(hsv) * tex.a, tex.a);
        }
    )";
    auto* program = new CCGLProgram();
    program->initWithVertexShaderByteArray(vert, frag);
    program->addAttribute(kCCAttributeNamePosition, kCCVertexAttrib_Position);
    program->addAttribute(kCCAttributeNameColor, kCCVertexAttrib_Color);
    program->addAttribute(kCCAttributeNameTexCoord, kCCVertexAttrib_TexCoords);
    program->link();
    program->updateUniforms();
    CCShaderCache::sharedShaderCache()->addProgram(program, SHADER_KEY);
    program->release();
    return program;
}
static bool isGameplayObject(CCNode* node) {
    if (!PlayLayer::get() && !LevelEditorLayer::get()) return false;
    for (auto* curr = node; curr != nullptr; curr = curr->getParent()) {
        if (typeinfo_cast<FLAlertLayer*>(curr) ||
            typeinfo_cast<PauseLayer*>(curr) ||
            typeinfo_cast<EditorPauseLayer*>(curr) ||
            typeinfo_cast<EditorUI*>(curr)) {
            return false;
        }
        if (typeinfo_cast<GJBaseGameLayer*>(curr)) {
            return true;
        }
    }
    return false;
}
static void styleBMFont(CCLabelBMFont* label) {
    if (!label) return;
    label->setCascadeColorEnabled(false);
    ccColor3B col = randomBrightColor(label);
    label->CCLabelBMFont::setColor(col);
    for (auto* child : CCArrayExt<CCNode>(label->getChildren())) {
        if (auto* sprite = typeinfo_cast<CCSprite*>(child)) {
            sprite->setColor(col);
        }
    }
}
static void recolorNode(CCNode* node) {
    if (!node || isGameplayObject(node)) return;
    if (auto* label = typeinfo_cast<CCLabelBMFont*>(node)) {
        styleBMFont(label);
    }
    else if (auto* ttf = typeinfo_cast<CCLabelTTF*>(node)) {
        ttf->setCascadeColorEnabled(false);
        ttf->CCLabelTTF::setColor(randomBrightColor(ttf));
    }
    else if (auto* scale9 = typeinfo_cast<cocos2d::extension::CCScale9Sprite*>(node)) {
        scale9->CCScale9Sprite::setColor(randomBrightColor(scale9));
    }
    else if (auto* layerColor = typeinfo_cast<CCLayerColor*>(node)) {
        if (!typeinfo_cast<CCLayerGradient*>(layerColor)) {
            layerColor->CCLayerColor::setColor(randomBrightColor(layerColor));
        }
    }
    else if (auto* sprite = typeinfo_cast<CCSprite*>(node)) {
        if (!sprite->getBatchNode() && !typeinfo_cast<CCLabelBMFont*>(sprite->getParent())) {
            sprite->setShaderProgram(getHueShader());
        } else if (sprite->getBatchNode() && !typeinfo_cast<CCLabelBMFont*>(sprite->getParent())) {
            auto* parent = sprite->getParent();
            bool inScale9 = false;
            for (auto* p = parent; p != nullptr; p = p->getParent()) {
                if (typeinfo_cast<cocos2d::extension::CCScale9Sprite*>(p)) {
                    inScale9 = true;
                    break;
                }
            }
            if (!inScale9) {
                sprite->setColor(randomBrightColor(parent ? static_cast<void*>(parent) : static_cast<void*>(sprite)));
            }
        }
    }
}
class $modify(HueNode, CCNode) {
    void onEnter() {
        CCNode::onEnter();
        recolorNode(this);
    }
};
class $modify(HueNodeRGBA, CCNodeRGBA) {
    void setColor(ccColor3B const& color) {
        if (!isGameplayObject(this) &&
            !typeinfo_cast<CCLayerGradient*>(this) &&
            !typeinfo_cast<CCMenuItem*>(this) &&
            !typeinfo_cast<CCSprite*>(this)) {
            CCNodeRGBA::setColor(randomBrightColor(this));
            return;
        }
        CCNodeRGBA::setColor(color);
    }
};
class $modify(HueLabel, CCLabelBMFont) {
    void setString(char const* text) {
        CCLabelBMFont::setString(text);
        if (!isGameplayObject(this)) styleBMFont(this);
    }
    void setColor(ccColor3B const& color) {
        if (!isGameplayObject(this)) {
            styleBMFont(this);
            return;
        }
        CCLabelBMFont::setColor(color);
    }
};
class $modify(HueTTF, CCLabelTTF) {
    void setString(char const* text) {
        CCLabelTTF::setString(text);
        if (!isGameplayObject(this)) {
            this->setCascadeColorEnabled(false);
            this->CCLabelTTF::setColor(randomBrightColor(this));
        }
    }
    void setColor(ccColor3B const& color) {
        if (!isGameplayObject(this)) {
            this->setCascadeColorEnabled(false);
            CCLabelTTF::setColor(randomBrightColor(this));
            return;
        }
        CCLabelTTF::setColor(color);
    }
};
class $modify(HueScale9, cocos2d::extension::CCScale9Sprite) {
    void setColor(ccColor3B const& color) {
        if (!isGameplayObject(this)) {
            CCScale9Sprite::setColor(randomBrightColor(this));
            return;
        }
        CCScale9Sprite::setColor(color);
    }
};
class $modify(HueLayerColor, CCLayerColor) {
    void setColor(ccColor3B const& color) {
        if (!isGameplayObject(this) && !typeinfo_cast<CCLayerGradient*>(this)) {
            CCLayerColor::setColor(randomBrightColor(this));
            return;
        }
        CCLayerColor::setColor(color);
    }
};
class $modify(HueGradient, CCLayerGradient) {
    bool initWithColor(ccColor4B const& start, ccColor4B const& end, CCPoint const& v) {
        if (!CCLayerGradient::initWithColor(start, end, v)) return false;
        if (!isGameplayObject(this)) {
            this->setStartColor(randomBrightColor(this));
            this->setEndColor(randomBrightColor(&this->m_endColor));
        }
        return true;
    }
};
class $modify(HueSprite, CCSprite) {
    void draw() {
        auto* shader = getHueShader();
        if (m_pShaderProgram == shader) {
            ccGLUseProgram(shader->getProgram());
            static GLint loc = glGetUniformLocation(shader->getProgram(), "u_hueShift");
            glUniform1f(loc, getHueForNode(this));
        }
        CCSprite::draw();
    }
};
