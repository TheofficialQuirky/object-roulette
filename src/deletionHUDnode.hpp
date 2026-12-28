#pragma once
#include <Geode/Geode.hpp>
#include "youtubechatpoller.hpp"
#include <vector>
#include <random>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <span>
struct WeightedObjectEntry {
	int objectID;
	double weight;
};
struct VoteCandidate {
	int objectID;
	int votes = 0;
	cocos2d::CCLabelBMFont* countLabel = nullptr;
};
struct CheckpointSnapshot {
	cocos2d::CCObject* checkpointPtr = nullptr;
	std::vector<int> deletedIDs;
	std::vector<WeightedObjectEntry> pool;
	int eventCount = 0;
};
class DeletionHudNode : public cocos2d::CCNode {
protected:
	std::vector<WeightedObjectEntry> m_initialPool;
	std::vector<WeightedObjectEntry> m_pool;
	std::vector<cocos2d::CCNode*> m_stripCells;
	std::vector<VoteCandidate> m_voteCandidates;
	std::vector<int> m_lastRemovedIDs;
	YouTubeChatPoller m_ytPoller;
	cocos2d::CCNode* m_spinnerContainer = nullptr;
	cocos2d::CCNode* m_voteContainer = nullptr;
	cocos2d::CCLabelBMFont* m_statusLabel = nullptr;
	cocos2d::CCLabelBMFont* m_voteTimerLabel = nullptr;
	cocos2d::CCNode* m_removedIconHolder = nullptr;
	cocos2d::CCSprite* m_pointer = nullptr;
	cocos2d::CCNode* m_strip = nullptr;
	bool m_isSpinning = false;
	bool m_isVoting = false;
	float m_spinElapsed = 0.f;
	float m_spinDuration = 5.f;
	float m_spinTargetX = 0.f;
	float m_voteElapsed = 0.f;
	float m_voteDuration = 15.f;
	int m_lastPassedSlot = 0;
	int m_pendingWinnerIndex = -1;
	int m_pendingWinnerID = -1;
	int m_eventCount = 0;
	int m_activeVoteRows = 2;
	std::function<void(int)> m_onDeleteObject;
	std::function<void()> m_onTickCheckpoints;
	static constexpr float SLOT_WIDTH = 44.f;
	static constexpr float BOX_WIDTH = 176.f;
	static constexpr float BOX_HEIGHT = 44.f;
	static constexpr float VOTE_CELL_W = 34.f;
	static constexpr float VOTE_CELL_H = 38.f;
	static constexpr float VOTE_GAP = 4.f;
	static std::mt19937& rng();
	static int pickWeightedIndex(std::span<const WeightedObjectEntry> pool);
	static cocos2d::CCLayerColor* makeCenteredBox(cocos2d::ccColor4B color, float w, float h);
	float getBannerY() const;
	void showPanel(bool showVote, bool animate);
	cocos2d::CCNode* createSlotNode(int objID, float targetPx);
	void updateRemovedBanner(std::span<const int> objIDs, bool popScale, bool slidePos);
	std::vector<int> getSortedVoteOrder(bool shuffleTies) const;
	void applyChatVoteChange(int prevIndex, int newIndex);
	void refreshVoteDisplay();
	void onVoteFinished();
	void onSpinFinished();
public:
	static bool isPersistent();
	static bool isChatVotesEnabled();
	static int getVoteFrequency();
	static float getVoteDuration();
	static float getSpinDuration();
	static int getVoteChoices();
	static int getVoteDeleteCount();
	int getEffectiveDeleteCount() const;
	static DeletionHudNode* create(
		std::vector<WeightedObjectEntry> pool,
		std::function<void(int)> onDelete,
		std::function<void()> onTickCheckpoints
	);
	bool init(
		std::vector<WeightedObjectEntry> pool,
		std::function<void(int)> onDelete,
		std::function<void()> onTickCheckpoints
	);
	const std::vector<WeightedObjectEntry>& getPool() const { return m_pool; }
	int getEventCount() const { return m_eventCount; }
	void restoreState(const std::vector<WeightedObjectEntry>& pool, const std::vector<int>& lastRemovedIDs, int eventCount);
	void resetPool();
	void startNextEvent(bool animateSwap = true);
	void startSpin(bool animateSwap = true);
	void startVoteRound(bool animateSwap = true);
	void update(float dt) override;
};
#include "DeletionHudNode.hpp"
using namespace geode::prelude;
std::mt19937& DeletionHudNode::rng() {
	static std::mt19937 gen(std::random_device{}());
	return gen;
}
int DeletionHudNode::pickWeightedIndex(std::span<const WeightedObjectEntry> pool) {
	std::vector<double> weights;
	weights.reserve(pool.size());
	for (auto const& entry : pool) {
		weights.push_back(entry.weight);
	}
	std::discrete_distribution<int> dist(weights.begin(), weights.end());
	return dist(rng());
}
CCLayerColor* DeletionHudNode::makeCenteredBox(ccColor4B color, float w, float h) {
	auto* box = CCLayerColor::create(color, w, h);
	box->ignoreAnchorPointForPosition(false);
	box->setAnchorPoint({0.5f, 0.5f});
	return box;
}
bool DeletionHudNode::isPersistent() {
	return Mod::get()->getSettingValue<bool>("persistent");
}
bool DeletionHudNode::isChatVotesEnabled() {
	return isPersistent() && Mod::get()->getSettingValue<bool>("enable-chat-votes");
}
int DeletionHudNode::getVoteFrequency() {
	return std::max<int>(1, Mod::get()->getSettingValue<int64_t>("chat-vote-frequency"));
}
float DeletionHudNode::getVoteDuration() {
	return std::max<float>(1.f, Mod::get()->getSettingValue<double>("chat-vote-duration"));
}
float DeletionHudNode::getSpinDuration() {
	return std::max<float>(0.2f, Mod::get()->getSettingValue<double>("spin-duration"));
}
int DeletionHudNode::getVoteChoices() {
	return std::clamp<int>(Mod::get()->getSettingValue<int64_t>("chat-vote-choices"), 2, 10);
}
int DeletionHudNode::getVoteDeleteCount() {
	return std::clamp<int>(Mod::get()->getSettingValue<int64_t>("chat-vote-delete-count"), 1, 9);
}
int DeletionHudNode::getEffectiveDeleteCount() const {
	int total = m_voteCandidates.size();
	if (total <= 1) return std::max(0, total);
	return std::clamp(getVoteDeleteCount(), 1, total - 1);
}
DeletionHudNode* DeletionHudNode::create(
	std::vector<WeightedObjectEntry> pool,
	std::function<void(int)> onDelete,
	std::function<void()> onTickCheckpoints
) {
	auto* ret = new DeletionHudNode();
	if (ret->init(std::move(pool), std::move(onDelete), std::move(onTickCheckpoints))) {
		ret->autorelease();
		return ret;
	}
	delete ret;
	return nullptr;
}
bool DeletionHudNode::init(
	std::vector<WeightedObjectEntry> pool,
	std::function<void(int)> onDelete,
	std::function<void()> onTickCheckpoints
) {
	if (!CCNode::init()) return false;
	m_initialPool = pool;
	m_pool = std::move(pool);
	m_onDeleteObject = std::move(onDelete);
	m_onTickCheckpoints = std::move(onTickCheckpoints);
	m_ytPoller.setCallback([this](int prevIdx, int newIdx) {
		applyChatVoteChange(prevIdx, newIdx);
	});
	m_spinnerContainer = CCNode::create();
	this->addChild(m_spinnerContainer, 1);
	m_spinnerContainer->addChild(makeCenteredBox({0, 0, 0, 155}, BOX_WIDTH + 6.f, BOX_HEIGHT + 6.f), 1);
	auto* clipper = CCClippingNode::create(makeCenteredBox({255, 255, 255, 255}, BOX_WIDTH, BOX_HEIGHT));
	m_spinnerContainer->addChild(clipper, 2);
	m_strip = CCNode::create();
	clipper->addChild(m_strip, 1);
	auto* frame = CCDrawNode::create();
	float hw = BOX_WIDTH * 0.5f + 2.f;
	float hh = BOX_HEIGHT * 0.5f + 2.f;
	frame->drawRect({-hw, -hh}, {hw, hh}, {0, 0, 0, 0}, 1.5f, {0, 0, 0, 1});
	m_spinnerContainer->addChild(frame, 4);
	if ((m_pointer = CCSprite::createWithSpriteFrameName("edit_upBtn_001.png"))) {
		m_pointer->setRotation(180.f);
		m_pointer->setScale(0.55f);
		m_pointer->setPosition({0.f, BOX_HEIGHT * 0.5f + 8.f});
		m_spinnerContainer->addChild(m_pointer, 5);
	}
	m_voteContainer = CCNode::create();
	m_voteContainer->setPosition({0.f, -150.f});
	m_voteContainer->setVisible(false);
	this->addChild(m_voteContainer, 2);
	float topY = BOX_HEIGHT * 0.5f + 23.f;
	m_statusLabel = CCLabelBMFont::create("SPINNING...", "bigFont.fnt");
	m_statusLabel->setScale(0.42f);
	m_statusLabel->setPosition({0.f, topY});
	this->addChild(m_statusLabel, 5);
	m_removedIconHolder = CCNode::create();
	m_removedIconHolder->setPosition({0.f, topY});
	this->addChild(m_removedIconHolder, 5);
	this->scheduleUpdate();
	startNextEvent(false);
	return true;
}
float DeletionHudNode::getBannerY() const {
	if (!m_isVoting) return BOX_HEIGHT * 0.5f + 23.f;
	float gridH = m_activeVoteRows * VOTE_CELL_H + std::max(0, m_activeVoteRows - 1) * VOTE_GAP;
	float baseY = m_activeVoteRows == 1 ? 4.f : 22.f;
	return baseY + gridH * 0.5f + 29.f;
}
void DeletionHudNode::showPanel(bool showVote, bool animate) {
	m_spinnerContainer->stopAllActions();
	m_voteContainer->stopAllActions();
	if (!animate) {
		m_spinnerContainer->setPosition({0.f, 0.f});
		m_spinnerContainer->setVisible(!showVote);
		m_voteContainer->setPosition({0.f, 0.f});
		m_voteContainer->setVisible(showVote);
		return;
	}
	auto* hideNode = showVote ? m_spinnerContainer : m_voteContainer;
	auto* showNode = showVote ? m_voteContainer : m_spinnerContainer;
	hideNode->runAction(CCSequence::create(
		CCEaseIn::create(CCMoveTo::create(0.22f, {0.f, showVote ? -90.f : -150.f}), 2.f),
		CCHide::create(),
		nullptr
	));
	showNode->setPosition({0.f, showVote ? -150.f : -90.f});
	showNode->runAction(CCSequence::create(
		CCDelayTime::create(0.12f),
		CCShow::create(),
		CCEaseBackOut::create(CCMoveTo::create(0.28f, {0.f, 0.f})),
		nullptr
	));
}
CCNode* DeletionHudNode::createSlotNode(int objID, float targetPx) {
	auto* cell = CCNode::create();
	auto* wrap = CCNode::create();
	wrap->setTag(10);
	cell->addChild(wrap, 1);
	float maxScale = targetPx / 28.f;
	const char* frameName = ObjectToolbox::sharedState()->intKeyToFrame(objID);
	if (frameName && CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName(frameName)) {
		auto* sprite = CCSprite::createWithSpriteFrameName(frameName);
		auto size = sprite->getTextureRect().size;
		float maxDim = std::max({size.width, size.height, sprite->getContentWidth(), sprite->getContentHeight()});
		if (maxDim > 0.f) {
			sprite->setScale(std::clamp(targetPx / maxDim, 0.2f, maxScale));
		}
		wrap->addChild(sprite, 1);
	} else if (auto* preview = GameObject::createWithKey(objID)) {
		preview->customSetup();
		preview->updateMainColor({255, 255, 255});
		preview->updateSecondaryColor({255, 255, 255});
		auto rect = preview->getObjectRect();
		float maxDim = std::max(rect.size.width, rect.size.height);
		preview->setScale(std::clamp(targetPx / (maxDim > 0.f ? maxDim : 30.f), 0.2f, maxScale));
		wrap->addChild(preview, 1);
	}
	return cell;
}
void DeletionHudNode::updateRemovedBanner(std::span<const int> objIDs, bool popScale, bool slidePos) {
	m_lastRemovedIDs.assign(objIDs.begin(), objIDs.end());
	m_removedIconHolder->removeAllChildren();
	float bannerY = getBannerY();
	m_statusLabel->stopAllActions();
	m_statusLabel->setScale(0.42f);
	m_removedIconHolder->stopAllActions();
	auto moveBanner = [&](float labelX) {
		if (slidePos) {
			m_statusLabel->runAction(CCEaseOut::create(CCMoveTo::create(0.24f, {labelX, bannerY}), 2.f));
			m_removedIconHolder->runAction(CCEaseOut::create(CCMoveTo::create(0.24f, {0.f, bannerY}), 2.f));
		} else {
			m_statusLabel->setPosition({labelX, bannerY});
			m_removedIconHolder->setPosition({0.f, bannerY});
		}
	};
	if (objIDs.empty()) {
		m_statusLabel->setColor({255, 255, 255});
		m_statusLabel->setString(m_pool.empty() ? "EMPTY" : "SPINNING...");
		moveBanner(0.f);
		return;
	}
	m_statusLabel->setColor({255, 90, 90});
	m_statusLabel->setString("REMOVED:");
	float labelW = m_statusLabel->getScaledContentWidth();
	bool compact = objIDs.size() > 6;
	float iconStep = compact ? 15.f : 18.f;
	float totalW = labelW + 6.f + objIDs.size() * iconStep;
	moveBanner(-totalW * 0.5f + labelW * 0.5f);
	float firstX = -totalW * 0.5f + labelW + 6.f + iconStep * 0.5f;
	for (size_t i = 0; i < objIDs.size(); ++i) {
		auto* icon = createSlotNode(objIDs[i], compact ? 13.f : 15.f);
		icon->setPosition({firstX + i * iconStep, 0.f});
		m_removedIconHolder->addChild(icon);
	}
	if (popScale) {
		m_statusLabel->setScale(0.52f);
		m_statusLabel->runAction(CCEaseBackOut::create(CCScaleTo::create(0.25f, 0.42f)));
	}
}
void DeletionHudNode::restoreState(const std::vector<WeightedObjectEntry>& pool, const std::vector<int>& lastRemovedIDs, int eventCount) {
	m_ytPoller.endRound();
	m_strip->removeAllChildren();
	m_stripCells.clear();
	m_strip->setPosition({0.f, 0.f});
	m_voteContainer->removeAllChildren();
	m_voteCandidates.clear();
	m_voteTimerLabel = nullptr;
	m_isSpinning = false;
	m_isVoting = false;
	m_pendingWinnerIndex = -1;
	m_pendingWinnerID = -1;
	m_eventCount = eventCount;
	m_pool = pool;
	showPanel(false, false);
	updateRemovedBanner(lastRemovedIDs, false, false);
	if (!m_pool.empty()) startNextEvent(false);
}
void DeletionHudNode::resetPool() {
	restoreState(m_initialPool, {}, 0);
}
void DeletionHudNode::startNextEvent(bool animateSwap) {
	if (m_isSpinning || m_isVoting) return;
	if (m_pool.empty()) {
		m_strip->removeAllChildren();
		m_stripCells.clear();
		showPanel(false, false);
		updateRemovedBanner(m_lastRemovedIDs, false, animateSwap);
		return;
	}
	if (isChatVotesEnabled() && ((m_eventCount + 1) % getVoteFrequency() == 0) && m_pool.size() > 1) {
		startVoteRound(animateSwap);
	} else {
		startSpin(animateSwap);
	}
}
void DeletionHudNode::startSpin(bool animateSwap) {
	bool cameFromVote = m_voteContainer->isVisible();
	m_isVoting = false;
	m_isSpinning = true;
	showPanel(false, animateSwap && cameFromVote);
	updateRemovedBanner(m_lastRemovedIDs, cameFromVote, animateSwap);
	m_spinElapsed = 0.f;
	m_spinDuration = getSpinDuration();
	m_lastPassedSlot = 0;
	m_pendingWinnerIndex = pickWeightedIndex(m_pool);
	m_pendingWinnerID = m_pool[m_pendingWinnerIndex].objectID;
	int n = m_pool.size();
	constexpr int targetSlot = 36;
	int startOffset = ((m_pendingWinnerIndex - targetSlot) % n + n) % n;
	m_strip->removeAllChildren();
	m_stripCells.clear();
	m_strip->setPosition({0.f, 0.f});
	for (int s = -3; s <= targetSlot + 3; ++s) {
		int idx = (((startOffset + s) % n) + n) % n;
		auto* cell = createSlotNode(m_pool[idx].objectID, 25.f);
		cell->setPosition({s * SLOT_WIDTH, 0.f});
		m_strip->addChild(cell);
		m_stripCells.push_back(cell);
	}
	m_spinTargetX = -targetSlot * SLOT_WIDTH;
}
void DeletionHudNode::startVoteRound(bool animateSwap) {
	m_isSpinning = false;
	m_isVoting = true;
	m_voteElapsed = 0.f;
	m_voteDuration = getVoteDuration();
	m_voteContainer->removeAllChildren();
	m_voteCandidates.clear();
	auto tempPool = m_pool;
	int choiceCount = std::min<int>(getVoteChoices(), tempPool.size());
	m_activeVoteRows = choiceCount > 5 ? 2 : 1;
	showPanel(true, animateSwap);
	updateRemovedBanner(m_lastRemovedIDs, false, animateSwap);
	for (int i = 0; i < choiceCount; ++i) {
		int picked = pickWeightedIndex(tempPool);
		m_voteCandidates.push_back({tempPool[picked].objectID, 0, nullptr});
		tempPool.erase(tempPool.begin() + picked);
	}
	int maxCols = std::min(5, choiceCount);
	float gridW = std::max(180.f, maxCols * VOTE_CELL_W + (maxCols - 1) * VOTE_GAP);
	float gridH = m_activeVoteRows * VOTE_CELL_H + (m_activeVoteRows - 1) * VOTE_GAP;
	float baseY = m_activeVoteRows == 1 ? 4.f : 22.f;
	auto* bg = makeCenteredBox({0, 0, 0, 175}, gridW + 8.f, gridH + 22.f);
	bg->setPosition({0.f, baseY + 6.f});
	m_voteContainer->addChild(bg, 1);
	auto* frames = CCDrawNode::create();
	float hw = gridW * 0.5f + 4.f;
	float hh = (gridH + 22.f) * 0.5f;
	frames->drawRect({-hw, baseY + 6.f - hh}, {hw, baseY + 6.f + hh}, {0, 0, 0, 0}, 1.5f, {0, 0, 0, 1});
	m_voteContainer->addChild(frames, 2);
	m_voteTimerLabel = CCLabelBMFont::create(fmt::format("CHAT NUMBER TO VOTE: {:.1f}s", m_voteDuration).c_str(), "bigFont.fnt");
	m_voteTimerLabel->setScale(0.30f);
	m_voteTimerLabel->setPosition({0.f, baseY + gridH * 0.5f + 9.f});
	m_voteContainer->addChild(m_voteTimerLabel, 4);
	float chw = VOTE_CELL_W * 0.5f;
	float chh = VOTE_CELL_H * 0.5f;
	for (int i = 0; i < choiceCount; ++i) {
		int row = i / 5;
		int col = i % 5;
		int colsInRow = std::min(5, choiceCount - row * 5);
		float cx = (col - (colsInRow - 1) * 0.5f) * (VOTE_CELL_W + VOTE_GAP);
		float cy = baseY + ((m_activeVoteRows - 1) * 0.5f - row) * (VOTE_CELL_H + VOTE_GAP) - 2.f;
		frames->drawRect({cx - chw, cy - chh}, {cx + chw, cy + chh}, {0, 0, 0, 0}, 1.f, {1, 1, 1, 0.25f});
		auto* keyLabel = CCLabelBMFont::create(fmt::format("{}", (i + 1) % 10).c_str(), "bigFont.fnt");
		keyLabel->setScale(0.28f);
		keyLabel->setAnchorPoint({0.f, 1.f});
		keyLabel->setPosition({cx - chw + 2.5f, cy + chh - 2.f});
		m_voteContainer->addChild(keyLabel, 5);
		auto* icon = createSlotNode(m_voteCandidates[i].objectID, 18.f);
		icon->setPosition({cx, cy + 2.f});
		m_voteContainer->addChild(icon, 4);
		auto* countLabel = CCLabelBMFont::create("0", "bigFont.fnt");
		countLabel->setScale(0.27f);
		countLabel->setAnchorPoint({0.5f, 0.f});
		countLabel->setPosition({cx, cy - chh + 2.f});
		m_voteContainer->addChild(countLabel, 5);
		m_voteCandidates[i].countLabel = countLabel;
	}
	refreshVoteDisplay();
	m_ytPoller.beginRound();
}
std::vector<int> DeletionHudNode::getSortedVoteOrder(bool shuffleTies) const {
	std::vector<int> order(m_voteCandidates.size());
	for (size_t i = 0; i < order.size(); ++i) {
		order[i] = i;
	}
	if (shuffleTies) std::shuffle(order.begin(), order.end(), rng());
	std::stable_sort(order.begin(), order.end(), [this](int a, int b) {
		return m_voteCandidates[a].votes > m_voteCandidates[b].votes;
	});
	return order;
}
void DeletionHudNode::applyChatVoteChange(int prevIndex, int newIndex) {
	if (!m_isVoting) return;
	int count = m_voteCandidates.size();
	if (prevIndex >= 0 && prevIndex < count) {
		m_voteCandidates[prevIndex].votes = std::max(0, m_voteCandidates[prevIndex].votes - 1);
	}
	if (newIndex >= 0 && newIndex < count) {
		m_voteCandidates[newIndex].votes += 1;
	}
	refreshVoteDisplay();
}
void DeletionHudNode::refreshVoteDisplay() {
	auto order = getSortedVoteOrder(false);
	int cutoff = getEffectiveDeleteCount();
	int boundaryVotes = cutoff > 0 ? m_voteCandidates[order[cutoff - 1]].votes : 0;
	bool tied = order.size() > static_cast<size_t>(cutoff) && m_voteCandidates[order[cutoff]].votes == boundaryVotes;
	for (auto& candidate : m_voteCandidates) {
		if (!candidate.countLabel) continue;
		int v = candidate.votes;
		candidate.countLabel->setString(fmt::format("{}", v).c_str());
		if (v > boundaryVotes || (!tied && v == boundaryVotes && cutoff > 0)) {
			candidate.countLabel->setColor({80, 255, 110});
		} else if (tied && v == boundaryVotes) {
			candidate.countLabel->setColor({255, 225, 65});
		} else {
			candidate.countLabel->setColor({255, 255, 255});
		}
	}
}
void DeletionHudNode::onVoteFinished() {
	m_ytPoller.endRound();
	auto order = getSortedVoteOrder(true);
	int deleteCount = getEffectiveDeleteCount();
	std::vector<int> deletedBatch;
	deletedBatch.reserve(deleteCount);
	for (int k = 0; k < deleteCount; ++k) {
		int objID = m_voteCandidates[order[k]].objectID;
		deletedBatch.push_back(objID);
		if (m_onDeleteObject) m_onDeleteObject(objID);
		std::erase_if(m_pool, [objID](auto const& e) {
			return e.objectID == objID;
		});
	}
	m_eventCount += 1;
	m_isVoting = false;
	m_voteCandidates.clear();
	m_voteTimerLabel = nullptr;
	if (!deletedBatch.empty()) m_lastRemovedIDs = std::move(deletedBatch);
	startNextEvent(true);
}
void DeletionHudNode::onSpinFinished() {
	if (m_pendingWinnerID > 0) {
		if (m_onDeleteObject) m_onDeleteObject(m_pendingWinnerID);
		m_lastRemovedIDs = {m_pendingWinnerID};
	}
	if (m_pendingWinnerIndex >= 0 && m_pendingWinnerIndex < static_cast<int>(m_pool.size())) {
		int nextStart = m_pendingWinnerIndex;
		m_pool.erase(m_pool.begin() + m_pendingWinnerIndex);
		if (!m_pool.empty()) {
			std::rotate(m_pool.begin(), m_pool.begin() + (nextStart % m_pool.size()), m_pool.end());
		}
	}
	m_eventCount += 1;
	m_pendingWinnerIndex = -1;
	m_pendingWinnerID = -1;
	m_isSpinning = false;
	startNextEvent(true);
}
void DeletionHudNode::update(float dt) {
	static auto lastFrameTime = std::chrono::steady_clock::now();
	auto now = std::chrono::steady_clock::now();
	float realDt = std::min(std::chrono::duration<float>(now - lastFrameTime).count(), 0.1f);
	lastFrameTime = now;
	if (m_onTickCheckpoints) m_onTickCheckpoints();
	if (m_isVoting) {
		m_voteElapsed += realDt;
		m_ytPoller.update(realDt);
		if (m_voteTimerLabel) {
			float rem = std::max(0.f, m_voteDuration - m_voteElapsed);
			m_voteTimerLabel->setString(fmt::format("CHAT NUMBER TO VOTE: {:.1f}s", rem).c_str());
		}
		if (m_voteElapsed >= m_voteDuration) onVoteFinished();
		return;
	}
	if (!m_isSpinning) return;
	m_spinElapsed += realDt;
	float t = std::min(1.f, m_spinElapsed / m_spinDuration);
	float inv = 1.f - t;
	float newX = m_spinTargetX * (1.f - inv * inv);
	m_strip->setPositionX(newX);
	for (auto* cell : m_stripCells) {
		if (auto* wrap = cell ? cell->getChildByTag(10) : nullptr) {
			float distFactor = std::max(0.f, 1.f - std::abs(cell->getPositionX() + newX) / SLOT_WIDTH);
			wrap->setScale(1.f + 0.20f * distFactor);
		}
	}
	int currentSlot = std::floor((-newX + SLOT_WIDTH * 0.5f) / SLOT_WIDTH);
	if (currentSlot > m_lastPassedSlot) {
		m_lastPassedSlot = currentSlot;
		std::uniform_real_distribution<float> jitter(-0.08f, 0.08f);
		FMODAudioEngine::sharedEngine()->playEffect("counter003.ogg", 0.80f + t * 0.45f + jitter(rng()), 0.f, 0.35f);
		if (m_pointer) {
			m_pointer->stopAllActions();
			m_pointer->setPosition({0.f, BOX_HEIGHT * 0.5f + 5.f});
			m_pointer->runAction(CCMoveTo::create(0.08f, {0.f, BOX_HEIGHT * 0.5f + 8.f}));
		}
	}
	if (t >= 1.f) onSpinFinished();
}
