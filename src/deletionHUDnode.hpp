#pragma once
#include <Geode/Geode.hpp>
#include "youtubechatpoller.hpp"
#include <vector>
#include <random>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
struct WeightedObjectEntry {
	int objectID;
	double weight;
};
struct VoteCandidate {
	int objectID;
	int votes;
	cocos2d::CCLabelBMFont* countLabel = nullptr;
};
struct CheckpointSnapshot {
	cocos2d::CCObject* checkpointPtr;
	std::vector<int> deletedIDs;
	std::vector<WeightedObjectEntry> pool;
	int eventCount;
};
inline std::mt19937& sharedRng() {
	static std::mt19937 rng(std::random_device{}());
	return rng;
}
inline int pickWeightedIndex(const std::vector<WeightedObjectEntry>& pool) {
	std::vector<double> weights;
	weights.reserve(pool.size());
	for (const auto& entry : pool) weights.push_back(entry.weight);
	std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
	return static_cast<int>(dist(sharedRng()));
}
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
	float m_spinElapsed = 0.0f;
	float m_spinDuration = 5.0f;
	float m_spinTargetX = 0.0f;
	float m_voteElapsed = 0.0f;
	float m_voteDuration = 15.0f;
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
	static bool isPersistent() { return geode::Mod::get()->getSettingValue<bool>("persistent"); }
	static bool isChatVotesEnabled() { return isPersistent() && geode::Mod::get()->getSettingValue<bool>("enable-chat-votes"); }
	static int getVoteFrequency() { return std::max(1, static_cast<int>(geode::Mod::get()->getSettingValue<int64_t>("chat-vote-frequency"))); }
	static float getVoteDuration() { return std::max(1.0f, static_cast<float>(geode::Mod::get()->getSettingValue<double>("chat-vote-duration"))); }
	static float getSpinDuration() { return std::max(0.2f, static_cast<float>(geode::Mod::get()->getSettingValue<double>("spin-duration"))); }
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
		using namespace cocos2d;
		if (!CCNode::init()) return false;
		m_initialPool = pool;
		m_pool = pool;
		m_onDeleteObject = std::move(onDelete);
		m_onTickCheckpoints = std::move(onTickCheckpoints);
		m_ytPoller.setCallback([this](int prevIdx, int newIdx) { applyChatVoteChange(prevIdx, newIdx); });
		m_spinnerContainer = CCNode::create();
		this->addChild(m_spinnerContainer, 1);
		auto bg = CCLayerColor::create({ 0, 0, 0, 155 }, BOX_WIDTH + 6.f, BOX_HEIGHT + 6.f);
		bg->ignoreAnchorPointForPosition(false);
		bg->setAnchorPoint({ 0.5f, 0.5f });
		m_spinnerContainer->addChild(bg, 1);
		auto stencil = CCLayerColor::create({ 255, 255, 255, 255 }, BOX_WIDTH, BOX_HEIGHT);
		stencil->ignoreAnchorPointForPosition(false);
		stencil->setAnchorPoint({ 0.5f, 0.5f });
		auto clipper = CCClippingNode::create(stencil);
		m_spinnerContainer->addChild(clipper, 2);
		m_strip = CCNode::create();
		clipper->addChild(m_strip, 1);
		auto frame = CCDrawNode::create();
		frame->drawRect({ -BOX_WIDTH * 0.5f - 2.f, -BOX_HEIGHT * 0.5f - 2.f }, { BOX_WIDTH * 0.5f + 2.f, BOX_HEIGHT * 0.5f + 2.f }, { 0, 0, 0, 0 }, 1.5f, { 0, 0, 0, 1 });
		m_spinnerContainer->addChild(frame, 4);
		m_pointer = CCSprite::createWithSpriteFrameName("edit_upBtn_001.png");
		if (m_pointer) {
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
