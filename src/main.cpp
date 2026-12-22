#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <unordered_map>
#include <vector>
#include <random>
#include <algorithm>
using namespace geode::prelude;
struct WeightedObjectEntry {
    int objectID;
    double weight;
};
class DeletionHudNode : public CCNode {
protected:
    std::vector<WeightedObjectEntry> m_initialPool;
    std::vector<WeightedObjectEntry> m_pool;
    CCLabelBMFont* m_timerLabel = nullptr;
    CCNode* m_alertContainer = nullptr;
    float m_countdown = 5.0f;
    std::function<void(int)> m_onDeleteObject;
    static constexpr float INTERVAL_SECONDS = 5.0f;
public:
    static DeletionHudNode* create(const std::vector<WeightedObjectEntry>& pool, std::function<void(int)> onDelete) {
        auto ret = new DeletionHudNode();
        if (ret && ret->init(pool, std::move(onDelete))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
    bool init(const std::vector<WeightedObjectEntry>& pool, std::function<void(int)> onDelete) {
        if (!CCNode::init()) return false;
        m_initialPool = pool;
        m_pool = pool;
        m_onDeleteObject = std::move(onDelete);
        m_timerLabel = CCLabelBMFont::create("5.0s", "bigFont.fnt");
        m_timerLabel->setScale(0.55f);
        m_timerLabel->setAnchorPoint({ 1.f, 0.5f });
        m_timerLabel->setPosition({ 0.f, 45.f });
        this->addChild(m_timerLabel, 10);
        m_alertContainer = CCNode::create();
        m_alertContainer->setPosition({ -35.f, -5.f });
        this->addChild(m_alertContainer, 10);
        this->scheduleUpdate();
        return true;
    }
    void resetPool() {
        m_pool = m_initialPool;
        m_countdown = INTERVAL_SECONDS;
        m_alertContainer->removeAllChildren();
        m_timerLabel->setString(m_pool.empty() ? "EMPTY" : "5.0s");
    }
    void showDeletedPreview(int objID) {
        m_alertContainer->removeAllChildren();
        m_alertContainer->stopAllActions();
        m_alertContainer->setScale(1.0f);
        auto bg = CCScale9Sprite::create("square02_001.png");
        bg->setOpacity(150);
        bg->setContentSize({ 74.f, 74.f });
        m_alertContainer->addChild(bg);
        auto label = CCLabelBMFont::create("DELETED", "bigFont.fnt");
        label->setColor({ 255, 80, 80 });
        label->setScale(0.32f);
        label->setPosition({ 0.f, 25.f });
        m_alertContainer->addChild(label, 2);
        if (auto* preview = GameObject::createWithKey(objID)) {
            preview->customSetup();
            preview->updateMainColor({ 255, 255, 255 });
            preview->updateSecondaryColor({ 255, 255, 255 });
            preview->setPosition({ 0.f, -6.f });
            float maxDim = std::max(preview->getContentWidth(), preview->getContentHeight());
            if (maxDim > 0.f) {
                preview->setScale(std::min(1.1f, 36.f / maxDim));
            }
            m_alertContainer->addChild(preview, 2);
        }
        m_alertContainer->setScale(0.2f);
        m_alertContainer->runAction(CCSequence::create(
            CCEaseBackOut::create(CCScaleTo::create(0.25f, 1.0f)),
            CCDelayTime::create(1.8f),
            CCEaseIn::create(CCScaleTo::create(0.2f, 0.0f), 2.0f),
            CCCallFunc::create(m_alertContainer, callfunc_selector(CCNode::removeAllChildren)),
            nullptr
        ));
    }
    void deleteRandomObjects(int count) {
        if (m_pool.empty()) return;
        static std::mt19937 rng(std::random_device{}());
        int lastDeletedID = -1;
        for (int n = 0; n < count && !m_pool.empty(); ++n) {
            std::vector<double> weights;
            weights.reserve(m_pool.size());
            for (const auto& entry : m_pool) {
                weights.push_back(entry.weight);
            }
            std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
            size_t pickedIdx = dist(rng);
            lastDeletedID = m_pool[pickedIdx].objectID;
            if (m_onDeleteObject) {
                m_onDeleteObject(lastDeletedID);
            }
            m_pool.erase(m_pool.begin() + pickedIdx);
        }
        if (lastDeletedID != -1) {
            showDeletedPreview(lastDeletedID);
        }
        if (m_pool.empty()) {
            m_timerLabel->setString("EMPTY");
        }
    }
    void update(float dt) override {
        if (m_pool.empty()) return;
        m_countdown -= dt;
        if (m_countdown <= 0.0f) {
            m_countdown = INTERVAL_SECONDS;
            deleteRandomObjects(1);
        } else {
            m_timerLabel->setString(fmt::format("{:.1f}s", m_countdown).c_str());
        }
    }
};
class $modify(RoulettePlayLayer, PlayLayer) {
    struct Fields {
        std::unordered_map<int, std::vector<GameObject*>> m_groupedObjects;
        std::vector<int> m_deletedIDs;
        DeletionHudNode* m_hud = nullptr;
    };
    static double getGameplayWeight(GameObject* obj) {
        if (!obj || obj->m_objectID <= 0 || obj->m_isTrigger || obj->m_isDecoration || obj->m_isDecoration2) return 0.0;
        switch (obj->m_objectType) {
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
                return 6.0;
            case GameObjectType::Solid:
            case GameObjectType::Slope:
                return 3.0;
            default:
                return 0.0;
        }
    }
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        m_fields->m_groupedObjects.clear();
        m_fields->m_deletedIDs.clear();
        std::vector<WeightedObjectEntry> pool;
        for (auto* obj : CCArrayExt<GameObject*>(m_objects)) {
            double weight = getGameplayWeight(obj);
            if (weight <= 0.0) continue;
            auto& list = m_fields->m_groupedObjects[obj->m_objectID];
            if (list.empty()) {
                pool.push_back({ obj->m_objectID, weight });
            }
            list.push_back(obj);
        }
        if (m_uiLayer) {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            auto hud = DeletionHudNode::create(pool, [this](int objID) {
                this->deleteObjectsByID(objID);
            });
            hud->setPosition({ winSize.width - 18.f, winSize.height * 0.5f });
            m_uiLayer->addChild(hud, 100);
            m_fields->m_hud = hud;
        }
    }
    void deleteObjectsByID(int objID) {
        auto it = m_fields->m_groupedObjects.find(objID);
        if (it == m_fields->m_groupedObjects.end()) return;
        m_fields->m_deletedIDs.push_back(objID);
        for (auto* obj : it->second) {
            if (!obj) continue;
            obj->setVisible(false);
            obj->m_isNoTouch = true;
            obj->m_isDisabled = true;
            obj->m_isDisabled2 = true;
        }
        FMODAudioEngine::sharedEngine()->playEffect("explode_11.ogg");
    }
    void resetLevel() {
        for (int objID : m_fields->m_deletedIDs) {
            auto it = m_fields->m_groupedObjects.find(objID);
            if (it == m_fields->m_groupedObjects.end()) continue;
            for (auto* obj : it->second) {
                if (!obj) continue;
                obj->setVisible(true);
                obj->m_isNoTouch = false;
                obj->m_isDisabled = false;
                obj->m_isDisabled2 = false;
            }
        }
        m_fields->m_deletedIDs.clear();
        PlayLayer::resetLevel();
        if (m_fields->m_hud) {
            m_fields->m_hud->resetPool();
        }
    }
};
