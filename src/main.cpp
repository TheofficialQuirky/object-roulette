#include <Geode/Geode.hpp>
#include <Geode/modify/CCMenuItemSpriteExtra.hpp>
#include <Geode/modify/CCScale9Sprite.hpp>
#include <Geode/modify/CCLayerGradient.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <random>
using namespace geode::prelude;
ccColor3B getRandomHueColor() {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_real_distribution<float> dis(0.0f, 360.0f);
    float h = dis(gen);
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
class $modify(HueButton, CCMenuItemSpriteExtra) {
    bool init(CCNode* normalSprite, CCNode* selectedSprite, CCObject* target, SEL_MenuHandler selector) {
        if (!CCMenuItemSpriteExtra::init(normalSprite, selectedSprite, target, selector)) {
            return false;
        }
        this->setCascadeColorEnabled(true);
        this->setColor(getRandomHueColor());
        return true;
    }
};
class $modify(HueScale9, cocos2d::extension::CCScale9Sprite) {
    bool initWithBatchNode(CCSpriteBatchNode* batchnode, CCRect rect, bool rotated, CCRect capInsets) {
        if (!CCScale9Sprite::initWithBatchNode(batchnode, rect, rotated, capInsets)) {
            return false;
        }
        this->setColor(getRandomHueColor());
        return true;
    }
};
class $modify(HueGradient, CCLayerGradient) {
    bool initWithColor(const ccColor4B& start, const ccColor4B& end, const CCPoint& v) {
        if (!CCLayerGradient::initWithColor(start, end, v)) {
            return false;
        }
        this->setStartColor(getRandomHueColor());
        this->setEndColor(getRandomHueColor());
        return true;
    }
};
class $modify(HueMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) {
            return false;
        }
        if (auto bg = this->getChildByIDRecursive("main-menu-bg")) {
            if (auto bgRGBA = typeinfo_cast<CCNodeRGBA*>(bg)) {
                bgRGBA->setCascadeColorEnabled(true);
            }
            for (auto child : CCArrayExt<CCNode>(bg->getChildren())) {
                if (auto rgba = typeinfo_cast<CCRGBAProtocol*>(child)) {
                    rgba->setColor(getRandomHueColor());
                }
            }
        }
        return true;
    }
};
