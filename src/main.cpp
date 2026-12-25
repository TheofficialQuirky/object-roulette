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
struct VoteCandidate {
    int objectID;
    int votes;
    CCLabelBMFont* countLabel = nullptr;
};
struct CheckpointSnapshot {
    CCObject* checkpointPtr;
    std::vector<int> deletedIDs;
    std::vector<WeightedObjectEntry> pool;
    int eventCount;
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
    std::vector<VoteCandidate> m_voteCandidates;
    std::vector<int> m_lastRemovedIDs;
    CCNode* m_spinnerContainer = nullptr;
    CCNode* m_voteContainer = nullptr;
    CCLabelBMFont* m_statusLabel = nullptr;
    CCLabelBMFont* m_voteTimerLabel = nullptr;
    CCNode* m_removedIconHolder = nullptr;
    CCSprite* m_pointer = nullptr;
    ScissorBoxNode* m_clipper = nullptr;
    CCNode* m_strip = nullptr;
    bool m_isSpinning = false;
    bool m_isVoting = false;
    float m_spinElapsed = 0.0f;
    float m_spinDuration = 5.0f;
    float m_spinTargetX = 0.0f;
    float m_voteElapsed = 0.0f;
    float m_voteDuration = 15.0f;
    float m_simVoteAccum = 0.0f;
    int m_lastPassedSlot = 0;
    int m_pendingWinnerIndex = -1;
    int m_pendingWinnerID = -1;
    int m_eventCount = 0;
    std::function<void(int)> m_onDeleteObject;
    std::function<void()> m_onTickCheckpoints;
    static constexpr int VOTE_CHOICES = 10;
    static constexpr int VOTE_DELETE_COUNT = 5;
    static constexpr float SLOT_WIDTH = 44.0f;
    static constexpr float BOX_WIDTH = 176.0f;
    static constexpr float BOX_HEIGHT = 44.0f;
    static constexpr float VOTE_CELL_W = 34.0f;
    static constexpr float VOTE_CELL_H = 38.0f;
    static constexpr float VOTE_GAP = 4.0f;
public:
    static bool isPersistentEnabled() {
        return Mod::get()->getSettingValue<bool>("persistent");
    }
    static bool isChatVotesEnabled() {
        return isPersistentEnabled() && Mod::get()->getSettingValue<bool>("enable-chat-votes");
    }
    static int getVoteFrequency() {
        return std::max(1, static_cast<int>(Mod::get()->getSettingValue<int64_t>("chat-vote-frequency")));
    }
    static float getConfiguredVoteDuration() {
        return std::max(1.0f, static_cast<float>(Mod::get()->getSettingValue<double>("chat-vote-duration")));
    }
    static float getConfiguredSpinDuration() {
        return std::max(0.2f, static_cast<float>(Mod::get()->getSettingValue<double>("spin-duration")));
    }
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
        m_spinnerContainer = CCNode::create();
        this->addChild(m_spinnerContainer, 1);
        auto bg = CCLayerColor::create({ 0, 0, 0, 155 }, BOX_WIDTH + 6.f, BOX_HEIGHT + 6.f);
        bg->ignoreAnchorPointForPosition(false);
        bg->setAnchorPoint({ 0.5f, 0.5f });
        bg->setPosition({ 0.f, 0.f });
        m_spinnerContainer->addChild(bg, 1);
        m_clipper = ScissorBoxNode::create(BOX_WIDTH, BOX_HEIGHT);
        m_clipper->setPosition({ 0.f, 0.f });
        m_spinnerContainer->addChild(m_clipper, 2);
        m_strip = CCNode::create();
        m_strip->setPosition({ 0.f, 0.f });
        m_clipper->addChild(m_strip, 1);
        auto frameNode = CCDrawNode::create();
        float hw = BOX_WIDTH * 0.5f + 2.f;
        float hh = BOX_HEIGHT * 0.5f + 2.f;
        CCPoint border[4] = {
            { -hw, -hh },
            { hw, -hh },
            { hw, hh },
            { -hw, hh }
        };
        frameNode->drawPolygon(border, 4, { 0.f, 0.f, 0.f, 0.f }, 1.5f, { 0.f, 0.f, 0.f, 1.f });
        m_spinnerContainer->addChild(frameNode, 4);
        m_pointer = CCSprite::createWithSpriteFrameName("edit_upBtn_001.png");
        if (m_pointer) {
            m_pointer->setAnchorPoint({ 0.5f, 0.5f });
            m_pointer->setRotation(180.f);
            m_pointer->setScale(0.55f);
            m_pointer->setPosition({ 0.f, BOX_HEIGHT * 0.5f + 8.f });
            m_spinnerContainer->addChild(m_pointer, 5);
        }
        m_voteContainer = CCNode::create();
        m_voteContainer->setPosition({ 0.f, -150.f });
        m_voteContainer->setVisible(false);
        this->addChild(m_voteContainer, 2);
        m_statusLabel = CCLabelBMFont::create("SPINNING...", "bigFont.fnt");
        m_statusLabel->setScale(0.42f);
        m_statusLabel->setPosition({ 0.f, BOX_HEIGHT * 0.5f + 23.f });
        this->addChild(m_statusLabel, 5);
        m_removedIconHolder = CCNode::create();
        m_removedIconHolder->setPosition({ 0.f, BOX_HEIGHT * 0.5f + 23.f });
        this->addChild(m_removedIconHolder, 5);
        this->scheduleUpdate();
        startNextEvent(false);
        return true;
    }
    float getBannerY() const {
        if (m_isVoting) {
            float gridH = 2 * VOTE_CELL_H + VOTE_GAP;
            return 22.0f + gridH * 0.5f + 29.0f;
        }
        return BOX_HEIGHT * 0.5f + 23.f;
    }
    void transitionPanels(bool showVote) {
        m_spinnerContainer->stopAllActions();
        m_voteContainer->stopAllActions();
        if (showVote) {
            m_spinnerContainer->runAction(CCSequence::create(
                CCEaseIn::create(CCMoveTo::create(0.22f, { 0.f, -90.f }), 2.0f),
                CCHide::create(),
                nullptr
            ));
            m_voteContainer->setPosition({ 0.f, -150.f });
            m_voteContainer->runAction(CCSequence::create(
                CCDelayTime::create(0.12f),
                CCShow::create(),
                CCEaseBackOut::create(CCMoveTo::create(0.28f, { 0.f, 0.f })),
                nullptr
            ));
        } else {
            m_voteContainer->runAction(CCSequence::create(
                CCEaseIn::create(CCMoveTo::create(0.22f, { 0.f, -150.f }), 2.0f),
                CCHide::create(),
                nullptr
            ));
            m_spinnerContainer->setPosition({ 0.f, -90.f });
            m_spinnerContainer->runAction(CCSequence::create(
                CCDelayTime::create(0.12f),
                CCShow::create(),
                CCEaseBackOut::create(CCMoveTo::create(0.28f, { 0.f, 0.f })),
                nullptr
            ));
        }
    }
    CCNode* createSlotNode(int objID, float targetVisualPx) {
        auto cell = CCNode::create();
        auto iconWrap = CCNode::create();
        iconWrap->setTag(10);
        cell->addChild(iconWrap, 1);
        float maxAllowedScale = targetVisualPx / 28.0f;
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
                sprite->setScale(std::clamp(targetVisualPx / maxDim, 0.2f, maxAllowedScale));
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
            preview->setScale(std::clamp(targetVisualPx / maxDim, 0.2f, maxAllowedScale));
            preview->setPosition({ 0.f, 0.f });
            iconWrap->addChild(preview, 1);
        }
        return cell;
    }
    void updateRemovedBanner(const std::vector<int>& objIDs, bool popScale, bool slidePosition) {
        m_lastRemovedIDs = objIDs;
        m_removedIconHolder->removeAllChildren();
        float bannerY = getBannerY();
        m_statusLabel->stopAllActions();
        m_removedIconHolder->stopAllActions();
        if (objIDs.empty()) {
            m_statusLabel->setColor({ 255, 255, 255 });
            m_statusLabel->setString(m_pool.empty() ? "EMPTY" : "SPINNING...");
            if (slidePosition) {
                m_statusLabel->runAction(CCEaseOut::create(CCMoveTo::create(0.24f, { 0.f, bannerY }), 2.0f));
                m_removedIconHolder->runAction(CCEaseOut::create(CCMoveTo::create(0.24f, { 0.f, bannerY }), 2.0f));
            } else {
                m_statusLabel->setPosition({ 0.f, bannerY });
                m_removedIconHolder->setPosition({ 0.f, bannerY });
            }
            return;
        }
        m_statusLabel->setColor({ 255, 90, 90 });
        m_statusLabel->setString("REMOVED:");
        float labelWidth = m_statusLabel->getScaledContentWidth();
        float iconStep = 18.0f;
        float iconsBlockWidth = objIDs.size() * iconStep;
        float totalWidth = labelWidth + 6.0f + iconsBlockWidth;
        float targetLabelX = -totalWidth * 0.5f + labelWidth * 0.5f;
        if (slidePosition) {
            m_statusLabel->runAction(CCEaseOut::create(CCMoveTo::create(0.24f, { targetLabelX, bannerY }), 2.0f));
            m_removedIconHolder->runAction(CCEaseOut::create(CCMoveTo::create(0.24f, { 0.f, bannerY }), 2.0f));
        } else {
            m_statusLabel->setPosition({ targetLabelX, bannerY });
            m_removedIconHolder->setPosition({ 0.f, bannerY });
        }
        float firstIconX = -totalWidth * 0.5f + labelWidth + 6.0f + iconStep * 0.5f;
        for (size_t i = 0; i < objIDs.size(); ++i) {
            auto* miniIcon = createSlotNode(objIDs[i], 15.f);
            miniIcon->setPosition({ firstIconX + i * iconStep, 0.f });
            m_removedIconHolder->addChild(miniIcon);
        }
        if (popScale) {
            m_statusLabel->setScale(0.52f);
            m_statusLabel->runAction(CCEaseBackOut::create(CCScaleTo::create(0.25f, 0.42f)));
        }
    }
    const std::vector<WeightedObjectEntry>& getPool() const {
        return m_pool;
    }
    int getEventCount() const {
        return m_eventCount;
    }
    void restoreState(const std::vector<WeightedObjectEntry>& pool, const std::vector<int>& lastRemovedIDs, int eventCount) {
        m_strip->removeAllChildren();
        m_stripCells.clear();
        m_strip->setPosition({ 0.f, 0.f });
        m_spinnerContainer->stopAllActions();
        m_voteContainer->stopAllActions();
        m_voteContainer->removeAllChildren();
        m_voteContainer->setPosition({ 0.f, -150.f });
        m_voteContainer->setVisible(false);
        m_spinnerContainer->setPosition({ 0.f, 0.f });
        m_spinnerContainer->setVisible(true);
        m_voteCandidates.clear();
        m_voteTimerLabel = nullptr;
        m_isSpinning = false;
        m_isVoting = false;
        m_spinElapsed = 0.0f;
        m_voteElapsed = 0.0f;
        m_lastPassedSlot = 0;
        m_pendingWinnerIndex = -1;
        m_pendingWinnerID = -1;
        m_eventCount = eventCount;
        m_pool = pool;
        updateRemovedBanner(lastRemovedIDs, false, false);
        if (!m_pool.empty()) {
            startNextEvent(false);
        }
    }
    void resetPool() {
        restoreState(m_initialPool, {}, 0);
    }
    void startNextEvent(bool animateSwap = true) {
        if (m_isSpinning || m_isVoting) return;
        if (m_pool.empty()) {
            m_strip->removeAllChildren();
            m_stripCells.clear();
            m_voteContainer->setVisible(false);
            m_spinnerContainer->setVisible(true);
            m_spinnerContainer->setPosition({ 0.f, 0.f });
            updateRemovedBanner(m_lastRemovedIDs, false, animateSwap);
            return;
        }
        int freq = getVoteFrequency();
        if (isChatVotesEnabled() && ((m_eventCount + 1) % freq == 0) && m_pool.size() > 1) {
            startVoteRound(animateSwap);
        } else {
            startSpin(animateSwap);
        }
    }
    void startSpin(bool animateSwap = true) {
        bool cameFromVote = m_voteContainer->isVisible();
        m_isVoting = false;
        m_isSpinning = true;
        if (animateSwap && cameFromVote) {
            transitionPanels(false);
        } else {
            m_voteContainer->setVisible(false);
            m_spinnerContainer->setVisible(true);
            m_spinnerContainer->setPosition({ 0.f, 0.f });
        }
        updateRemovedBanner(m_lastRemovedIDs, cameFromVote, animateSwap);
        m_spinElapsed = 0.0f;
        m_spinDuration = getConfiguredSpinDuration();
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
            auto* cell = createSlotNode(m_pool[idx].objectID, 25.f);
            cell->setPosition({ s * SLOT_WIDTH, 0.f });
            m_strip->addChild(cell);
            m_stripCells.push_back(cell);
        }
        m_spinTargetX = -targetSlot * SLOT_WIDTH;
    }
    void startVoteRound(bool animateSwap = true) {
        m_isSpinning = false;
        m_isVoting = true;
        m_voteElapsed = 0.0f;
        m_voteDuration = getConfiguredVoteDuration();
        m_simVoteAccum = 0.0f;
        m_voteContainer->removeAllChildren();
        m_voteCandidates.clear();
        if (animateSwap) {
            transitionPanels(true);
        } else {
            m_spinnerContainer->setVisible(false);
            m_voteContainer->setVisible(true);
            m_voteContainer->setPosition({ 0.f, 0.f });
        }
        updateRemovedBanner(m_lastRemovedIDs, false, animateSwap);
        static std::mt19937 rng(std::random_device{}());
        std::vector<WeightedObjectEntry> tempPool = m_pool;
        int choiceCount = std::min(VOTE_CHOICES, static_cast<int>(tempPool.size()));
        for (int i = 0; i < choiceCount; ++i) {
            std::vector<double> weights;
            weights.reserve(tempPool.size());
            for (const auto& entry : tempPool) {
                weights.push_back(entry.weight);
            }
            std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
            size_t picked = dist(rng);
            m_voteCandidates.push_back({ tempPool[picked].objectID, 0, nullptr });
            tempPool.erase(tempPool.begin() + picked);
        }
        float gridW = 5 * VOTE_CELL_W + 4 * VOTE_GAP;
        float gridH = 2 * VOTE_CELL_H + VOTE_GAP;
        float baseY = 22.0f;
        auto bg = CCLayerColor::create({ 0, 0, 0, 175 }, gridW + 8.f, gridH + 22.f);
        bg->ignoreAnchorPointForPosition(false);
        bg->setAnchorPoint({ 0.5f, 0.5f });
        bg->setPosition({ 0.f, baseY + 6.f });
        m_voteContainer->addChild(bg, 1);
        auto frameNode = CCDrawNode::create();
        float hw = gridW * 0.5f + 4.f;
        float hh = (gridH + 22.f) * 0.5f;
        CCPoint border[4] = {
            { -hw, baseY + 6.f - hh },
            { hw, baseY + 6.f - hh },
            { hw, baseY + 6.f + hh },
            { -hw, baseY + 6.f + hh }
        };
        frameNode->drawPolygon(border, 4, { 0.f, 0.f, 0.f, 0.f }, 1.5f, { 0.f, 0.f, 0.f, 1.f });
        m_voteContainer->addChild(frameNode, 2);
        m_voteTimerLabel = CCLabelBMFont::create(fmt::format("CHAT NUMBER TO VOTE: {:.1f}s", m_voteDuration).c_str(), "bigFont.fnt");
        m_voteTimerLabel->setScale(0.30f);
        m_voteTimerLabel->setColor({ 255, 220, 80 });
        m_voteTimerLabel->setPosition({ 0.f, baseY + gridH * 0.5f + 9.f });
        m_voteContainer->addChild(m_voteTimerLabel, 4);
        auto cellFrames = CCDrawNode::create();
        m_voteContainer->addChild(cellFrames, 3);
        float chw = VOTE_CELL_W * 0.5f;
        float chh = VOTE_CELL_H * 0.5f;
        for (int i = 0; i < choiceCount; ++i) {
            int col = i % 5;
            int row = i / 5;
            float cx = (col - 2.0f) * (VOTE_CELL_W + VOTE_GAP);
            float cy = baseY + (0.5f - row) * (VOTE_CELL_H + VOTE_GAP) - 2.f;
            CCPoint cellRect[4] = {
                { cx - chw, cy - chh },
                { cx + chw, cy - chh },
                { cx + chw, cy + chh },
                { cx - chw, cy + chh }
            };
            cellFrames->drawPolygon(cellRect, 4, { 0.f, 0.f, 0.f, 0.0f }, 1.0f, { 1.f, 1.f, 1.f, 0.25f });
            int keyDigit = (i + 1) % 10;
            auto keyLabel = CCLabelBMFont::create(fmt::format("{}", keyDigit).c_str(), "bigFont.fnt");
            keyLabel->setScale(0.28f);
            keyLabel->setColor({ 200, 200, 210 });
            keyLabel->setAnchorPoint({ 0.f, 1.f });
            keyLabel->setPosition({ cx - chw + 2.5f, cy + chh - 2.f });
            m_voteContainer->addChild(keyLabel, 5);
            auto* icon = createSlotNode(m_voteCandidates[i].objectID, 18.f);
            icon->setPosition({ cx, cy + 2.f });
            m_voteContainer->addChild(icon, 4);
            auto countLabel = CCLabelBMFont::create("0", "bigFont.fnt");
            countLabel->setScale(0.27f);
            countLabel->setAnchorPoint({ 0.5f, 0.f });
            countLabel->setPosition({ cx, cy - chh + 2.f });
            m_voteContainer->addChild(countLabel, 5);
            m_voteCandidates[i].countLabel = countLabel;
        }
        refreshVoteDisplay();
    }
    void castVote(int index) {
        if (!m_isVoting || index < 0 || index >= static_cast<int>(m_voteCandidates.size())) return;
        m_voteCandidates[index].votes += 1;
        refreshVoteDisplay();
    }
    void refreshVoteDisplay() {
        std::vector<int> order(m_voteCandidates.size());
        for (size_t i = 0; i < order.size(); ++i) {
            order[i] = static_cast<int>(i);
        }
        std::sort(order.begin(), order.end(), [this](int a, int b) {
            if (m_voteCandidates[a].votes != m_voteCandidates[b].votes) {
                return m_voteCandidates[a].votes > m_voteCandidates[b].votes;
            }
            return a < b;
        });
        int n = static_cast<int>(order.size());
        int cutoff = std::min(VOTE_DELETE_COUNT, n);
        int boundaryVotes = (cutoff > 0) ? m_voteCandidates[order[cutoff - 1]].votes : 0;
        bool hasTieAtCutoff = (n > cutoff) && (m_voteCandidates[order[cutoff]].votes == boundaryVotes);
        for (size_t i = 0; i < m_voteCandidates.size(); ++i) {
            auto* lbl = m_voteCandidates[i].countLabel;
            if (!lbl) continue;
            int v = m_voteCandidates[i].votes;
            lbl->setString(fmt::format("{}", v).c_str());
            if (v > boundaryVotes || (!hasTieAtCutoff && v == boundaryVotes && cutoff > 0)) {
                lbl->setColor({ 80, 255, 110 });
            } else if (hasTieAtCutoff && v == boundaryVotes) {
                lbl->setColor({ 255, 225, 65 });
            } else {
                lbl->setColor({ 255, 255, 255 });
            }
        }
    }
    void onVoteFinished() {
        static std::mt19937 rng(std::random_device{}());
        std::vector<int> order(m_voteCandidates.size());
        for (size_t i = 0; i < order.size(); ++i) {
            order[i] = static_cast<int>(i);
        }
        std::shuffle(order.begin(), order.end(), rng);
        std::stable_sort(order.begin(), order.end(), [this](int a, int b) {
            return m_voteCandidates[a].votes > m_voteCandidates[b].votes;
        });
        int deleteCount = std::min(VOTE_DELETE_COUNT, static_cast<int>(order.size()));
        std::vector<int> deletedBatch;
        deletedBatch.reserve(deleteCount);
        for (int k = 0; k < deleteCount; ++k) {
            int objID = m_voteCandidates[order[k]].objectID;
            deletedBatch.push_back(objID);
            if (m_onDeleteObject) {
                m_onDeleteObject(objID);
            }
            m_pool.erase(
                std::remove_if(m_pool.begin(), m_pool.end(), [objID](const WeightedObjectEntry& e) {
                    return e.objectID == objID;
                }),
                m_pool.end()
            );
        }
        m_eventCount += 1;
        m_isVoting = false;
        m_voteCandidates.clear();
        m_voteTimerLabel = nullptr;
        if (!deletedBatch.empty()) {
            m_lastRemovedIDs = deletedBatch;
        }
        startNextEvent(true);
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
            updateRemovedBanner({ deletedID }, true, false);
        }
        if (m_pendingWinnerIndex >= 0 && m_pendingWinnerIndex < static_cast<int>(m_pool.size())) {
            int nextStart = m_pendingWinnerIndex;
            m_pool.erase(m_pool.begin() + m_pendingWinnerIndex);
            if (!m_pool.empty()) {
                nextStart %= static_cast<int>(m_pool.size());
                std::rotate(m_pool.begin(), m_pool.begin() + nextStart, m_pool.end());
            }
        }
        m_eventCount += 1;
        m_pendingWinnerIndex = -1;
        m_pendingWinnerID = -1;
        m_isSpinning = false;
        startNextEvent(true);
    }
    void update(float dt) override {
        if (m_onTickCheckpoints) {
            m_onTickCheckpoints();
        }
        if (m_isVoting) {
            m_voteElapsed += dt;
            m_simVoteAccum += dt;
            if (m_simVoteAccum >= 0.35f && !m_voteCandidates.empty()) {
                m_simVoteAccum = 0.0f;
                static std::mt19937 rng(std::random_device{}());
                std::uniform_int_distribution<int> dist(0, static_cast<int>(m_voteCandidates.size()) - 1);
                castVote(dist(rng));
            }
            float remaining = std::max(0.0f, m_voteDuration - m_voteElapsed);
            if (m_voteTimerLabel) {
                m_voteTimerLabel->setString(fmt::format("CHAT NUMBER TO VOTE: {:.1f}s", remaining).c_str());
            }
            if (m_voteElapsed >= m_voteDuration) {
                onVoteFinished();
            }
            return;
        }
        if (!m_isSpinning) return;
        m_spinElapsed += dt;
        float t = std::min(1.0f, m_spinElapsed / m_spinDuration);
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
                m_fields->m_hud->getPool(),
                m_fields->m_hud->getEventCount()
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
        if (DeletionHudNode::isPersistentEnabled()) {
            enforceDeletedObjects();
            return;
        }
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
                std::vector<int> restoredIcons;
                int take = std::min(5, static_cast<int>(snap.deletedIDs.size()));
                for (int i = static_cast<int>(snap.deletedIDs.size()) - take; i < static_cast<int>(snap.deletedIDs.size()); ++i) {
                    restoredIcons.push_back(snap.deletedIDs[i]);
                }
                m_fields->m_hud->restoreState(snap.pool, restoredIcons, snap.eventCount);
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
