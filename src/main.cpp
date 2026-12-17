#include <Geode/Geode.hpp>
#include <Geode/modify/CCMenuItemSpriteExtra.hpp>
#include <Geode/modify/CCScale9Sprite.hpp>
#include <Geode/modify/CCLayerGradient.hpp>
#include <Geode/modify/CCSprite.hpp>
#include <Geode/modify/MenuLayer.hpp>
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
ccColor3B getRandomBrightColor() {
    float h = getRandomHueShift() * 360.0f;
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
void tagHueRecursive(CCNode* node, float hue) {
    if (!node) return;
    if (auto sprite = typeinfo_cast<CCSprite*>(node)) {
        if (!sprite->getBatchNode()) {
            sprite->setUserObject("taste-the-rainbow-hue"_spr, HueData::create(hue));
            sprite->setShaderProgram(getSharedHueShader());
        }
    }
    if (auto children = node->getChildren()) {
        for (auto child : CCArrayExt<CCNode>(children)) {
            tagHueRecursive(child, hue);
        }
    }
}
class $modify(HueSprite, CCSprite) {
    bool initWithFile(const char* pszFilename) {
        if (!CCSprite::initWithFile(pszFilename)) {
            return false;
        }
        if (pszFilename) {
            std::string name(pszFilename);
            if (name.find("GJ_gradientBG") != std::string::npos ||
                name.find("game_bg_") != std::string::npos ||
                name.find("groundSquare_") != std::string::npos) {
                tagHueRecursive(this, getRandomHueShift());
            }
        }
        return true;
    }
    bool initWithSpriteFrameName(const char* pszSpriteFrameName) {
        if (!CCSprite::initWithSpriteFrameName(pszSpriteFrameName)) {
            return false;
        }
        if (pszSpriteFrameName) {
            std::string name(pszSpriteFrameName);
            if (name.find("GJ_logo") != std::string::npos ||
                name.find("GJ_sideArt") != std::string::npos) {
                tagHueRecursive(this, getRandomHueShift());
            }
        }
        return true;
    }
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
class $modify(HueButton, CCMenuItemSpriteExtra) {
    bool init(CCNode* normalSprite, CCNode* selectedSprite, CCObject* target, SEL_MenuHandler selector) {
        if (!CCMenuItemSpriteExtra::init(normalSprite, selectedSprite, target, selector)) {
            return false;
        }
        tagHueRecursive(this, getRandomHueShift());
        return true;
    }
};
class $modify(HueScale9, cocos2d::extension::CCScale9Sprite) {
    bool initWithBatchNode(CCSpriteBatchNode* batchnode, CCRect rect, bool rotated, CCRect capInsets) {
        if (!CCScale9Sprite::initWithBatchNode(batchnode, rect, rotated, capInsets)) {
            return false;
        }
        this->setColor(getRandomBrightColor());
        return true;
    }
};
class $modify(HueGradient, CCLayerGradient) {
    bool initWithColor(const ccColor4B& start, const ccColor4B& end, const CCPoint& v) {
        if (!CCLayerGradient::initWithColor(start, end, v)) {
            return false;
        }
        this->setStartColor(getRandomBrightColor());
        this->setEndColor(getRandomBrightColor());
        return true;
    }
};
class $modify(HueMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) {
            return false;
        }
        if (auto logo = this->getChildByIDRecursive("main-title")) {
            tagHueRecursive(logo, getRandomHueShift());
        }
        if (auto bg = this->getChildByIDRecursive("main-menu-bg")) {
            if (auto children = bg->getChildren()) {
                for (auto child : CCArrayExt<CCNode>(children)) {
                    tagHueRecursive(child, getRandomHueShift());
                }
            }
        }
        return true;
    }
};
