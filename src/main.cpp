#include <Geode/Geode.hpp>
#include <Geode/modify/CCNode.hpp>
#include <Geode/modify/CCSprite.hpp>
#include <Geode/modify/CCLabelBMFont.hpp>
#include <Geode/modify/CCLabelTTF.hpp>
#include <Geode/modify/CCLayerGradient.hpp>
#include <Geode/modify/CCMenuItemSpriteExtra.hpp>
#include <random>
using namespace geode::prelude;
class HueData : public CCObject {
public:
    float hue;
    static HueData* create(float h) {
        auto ret = new HueData();
        ret->hue = h;
        ret->autorelease();
        return ret;
    }
};
float getRandomHueShift() {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_real_distribution<float> dis(0.0f, 1.0f);
    return dis(gen);
}
ccColor3B hueToBrightColor(float hue) {
    float h = std::fmod(hue, 1.0f) * 360.0f;
    if (h < 0.0f) h += 360.0f;
    float c = 1.0f;
    float x = c * (1.0f - std::abs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
    float r = 0, g = 0, b = 0;
    if (h < 60) { r = c; g = x; }
    else if (h < 120) { r = x; g = c; }
    else if (h < 180) { g = c; b = x; }
    else if (h < 240) { g = x; b = c; }
    else if (h < 300) { r = x; b = c; }
    else { r = c; b = x; }
    return {
        static_cast<GLubyte>(r * 255),
        static_cast<GLubyte>(g * 255),
        static_cast<GLubyte>(b * 255)
    };
}
CCGLProgram* getSharedHueShader() {
    static CCGLProgram* program = nullptr;
    if (!program) {
        static const char* vertShader = R"(
            attribute vec4 a_position;
            attribute vec2 a_texCoord;
            attribute vec4 a_color;
            #ifdef GL_ES
            varying lowp vec4 v_fragmentColor;
            varying mediump vec2 v_texCoord;
            #else
            varying vec4 v_fragmentColor;
            varying vec2 v_texCoord;
            #endif
            void main() {
                gl_Position = CC_MVPMatrix * a_position;
                v_fragmentColor = a_color;
                v_texCoord = a_texCoord;
            }
        )";
        static const char* fragShader = R"(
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
                float e = 1.0e-10;
                return vec3(abs(q.z + (q.w - q.y) / (6.0 * d + e)), d / (q.x + e), q.x);
            }
            vec3 hsv2rgb(vec3 c) {
                vec4 K = vec4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
                vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
                return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
            }
            void main() {
                vec4 texColor = texture2D(CC_Texture0, v_texCoord) * v_fragmentColor;
                vec3 hsv = rgb2hsv(texColor.rgb);
                hsv.x = fract(hsv.x + u_hueShift);
                gl_FragColor = vec4(hsv2rgb(hsv), texColor.a);
            }
        )";
        program = new CCGLProgram();
        program->initWithVertexShaderByteArray(vertShader, fragShader);
        program->addAttribute(kCCAttributeNamePosition, kCCVertexAttrib_Position);
        program->addAttribute(kCCAttributeNameColor, kCCVertexAttrib_Color);
        program->addAttribute(kCCAttributeNameTexCoord, kCCVertexAttrib_TexCoords);
        program->link();
        program->updateUniforms();
    }
    return program;
}
void markDoneRecursive(CCNode* node) {
    if (!node) return;
    node->setUserObject("taste-the-rainbow-done"_spr, CCBool::create(true));
    if (auto children = node->getChildren()) {
        for (auto child : CCArrayExt<CCNode>(children)) {
            markDoneRecursive(child);
        }
    }
}
void colorizeBMFont(CCLabelBMFont* label, float hue) {
    if (!label) return;
    label->setCascadeColorEnabled(false);
    std::string fnt = label->getFntFile() ? label->getFntFile() : "";
    bool isGold = fnt.find("goldFont") != std::string::npos;
    if (isGold) {
        label->setShaderProgram(getSharedHueShader());
        if (auto children = label->getChildren()) {
            for (auto child : CCArrayExt<CCNode>(children)) {
                child->setUserObject("taste-the-rainbow-done"_spr, CCBool::create(true));
                if (auto sprite = typeinfo_cast<CCSprite*>(child)) {
                    sprite->setUserObject("taste-the-rainbow-hue"_spr, HueData::create(hue));
                    sprite->setShaderProgram(getSharedHueShader());
                }
            }
        }
    } else {
        ccColor3B col = hueToBrightColor(hue);
        label->setColor(col);
        if (auto children = label->getChildren()) {
            for (auto child : CCArrayExt<CCNode>(children)) {
                child->setUserObject("taste-the-rainbow-done"_spr, CCBool::create(true));
                if (auto sprite = typeinfo_cast<CCSprite*>(child)) {
                    sprite->setColor(col);
                }
            }
        }
    }
}
void applyUnifiedHue(CCNode* node, float hue, bool buttonsOnly = false) {
    if (!node) return;
    if (typeinfo_cast<GameObject*>(node)) return;
    if (node->getUserObject("taste-the-rainbow-done"_spr)) return;
    node->setUserObject("taste-the-rainbow-done"_spr, CCBool::create(true));
    if (auto label = typeinfo_cast<CCLabelBMFont*>(node)) {
        label->setUserObject("taste-the-rainbow-hue"_spr, HueData::create(hue));
        colorizeBMFont(label, hue);
        return;
    }
    if (auto ttf = typeinfo_cast<CCLabelTTF*>(node)) {
        ttf->setUserObject("taste-the-rainbow-hue"_spr, HueData::create(hue));
        ttf->setCascadeColorEnabled(false);
        ttf->setColor(hueToBrightColor(hue));
        return;
    }
    if (auto scale9 = typeinfo_cast<cocos2d::extension::CCScale9Sprite*>(node)) {
        scale9->setColor(hueToBrightColor(hue));
        markDoneRecursive(scale9);
        return;
    }
    if (auto sprite = typeinfo_cast<CCSprite*>(node)) {
        if (!sprite->getBatchNode() && !typeinfo_cast<CCSpriteBatchNode*>(sprite->getParent())) {
            sprite->setUserObject("taste-the-rainbow-hue"_spr, HueData::create(hue));
            sprite->setShaderProgram(getSharedHueShader());
        } else {
            sprite->setColor(hueToBrightColor(hue));
        }
    } else if (!buttonsOnly) {
        if (auto layerColor = typeinfo_cast<CCLayerColor*>(node)) {
            if (!typeinfo_cast<CCLayerGradient*>(layerColor)) {
                layerColor->setColor(hueToBrightColor(hue));
            }
        }
    }
    if (auto children = node->getChildren()) {
        for (auto child : CCArrayExt<CCNode>(children)) {
            applyUnifiedHue(child, hue, buttonsOnly);
        }
    }
}
class $modify(HueLabel, CCLabelBMFont) {
    void updateLabel() {
        CCLabelBMFont::updateLabel();
        if (PlayLayer::get() || LevelEditorLayer::get()) return;
        auto data = typeinfo_cast<HueData*>(this->getUserObject("taste-the-rainbow-hue"_spr));
        if (!data) {
            data = HueData::create(getRandomHueShift());
            this->setUserObject("taste-the-rainbow-hue"_spr, data);
        }
        colorizeBMFont(this, data->hue);
    }
    void setString(const char* newString) {
        CCLabelBMFont::setString(newString);
        if (PlayLayer::get() || LevelEditorLayer::get()) return;
        auto data = typeinfo_cast<HueData*>(this->getUserObject("taste-the-rainbow-hue"_spr));
        if (!data) {
            data = HueData::create(getRandomHueShift());
            this->setUserObject("taste-the-rainbow-hue"_spr, data);
        }
        colorizeBMFont(this, data->hue);
    }
};
class $modify(HueTTF, CCLabelTTF) {
    bool initWithString(const char* string, const char* fontName, float fontSize, const CCSize& dimensions, CCTextAlignment hAlignment, CCVerticalTextAlignment vAlignment) {
        if (!CCLabelTTF::initWithString(string, fontName, fontSize, dimensions, hAlignment, vAlignment)) {
            return false;
        }
        if (!PlayLayer::get() && !LevelEditorLayer::get()) {
            auto data = HueData::create(getRandomHueShift());
            this->setUserObject("taste-the-rainbow-hue"_spr, data);
            this->setCascadeColorEnabled(false);
            this->setColor(hueToBrightColor(data->hue));
        }
        return true;
    }
    void setString(const char* label) {
        CCLabelTTF::setString(label);
        if (PlayLayer::get() || LevelEditorLayer::get()) return;
        auto data = typeinfo_cast<HueData*>(this->getUserObject("taste-the-rainbow-hue"_spr));
        if (!data) {
            data = HueData::create(getRandomHueShift());
            this->setUserObject("taste-the-rainbow-hue"_spr, data);
        }
        this->setCascadeColorEnabled(false);
        this->setColor(hueToBrightColor(data->hue));
    }
};
class $modify(HueButton, CCMenuItemSpriteExtra) {
    bool init(CCNode* normalSprite, CCNode* selectedSprite, CCObject* target, SEL_MenuHandler selector) {
        if (!CCMenuItemSpriteExtra::init(normalSprite, selectedSprite, target, selector)) {
            return false;
        }
        applyUnifiedHue(this, getRandomHueShift(), true);
        return true;
    }
};
class $modify(HueNode, CCNode) {
    void addChild(CCNode* child, int zOrder, int tag) {
        CCNode::addChild(child, zOrder, tag);
        if (!PlayLayer::get() && !LevelEditorLayer::get()) {
            applyUnifiedHue(child, getRandomHueShift(), false);
        }
    }
};
class $modify(HueSprite, CCSprite) {
    void draw() {
        if (auto data = typeinfo_cast<HueData*>(this->getUserObject("taste-the-rainbow-hue"_spr))) {
            auto shader = getSharedHueShader();
            this->setShaderProgram(shader);
            shader->use();
            static GLint loc = glGetUniformLocation(shader->getProgram(), "u_hueShift");
            shader->setUniformLocationWith1f(loc, data->hue);
        }
        CCSprite::draw();
    }
};
class $modify(HueGradient, CCLayerGradient) {
    bool initWithColor(const ccColor4B& start, const ccColor4B& end, const CCPoint& v) {
        if (!CCLayerGradient::initWithColor(start, end, v)) {
            return false;
        }
        if (!PlayLayer::get() && !LevelEditorLayer::get()) {
            this->setStartColor(hueToBrightColor(getRandomHueShift()));
            this->setEndColor(hueToBrightColor(getRandomHueShift()));
        }
        return true;
    }
};
