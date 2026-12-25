#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <random>
#include <algorithm>
#include <cmath>
using namespace geode::prelude;
struct WeightedObjectEntry {
    int objectID;
    double weight;
};
struct CheckpointSnapshot {
    CCObject* checkpointPtr;
    std::vector<int> deletedIDs;
    std::vector<WeightedObjectEntry> pool;
};
class ScissorBoxNode : public CCNode {
protected:
    float m_width = 176.0f;
    float m_height = 44.0f;
public:
    static ScissorBoxNode* create(float w, float h) {
        auto ret = new ScissorBoxNode();
        if (ret && ret->init()) {
            ret->m_width = w;
            ret->m_height = h;
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
    void visit() override {
        if (!m_bVisible) return;
        kmGLPushMatrix();
        this->transform();
        CCPoint bottomLeft = this->convertToWorldSpace({ -m_width * 0.5f, -m_height * 0.5f });
        CCPoint topRight = this->convertToWorldSpace({ m_width * 0.5f, m_height * 0.5f });
        auto* view = CCEGLView::sharedOpenGLView();
        GLboolean wasScissor = glIsEnabled(GL_SCISSOR_TEST);
        GLint prevBox[4];
        if (wasScissor) {
            glGetIntegerv(GL_SCISSOR_BOX, prevBox);
        } else {
            glEnable(GL_SCISSOR_TEST);
        }
        view->setScissorInPoints(
            bottomLeft.x,
            bottomLeft.y,
            std::max(0.f, topRight.x - bottomLeft.x),
            std::max(0.f, topRight.y - bottomLeft.y)
        );
        CCNode::visit();
        if (wasScissor) {
            glScissor(prevBox[0], prevBox[1], prevBox[2], prevBox[3]);
        } else {
            glDisable(GL_SCISSOR_TEST);
        }
        kmGLPopMatrix();
    }
};
class DeletionHudNode : public CCNode {
protected:
    std::vector<WeightedObjectEntry> m_initialPool;
    std::vector<WeightedObjectEntry> m_pool;
    std::vector<CCNode*> m_stripCells;
    CCLabelBMFont* m_statusLabel = nullptr;
    CCNode* m_removedIconHolder = nullptr;
    CCSprite* m_pointer = nullptr;
    ScissorBoxNode* m_clipper = nullptr;
    CCNode* m_strip = nullptr;
    bool m_isSpinning = false;
    float m_spinElapsed = 0.0f;
    float m_spinTargetX = 0.0f;
    int m_lastPassedSlot = 0;
    int m_pendingWinnerIndex = -1;
    int m_pendingWinnerID = -1;
    int m_lastRemovedID = -1;
    std::function<void(int)> m_onDeleteObject;
    std::function<void()> m_onTickCheckpoints;
    static constexpr float SPIN_SECONDS = 5.0f;
    static constexpr float SLOT_WIDTH = 44.0f;
    static constexpr float BOX_WIDTH = 176.0f;
    static constexpr float BOX_HEIGHT = 44.0f;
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
        auto bg = CCLayerColor::create({ 14, 14, 18, 200 }, BOX_WIDTH + 6.f, BOX_HEIGHT + 6.f);
        bg->ignoreAnchorPointForPosition(false);
        bg->setAnchorPoint({ 0.5f, 0.5f });
        bg->setPosition({ 0.f, 0.f });
        this->addChild(bg, 1);
        m_clipper = ScissorBoxNode::create(BOX_WIDTH, BOX_HEIGHT);
        m_clipper->setPosition({ 0.f, 0.f });
        this->addChild(m_clipper, 2);
        m_strip = CCNode::create();
        m_strip->setPosition({ 0.f, 0.f });
        m_clipper->addChild(m_strip, 1);
        auto leftFade = CCLayerGradient::create({ 10, 10, 14, 220 }, { 10, 10, 14, 0 }, { 1.f, 0.f });
        leftFade->setContentSize({ 26.f, BOX_HEIGHT });
        leftFade->setPosition({ -BOX_WIDTH * 0.5f, -BOX_HEIGHT * 0.5f });
        m_clipper->addChild(leftFade, 3);
        auto rightFade = CCLayerGradient::create({ 10, 10, 14, 220 }, { 10, 10, 14, 0 }, { -1.f, 0.f });
        rightFade->setContentSize({ 26.f, BOX_HEIGHT });
        rightFade->setPosition({ BOX_WIDTH * 0.5f - 26.f, -BOX_HEIGHT * 0.5f });
        m_clipper->addChild(rightFade, 3);
        auto frameNode = CCDrawNode::create();
        float hw = BOX_WIDTH * 0.5f + 2.f;
        float hh = BOX_HEIGHT * 0.5f + 2.f;
        CCPoint border[4] = {
            { -hw, -hh },
            { hw, -hh },
            { hw, hh },
            { -hw, hh }
        };
        frameNode->drawPolygon(border, 4, { 0.f, 0.f, 0.f, 0.f }, 1.5f, { 1.f, 0.82f, 0.25f, 0.9f });
        frameNode->drawSegment({ 0.f, -hh }, { 0.f, hh }, 1.0f, { 1.f, 0.35f, 0.35f, 0.75f });
        this->addChild(frameNode, 4);
        m_pointer = CCSprite::createWithSpriteFrameName("edit_upBtn_001.png");
        if (m_pointer) {
            m_pointer->setAnchorPoint({ 0.5f, 0.5f });
            m_pointer->setRotation(180.f);
            m_pointer->setScale(0.55f);
            m_pointer->setPosition({ 0.f, BOX_HEIGHT * 0.5f + 8.f });
            this->addChild(m_pointer, 5);
        }
        m_statusLabel = CCLabelBMFont::create("SPINNING...", "bigFont.fnt");
        m_statusLabel->setScale(0.42f);
        m_statusLabel->setPosition({ 0.f, BOX_HEIGHT * 0.5f + 23.f });
        this->addChild(m_statusLabel, 5);
        m_removedIconHolder = CCNode::create();
        m_removedIconHolder->setPosition({ 0.f, BOX_HEIGHT * 0.5f + 23.f });
        this->addChild(m_removedIconHolder, 5);
        this->scheduleUpdate();
        startSpin();
        return true;
    }
    CCNode* createSlotNode(int objID, float targetVisualPx, int tileParity) {
        auto cell = CCNode::create();
        if (tileParity >= 0) {
            auto tile = CCDrawNode::create();
            float hw = SLOT_WIDTH * 0.5f;
            float hh = BOX_HEIGHT * 0.5f;
            CCPoint rect[4] = {
                { -hw, -hh },
                { hw, -hh },
                { hw, hh },
                { -hw, hh }
            };
            ccColor4F fill = (tileParity % 2 == 0)
                ? ccColor4F{ 0.38f, 0.11f, 0.14f, 0.55f }
                : ccColor4F{ 0.14f, 0.15f, 0.19f, 0.55f };
            tile->drawPolygon(rect, 4, fill, 0.5f, { 1.f, 1.f, 1.f, 0.14f });
            cell->addChild(tile, 0);
        }
        auto iconWrap = CCNode::create();
        iconWrap->setTag(10);
        cell->addChild(iconWrap, 1);
        const char* frameName = ObjectToolbox::sharedState()->intKeyToFrame(objID);
        CCSprite* sprite = nullptr;
        if (frameName && CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName(frameName)) {
            sprite = CCSprite::createWithSpriteFrameName(frameName);
        }
        if (sprite) {
            sprite->setAnchorPoint({ 0.5f, 0.5f });
            auto texSize = sprite->getTextureRect().size;
            float maxDim = std::max(texSize.width, texSize.height);
            if (maxDim <= 0.f) {
                maxDim = std::max(sprite->getContentWidth(), sprite->getContentHeight());
            }
            if (maxDim > 0.f) {
                sprite->setScale(std::max(0.2f, targetVisualPx / maxDim));
            }
            sprite->setPosition({ 0.f, 0.f });
            iconWrap->addChild(sprite, 1);
        } else if (auto* preview = GameObject::createWithKey(objID)) {
            preview->customSetup();
            preview->updateMainColor({ 255, 255, 255 });
            preview->updateSecondaryColor({ 255, 255, 255 });
            preview->setAnchorPoint({ 0.5f, 0.5f });
            auto rect = preview->getObjectRect();
            float maxDim = std::max(rect.size.width, rect.size.height);
            if (maxDim <= 0.f) maxDim = 30.f;
            preview->setScale(std::max(0.2f, targetVisualPx / maxDim));
            preview->setPosition({ 0.f, 0.f });
            iconWrap->addChild(preview, 1);
        }
        return cell;
    }
    void updateRemovedBanner(int objID) {
        m_lastRemovedID = objID;
        m_removedIconHolder->removeAllChildren();
        if (objID <= 0) {
            m_statusLabel->setColor({ 255, 255, 255 });
            m_statusLabel->setPosition({ 0.f, BOX_HEIGHT * 0.5f + 23.f });
            m_statusLabel->setString(m_pool.empty() ? "EMPTY" : "SPINNING...");
            return;
        }
        m_statusLabel->setColor({ 255, 90, 90 });
        m_statusLabel->setString("REMOVED:");
        float labelWidth = m_statusLabel->getScaledContentWidth();
        float totalWidth = labelWidth + 24.f;
        m_statusLabel->setPosition({ -totalWidth * 0.5f + labelWidth * 0.5f, BOX_HEIGHT * 0.5f + 23.f });
        auto* miniIcon = createSlotNode(objID, 16.f, -1);
        miniIcon->setPosition({ totalWidth * 0.5f - 9.f, 0.f });
        m_removedIconHolder->addChild(miniIcon);
        m_statusLabel->stopAllActions();
        m_statusLabel->setScale(0.52f);
        m_statusLabel->runAction(CCEaseBackOut::create(CCScaleTo::create(0.25f, 0.42f)));
    }
    const std::vector<WeightedObjectEntry>& getPool() const {
        return m_pool;
    }
    void restoreState(const std::vector<WeightedObjectEntry>& pool, int lastRemovedID) {
        m_strip->removeAllChildren();
        m_stripCells.clear();
        m_strip->setPosition({ 0.f, 0.f });
        m_isSpinning = false;
        m_spinElapsed = 0.0f;
        m_lastPassedSlot = 0;
        m_pendingWinnerIndex = -1;
        m_pendingWinnerID = -1;
        m_pool = pool;
        updateRemovedBanner(lastRemovedID);
        if (!m_pool.empty()) {
            startSpin();
        }
    }
    void resetPool() {
        restoreState(m_initialPool, -1);
    }
    void startSpin() {
        if (m_isSpinning) return;
        if (m_pool.empty()) {
            m_strip->removeAllChildren();
            m_stripCells.clear();
            if (m_lastRemovedID <= 0) {
                m_statusLabel->setString("EMPTY");
            }
            return;
        }
        m_isSpinning = true;
        m_spinElapsed = 0.0f;
        m_lastPassedSlot = 0;
        static std::mt19937 rng(std::random_device{}());
        std::vector<double> weights;
        weights.reserve(m_pool.size());
        for (const auto& entry : m_pool) {
            weights.push_back(entry.weight);
        }
        std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
        m_pendingWinnerIndex = static_cast<int>(dist(rng));
        m_pendingWinnerID = m_pool[m_pendingWinnerIndex].objectID;
        int n = static_cast<int>(m_pool.size());
        int targetSlot = 36;
        int startOffset = ((m_pendingWinnerIndex - targetSlot) % n + n) % n;
        m_strip->removeAllChildren();
        m_stripCells.clear();
        m_strip->setPosition({ 0.f, 0.f });
        for (int s = -3; s <= targetSlot + 3; ++s) {
            int idx = (((startOffset + s) % n) + n) % n;
            int parity = ((s % 2) + 2) % 2;
            auto* cell = createSlotNode(m_pool[idx].objectID, 25.f, parity);
            cell->setPosition({ s * SLOT_WIDTH, 0.f });
            m_strip->addChild(cell);
            m_stripCells.push_back(cell);
        }
        m_spinTargetX = -targetSlot * SLOT_WIDTH;
    }
    void updateCenterSlotPop(float stripX) {
        for (auto* cell : m_stripCells) {
            if (!cell) continue;
            auto* iconWrap = cell->getChildByTag(10);
            if (!iconWrap) continue;
            float distFromCenter = std::abs(cell->getPositionX() + stripX);
            float factor = std::max(0.0f, 1.0f - (distFromCenter / SLOT_WIDTH));
            iconWrap->setScale(1.0f + (0.20f * factor));
        }
    }
    void playTick(float progress) {
        static std::mt19937 rng(std::random_device{}());
        std::uniform_real_distribution<float> jitter(-0.08f, 0.08f);
        float pitch = 0.80f + (progress * 0.45f) + jitter(rng);
        FMODAudioEngine::sharedEngine()->playEffect("counter003.ogg", pitch, 0.0f, 0.35f);
        if (m_pointer) {
            m_pointer->stopAllActions();
            m_pointer->setPosition({ 0.f, BOX_HEIGHT * 0.5f + 5.f });
            m_pointer->runAction(CCMoveTo::create(0.08f, { 0.f, BOX_HEIGHT * 0.5f + 8.f }));
        }
    }
    void onSpinFinished() {
        int deletedID = m_pendingWinnerID;
        if (deletedID > 0) {
            if (m_onDeleteObject) {
                m_onDeleteObject(deletedID);
            }
            updateRemovedBanner(deletedID);
        }
        if (m_pendingWinnerIndex >= 0 && m_pendingWinnerIndex < static_cast<int>(m_pool.size())) {
            int nextStart = m_pendingWinnerIndex;
            m_pool.erase(m_pool.begin() + m_pendingWinnerIndex);
            if (!m_pool.empty()) {
                nextStart %= static_cast<int>(m_pool.size());
                std::rotate(m_pool.begin(), m_pool.begin() + nextStart, m_pool.end());
            }
        }
        m_pendingWinnerIndex = -1;
        m_pendingWinnerID = -1;
        m_isSpinning = false;
        startSpin();
    }
    void deleteRandomObjects(int count) {
        if (m_pool.empty()) return;
        static std::mt19937 rng(std::random_device{}());
        int lastDeleted = -1;
        for (int c = 0; c < count && !m_pool.empty(); ++c) {
            std::vector<double> weights;
            weights.reserve(m_pool.size());
            for (const auto& entry : m_pool) {
                weights.push_back(entry.weight);
            }
            std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
            size_t pickedIdx = dist(rng);
            lastDeleted = m_pool[pickedIdx].objectID;
            if (m_onDeleteObject) {
                m_onDeleteObject(lastDeleted);
            }
            m_pool.erase(m_pool.begin() + pickedIdx);
            if (!m_pool.empty()) {
                size_t rot = pickedIdx % m_pool.size();
                std::rotate(m_pool.begin(), m_pool.begin() + rot, m_pool.end());
            }
        }
        if (lastDeleted != -1) {
            updateRemovedBanner(lastDeleted);
        }
        m_isSpinning = false;
        m_pendingWinnerIndex = -1;
        m_pendingWinnerID = -1;
        startSpin();
    }
    void update(float dt) override {
        if (m_onTickCheckpoints) {
            m_onTickCheckpoints();
        }
        if (!m_isSpinning) return;
        m_spinElapsed += dt;
        float t = std::min(1.0f, m_spinElapsed / SPIN_SECONDS);
        float inv = 1.0f - t;
        float eased = 1.0f - (inv * inv);
        float newX = m_spinTargetX * eased;
        m_strip->setPositionX(newX);
        updateCenterSlotPop(newX);
        int currentSlot = static_cast<int>(std::floor((-newX + SLOT_WIDTH * 0.5f) / SLOT_WIDTH));
        if (currentSlot > m_lastPassedSlot) {
            m_lastPassedSlot = currentSlot;
            playTick(t);
        }
        if (t >= 1.0f) {
            onSpinFinished();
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
                m_fields->m_hud->getPool()
            });
        }
        enforceDeletedObjects();
    }
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        m_isTestMode = true;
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
            hud->setPosition({ winSize.width * 0.5f, 34.f });
            m_uiLayer->addChild(hud, 100);
            m_fields->m_hud = hud;
        }
    }
    void deleteObjectsByID(int objID) {
        if (m_fields->m_groupedObjects.find(objID) == m_fields->m_groupedObjects.end()) return;
        m_fields->m_deletedIDs.push_back(objID);
        setObjectsDeletedState(objID, true);
        FMODAudioEngine::sharedEngine()->playEffect("explode_11.ogg", 1.1f, 0.0f, 1.0f);
    }
    void levelComplete() {
        m_isTestMode = true;
        PlayLayer::levelComplete();
    }
    void resetLevel() {
        std::vector<int> prevDeleted = m_fields->m_deletedIDs;
        PlayLayer::resetLevel();
        m_isTestMode = true;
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
                int lastID = snap.deletedIDs.empty() ? -1 : snap.deletedIDs.back();
                m_fields->m_hud->restoreState(snap.pool, lastID);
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
