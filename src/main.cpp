#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <unordered_map>
#include <vector>
#include <random>
#include <cmath>
#include <algorithm>
using namespace geode::prelude;
class ObjectWheelNode : public CCNode {
protected:
    std::vector<int> m_pool;
    CCNode* m_spinner = nullptr;
    CCLabelBMFont* m_timerLabel = nullptr;
    float m_countdown = 10.0f;
    bool m_isSpinning = false;
    int m_pendingWinnerIndex = -1;
    std::function<void(int)> m_onDeleteObject;
    static constexpr float WHEEL_RADIUS = 58.0f;
public:
    static ObjectWheelNode* create(const std::vector<int>& objectIDs, std::function<void(int)> onDelete) {
        auto ret = new ObjectWheelNode();
        if (ret && ret->init(objectIDs, std::move(onDelete))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
    bool init(const std::vector<int>& objectIDs, std::function<void(int)> onDelete) {
        if (!CCNode::init()) return false;
        m_pool = objectIDs;
        m_onDeleteObject = std::move(onDelete);
        m_spinner = CCNode::create();
        this->addChild(m_spinner);
        auto pointer = CCSprite::createWithSpriteFrameName("edit_upBtn_001.png");
        if (pointer) {
            pointer->setRotation(90.f);
            pointer->setScale(0.65f);
            pointer->setPosition({ -WHEEL_RADIUS - 10.f, 0.f });
            this->addChild(pointer, 10);
        }
        m_timerLabel = CCLabelBMFont::create("10.0s", "bigFont.fnt");
        m_timerLabel->setScale(0.45f);
        m_timerLabel->setPosition({ 0.f, WHEEL_RADIUS + 18.f });
        this->addChild(m_timerLabel, 10);
        rebuildWheelVisuals();
        this->scheduleUpdate();
        return true;
    }
    void resetPool(const std::vector<int>& objectIDs) {
        m_spinner->stopAllActions();
        m_pool = objectIDs;
        m_pendingWinnerIndex = -1;
        m_isSpinning = false;
        m_countdown = 10.0f;
        rebuildWheelVisuals();
    }
    void rebuildWheelVisuals() {
        m_spinner->removeAllChildren();
        m_spinner->setRotation(0.f);
        size_t count = m_pool.size();
        if (count == 0) {
            m_timerLabel->setString("EMPTY");
            return;
        }
        auto drawNode = CCDrawNode::create();
        m_spinner->addChild(drawNode);
        float sliceAngleRad = (2.0f * M_PI) / static_cast<float>(count);
        for (size_t i = 0; i < count; ++i) {
            float startRad = i * sliceAngleRad;
            float endRad = (i + 1) * sliceAngleRad;
            std::vector<CCPoint> verts = { { 0.f, 0.f } };
            int segments = std::max(3, static_cast<int>(16 / count) + 2);
            for (int s = 0; s <= segments; ++s) {
                float a = startRad + (endRad - startRad) * (static_cast<float>(s) / segments);
                verts.push_back({ std::cos(a) * WHEEL_RADIUS, std::sin(a) * WHEEL_RADIUS });
            }
            ccColor4F fill = (i % 2 == 0)
                ? ccColor4F{ 0.18f, 0.55f, 0.95f, 0.85f }
                : ccColor4F{ 0.92f, 0.30f, 0.35f, 0.85f };
            if (count % 2 == 1 && i == count - 1) {
                fill = { 0.25f, 0.78f, 0.42f, 0.85f };
            }
            drawNode->drawPolygon(verts.data(), verts.size(), fill, 1.0f, { 1.f, 1.f, 1.f, 0.6f });
            int objID = m_pool[i];
            const char* frameName = ObjectToolbox::sharedState()->intKeyToFrame(objID);
            if (frameName) {
                if (auto* icon = CCSprite::createWithSpriteFrameName(frameName)) {
                    float midRad = (startRad + endRad) * 0.5f;
                    float dist = WHEEL_RADIUS * 0.62f;
                    icon->setPosition({ std::cos(midRad) * dist, std::sin(midRad) * dist });
                    float maxDim = std::max(icon->getContentWidth(), icon->getContentHeight());
                    if (maxDim > 0.f) {
                        float targetSize = std::min(22.f, (WHEEL_RADIUS * sliceAngleRad) * 0.65f);
                        icon->setScale(std::max(0.25f, targetSize / maxDim));
                    }
                    icon->setRotation(-CC_RADIANS_TO_DEGREES(midRad));
                    m_spinner->addChild(icon, 2);
                }
            }
        }
    }
    void triggerSpinNow() {
        if (m_isSpinning || m_pool.empty()) return;
        m_isSpinning = true;
        m_timerLabel->setString("SPINNING!");
        static std::mt19937 rng(std::random_device{}());
        std::uniform_int_distribution<size_t> dist(0, m_pool.size() - 1);
        m_pendingWinnerIndex = static_cast<int>(dist(rng));
        float sliceDeg = 360.0f / static_cast<float>(m_pool.size());
        float sliceCenterDeg = (m_pendingWinnerIndex + 0.5f) * sliceDeg;
        float targetRotation = (180.0f - sliceCenterDeg) + (360.0f * 6.0f);
        auto spinAction = CCEaseExponentialOut::create(CCRotateBy::create(5.0f, targetRotation));
        auto finishCallback = CCCallFunc::create(this, callfunc_selector(ObjectWheelNode::onSpinFinished));
        m_spinner->runAction(CCSequence::create(spinAction, finishCallback, nullptr));
    }
    void onSpinFinished() {
        if (m_pendingWinnerIndex >= 0 && m_pendingWinnerIndex < static_cast<int>(m_pool.size())) {
            int deletedID = m_pool[m_pendingWinnerIndex];
            if (m_onDeleteObject) {
                m_onDeleteObject(deletedID);
            }
            m_pool.erase(m_pool.begin() + m_pendingWinnerIndex);
            rebuildWheelVisuals();
        }
        m_pendingWinnerIndex = -1;
        m_isSpinning = false;
        m_countdown = 10.0f;
    }
    void update(float dt) override {
        if (m_isSpinning || m_pool.empty()) return;
        m_countdown -= dt;
        if (m_countdown <= 0.0f) {
            triggerSpinNow();
        } else {
            m_timerLabel->setString(fmt::format("{:.1f}s", m_countdown).c_str());
        }
    }
};
class $modify(RoulettePlayLayer, PlayLayer) {
    struct Fields {
        std::unordered_map<int, std::vector<GameObject*>> m_groupedObjects;
        std::vector<int> m_initialPool;
        ObjectWheelNode* m_wheel = nullptr;
    };
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        m_fields->m_groupedObjects.clear();
        m_fields->m_initialPool.clear();
        for (auto* obj : CCArrayExt<GameObject*>(m_objects)) {
            if (!obj || obj->m_objectID <= 0) continue;
            if (obj->m_objectID == 31 || obj->m_isTrigger) continue;
            const char* frame = ObjectToolbox::sharedState()->intKeyToFrame(obj->m_objectID);
            if (!frame || !CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName(frame)) {
                continue;
            }
            auto& list = m_fields->m_groupedObjects[obj->m_objectID];
            if (list.empty()) {
                m_fields->m_initialPool.push_back(obj->m_objectID);
            }
            list.push_back(obj);
        }
        if (m_fields->m_initialPool.size() > 20) {
            static std::mt19937 rng(std::random_device{}());
            std::shuffle(m_fields->m_initialPool.begin(), m_fields->m_initialPool.end(), rng);
            m_fields->m_initialPool.resize(20);
        }
        if (m_uiLayer) {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            auto wheel = ObjectWheelNode::create(m_fields->m_initialPool, [this](int objID) {
                this->deleteObjectsByID(objID);
            });
            wheel->setPosition({ winSize.width - 75.f, winSize.height * 0.5f });
            m_uiLayer->addChild(wheel, 100);
            m_fields->m_wheel = wheel;
        }
    }
    void deleteObjectsByID(int objID) {
        auto it = m_fields->m_groupedObjects.find(objID);
        if (it == m_fields->m_groupedObjects.end()) return;
        for (auto* obj : it->second) {
            if (!obj) continue;
            this->removeObjectFromSection(obj);
            obj->setVisible(false);
            obj->m_isDisabled = true;
            obj->m_isDisabled2 = true;
        }
        FMODAudioEngine::sharedEngine()->playEffect("explode_11.ogg");
    }
    void resetLevel() {
        PlayLayer::resetLevel();
        for (auto& [id, list] : m_fields->m_groupedObjects) {
            for (auto* obj : list) {
                if (!obj) continue;
                obj->setVisible(true);
                obj->m_isDisabled = false;
                obj->m_isDisabled2 = false;
            }
        }
        if (m_fields->m_wheel) {
            m_fields->m_wheel->resetPool(m_fields->m_initialPool);
        }
    }
};
