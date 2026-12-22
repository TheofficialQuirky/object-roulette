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
    static constexpr float WHEEL_RADIUS = 185.0f;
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
            pointer->setScale(0.95f);
            pointer->setPosition({ -WHEEL_RADIUS - 12.f, 0.f });
            this->addChild(pointer, 10);
        }
        m_timerLabel = CCLabelBMFont::create("10.0s", "bigFont.fnt");
        m_timerLabel->setScale(0.55f);
        m_timerLabel->setAnchorPoint({ 1.f, 0.5f });
        m_timerLabel->setPosition({ -115.f, 115.f });
        this->addChild(m_timerLabel, 10);
        rebuildWheelVisuals(false);
        this->scheduleUpdate();
        return true;
    }
    void resetPool(const std::vector<int>& objectIDs) {
        m_spinner->stopAllActions();
        m_pool = objectIDs;
        m_pendingWinnerIndex = -1;
        m_isSpinning = false;
        m_countdown = 10.0f;
        rebuildWheelVisuals(false);
    }
    void rebuildWheelVisuals(bool keepRotation) {
        float prevRot = keepRotation ? m_spinner->getRotation() : 0.f;
        m_spinner->removeAllChildren();
        m_spinner->setRotation(prevRot);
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
            int segments = std::max(4, static_cast<int>(36 / count) + 3);
            for (int s = 0; s <= segments; ++s) {
                float a = startRad + (endRad - startRad) * (static_cast<float>(s) / segments);
                verts.push_back({ std::cos(a) * WHEEL_RADIUS, std::sin(a) * WHEEL_RADIUS });
            }
            ccColor4F fill = (i % 2 == 0)
                ? ccColor4F{ 0.16f, 0.52f, 0.92f, 0.9f }
                : ccColor4F{ 0.90f, 0.28f, 0.34f, 0.9f };
            if (count % 2 == 1 && i == count - 1) {
                fill = { 0.22f, 0.75f, 0.40f, 0.9f };
            }
            drawNode->drawPolygon(verts.data(), verts.size(), fill, 1.5f, { 1.f, 1.f, 1.f, 0.75f });
            int objID = m_pool[i];
            if (auto* preview = GameObject::createWithKey(objID)) {
                preview->customSetup();
                preview->updateMainColor({ 255, 255, 255 });
                preview->updateSecondaryColor({ 255, 255, 255 });
                float midRad = (startRad + endRad) * 0.5f;
                float dist = WHEEL_RADIUS * 0.74f;
                preview->setPosition({ std::cos(midRad) * dist, std::sin(midRad) * dist });
                float maxDim = std::max(preview->getContentWidth(), preview->getContentHeight());
                if (maxDim > 0.f) {
                    float arcWidth = (WHEEL_RADIUS * 0.74f) * sliceAngleRad;
                    float targetSize = std::min(34.f, arcWidth * 0.65f);
                    preview->setScale(std::max(0.35f, targetSize / maxDim));
                }
                preview->setRotation(-CC_RADIANS_TO_DEGREES(midRad) + 180.f);
                m_spinner->addChild(preview, 2);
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
        float desiredAngle = 180.0f - sliceCenterDeg;
        float currentNorm = std::fmod(m_spinner->getRotation(), 360.0f);
        if (currentNorm < 0.f) currentNorm += 360.f;
        float desiredNorm = std::fmod(desiredAngle, 360.0f);
        if (desiredNorm < 0.f) desiredNorm += 360.f;
        float delta = desiredNorm - currentNorm;
        if (delta <= 0.f) delta += 360.f;
        float totalSpin = delta + (360.0f * 5.0f);
        auto spinAction = CCEaseExponentialOut::create(CCRotateBy::create(5.0f, totalSpin));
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
            rebuildWheelVisuals(true);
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
    static bool isGameplayObject(GameObject* obj) {
        if (!obj || obj->m_objectID <= 0 || obj->m_isTrigger || obj->m_isDecoration || obj->m_isDecoration2) return false;
        switch (obj->m_objectType) {
            case GameObjectType::Solid:
            case GameObjectType::Hazard:
            case GameObjectType::InverseGravityPortal:
            case GameObjectType::NormalGravityPortal:
            case GameObjectType::ShipPortal:
            case GameObjectType::CubePortal:
            case GameObjectType::BallPortal:
            case GameObjectType::UfoPortal:
            case GameObjectType::WavePortal:
            case GameObjectType::RobotPortal:
            case GameObjectType::SpiderPortal:
            case GameObjectType::SwingPortal:
            case GameObjectType::YellowJumpPad:
            case GameObjectType::PinkJumpPad:
            case GameObjectType::RedJumpPad:
            case GameObjectType::GravityPad:
            case GameObjectType::YellowJumpRing:
            case GameObjectType::PinkJumpRing:
            case GameObjectType::RedJumpRing:
            case GameObjectType::GreenRing:
            case GameObjectType::DashRing:
            case GameObjectType::GravityDashRing:
            case GameObjectType::GravityRing:
            case GameObjectType::DropRing:
            case GameObjectType::CustomRing:
            case GameObjectType::TeleportPortal:
            case GameObjectType::Modifier:
            case GameObjectType::RegularSizePortal:
            case GameObjectType::MiniSizePortal:
            case GameObjectType::DualPortal:
            case GameObjectType::SoloPortal:
            case GameObjectType::InverseMirrorPortal:
            case GameObjectType::NormalMirrorPortal:
            case GameObjectType::Slope:
                return true;
            default:
                return false;
        }
    }
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        m_fields->m_groupedObjects.clear();
        m_fields->m_initialPool.clear();
        for (auto* obj : CCArrayExt<GameObject*>(m_objects)) {
            if (!isGameplayObject(obj)) continue;
            auto& list = m_fields->m_groupedObjects[obj->m_objectID];
            if (list.empty()) {
                m_fields->m_initialPool.push_back(obj->m_objectID);
            }
            list.push_back(obj);
        }
        if (m_fields->m_initialPool.size() > 16) {
            static std::mt19937 rng(std::random_device{}());
            std::shuffle(m_fields->m_initialPool.begin(), m_fields->m_initialPool.end(), rng);
            m_fields->m_initialPool.resize(16);
        }
        if (m_uiLayer) {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            auto wheel = ObjectWheelNode::create(m_fields->m_initialPool, [this](int objID) {
                this->deleteObjectsByID(objID);
            });
            wheel->setPosition({ winSize.width + 105.f, winSize.height * 0.5f });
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
