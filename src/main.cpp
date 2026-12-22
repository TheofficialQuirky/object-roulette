#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <random>
#include <algorithm>
using namespace geode::prelude;
struct WeightedObjectEntry {
    int objectID;
    double weight;
};
struct CheckpointSnapshot {
    CCObject* checkpointPtr;
    std::vector<int> deletedIDs;
    std::vector<WeightedObjectEntry> pool;
    float countdown;
};
class DeletionHudNode : public CCNode {
protected:
    std::vector<WeightedObjectEntry> m_initialPool;
    std::vector<WeightedObjectEntry> m_pool;
    CCLabelBMFont* m_timerLabel = nullptr;
    CCNode* m_alertContainer = nullptr;
    float m_countdown = 5.0f;
    std::function<void(int)> m_onDeleteObject;
    std::function<void()> m_onTickCheckpoints;
    static constexpr float INTERVAL_SECONDS = 5.0f;
public:
    static DeletionHudNode* create(const std::vector<WeightedObjectEntry>& pool, std::function<void(int)> onDelete, std::function<void()> onTickCheckpoints) {
        auto ret = new DeletionHudNode();
        if (ret && ret->init(pool, std::move(onDelete), std::move(onTickCheckpoints))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
    bool init(const std::vector<WeightedObjectEntry>& pool, std::function<void(int)> onDelete, std::function<void()> onTickCheckpoints) {
        if (!CCNode::init()) return false;
        m_initialPool = pool;
        m_pool = pool;
        m_onDeleteObject = std::move(onDelete);
        m_onTickCheckpoints = std::move(onTickCheckpoints);
        m_timerLabel = CCLabelBMFont::create("5.0s", "bigFont.fnt");
        m_timerLabel->setScale(0.55f);
        m_timerLabel->setAnchorPoint({ 0.5f, 0.5f });
        m_timerLabel->setPosition({ -35.f, 45.f });
        this->addChild(m_timerLabel, 10);
        m_alertContainer = CCNode::create();
        m_alertContainer->setPosition({ -35.f, -5.f });
        this->addChild(m_alertContainer, 10);
        this->scheduleUpdate();
        return true;
    }
    const std::vector<WeightedObjectEntry>& getPool() const {
        return m_pool;
    }
    float getCountdown() const {
        return m_countdown;
    }
    void restoreState(const std::vector<WeightedObjectEntry>& pool, float countdown) {
        m_pool = pool;
        m_countdown = countdown;
        m_alertContainer->removeAllChildren();
        m_timerLabel->setString(m_pool.empty() ? "EMPTY" : fmt::format("{:.1f}s", m_countdown).c_str());
    }
    void resetPool() {
        restoreState(m_initialPool, INTERVAL_SECONDS);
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
        if (m_onTickCheckpoints) {
            m_onTickCheckpoints();
        }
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
        std::vector<CheckpointSnapshot> m_checkpointStack;
        std::vector<int> m_deletedIDs;
        DeletionHudNode* m_hud = nullptr;
    };
    static double getGameplayWeight(GameObject* obj) {
        if (!obj || obj->m_objectID <= 0 || obj->m_isTrigger) return 0.0;
        if (obj->m_isDecoration || obj->m_isDecoration2 || obj->m_isNoTouch || obj->m_objectType == GameObjectType::Decoration) {
            return 1.0;
        }
        auto rect = obj->getObjectRect();
        if (rect.size.width > 0.0f && rect.size.height > 0.0f) {
            return 3.0;
        }
        return 1.0;
    }
    void setObjectsDeletedState(int objID, bool deleted) {
        auto it = m_fields->m_groupedObjects.find(objID);
        if (it == m_fields->m_groupedObjects.end()) return;
        for (auto* obj : it->second) {
            if (!obj) continue;
            obj->setVisible(!deleted);
            obj->m_isNoTouch = deleted;
            obj->m_isDisabled = deleted;
            obj->m_isDisabled2 = deleted;
        }
    }
    void enforceDeletedObjects() {
        for (int objID : m_fields->m_deletedIDs) {
            setObjectsDeletedState(objID, true);
        }
    }
    void syncCheckpoints() {
        if (!m_checkpointArray || !m_fields->m_hud) return;
        size_t count = m_checkpointArray->count();
        if (count == 0) {
            m_fields->m_checkpointStack.clear();
            enforceDeletedObjects();
            return;
        }
        CCObject* latestCP = m_checkpointArray->lastObject();
        while (!m_fields->m_checkpointStack.empty()) {
            bool stillExists = false;
            for (unsigned int i = 0; i < count; ++i) {
                if (m_checkpointArray->objectAtIndex(i) == m_fields->m_checkpointStack.back().checkpointPtr) {
                    stillExists = true;
                    break;
                }
            }
            if (stillExists) break;
            m_fields->m_checkpointStack.pop_back();
        }
        if (m_fields->m_checkpointStack.empty() || m_fields->m_checkpointStack.back().checkpointPtr != latestCP) {
            m_fields->m_checkpointStack.push_back({
                latestCP,
                m_fields->m_deletedIDs,
                m_fields->m_hud->getPool(),
                m_fields->m_hud->getCountdown()
            });
        }
        enforceDeletedObjects();
    }
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        m_fields->m_groupedObjects.clear();
        m_fields->m_checkpointStack.clear();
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
            auto hud = DeletionHudNode::create(
                pool,
                [this](int objID) {
                    this->deleteObjectsByID(objID);
                },
                [this]() {
                    this->syncCheckpoints();
                }
            );
            hud->setPosition({ winSize.width - 18.f, winSize.height * 0.5f });
            m_uiLayer->addChild(hud, 100);
            m_fields->m_hud = hud;
        }
    }
    void deleteObjectsByID(int objID) {
        if (m_fields->m_groupedObjects.find(objID) == m_fields->m_groupedObjects.end()) return;
        m_fields->m_deletedIDs.push_back(objID);
        setObjectsDeletedState(objID, true);
        FMODAudioEngine::sharedEngine()->playEffect("explode_11.ogg");
    }
    void resetLevel() {
        std::vector<int> prevDeleted = m_fields->m_deletedIDs;
        PlayLayer::resetLevel();
        if (m_checkpointArray && m_checkpointArray->count() > 0 && !m_fields->m_checkpointStack.empty()) {
            const auto& snap = m_fields->m_checkpointStack.back();
            std::unordered_set<int> keepDeleted(snap.deletedIDs.begin(), snap.deletedIDs.end());
            for (int objID : prevDeleted) {
                if (keepDeleted.find(objID) == keepDeleted.end()) {
                    setObjectsDeletedState(objID, false);
                }
            }
            m_fields->m_deletedIDs = snap.deletedIDs;
            enforceDeletedObjects();
            if (m_fields->m_hud) {
                m_fields->m_hud->restoreState(snap.pool, snap.countdown);
            }
        } else {
            for (int objID : prevDeleted) {
                setObjectsDeletedState(objID, false);
            }
            m_fields->m_deletedIDs.clear();
            m_fields->m_checkpointStack.clear();
            if (m_fields->m_hud) {
                m_fields->m_hud->resetPool();
            }
        }
    }
};
