#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/utils/web.hpp>
#include <matjson.hpp>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <string>
#include <random>
#include <algorithm>
#include <cmath>
#include <cctype>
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
static std::mt19937& sharedRng() {
	static std::mt19937 rng(std::random_device{}());
	return rng;
}
static int pickWeightedIndex(const std::vector<WeightedObjectEntry>& pool) {
	std::vector<double> weights;
	weights.reserve(pool.size());
	for (const auto& entry : pool) {
		weights.push_back(entry.weight);
	}
	std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
	return static_cast<int>(dist(sharedRng()));
}
class YouTubeChatPoller {
protected:
	std::string m_videoId;
	std::string m_apiKey;
	std::string m_continuation;
	bool m_inFlight = false;
	bool m_active = false;
	float m_pollTimer = 0.0f;
	std::unordered_set<std::string> m_seenMessageIds;
	std::unordered_map<std::string, int> m_authorVotes;
	std::function<void(int, int)> m_onVoteChanged;
	static std::string extractVideoId(const std::string& input) {
		std::string s = input;
		while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
		while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
		if (s.empty()) return "";
		const char* markers[] = { "v=", "youtu.be/", "/live/", "/embed/", "/shorts/" };
		for (const char* m : markers) {
			size_t pos = s.find(m);
			if (pos != std::string::npos) {
				pos += std::strlen(m);
				size_t end = s.find_first_of("&#?/ \t\r\n", pos);
				return s.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
			}
		}
		return s;
	}
	static std::string extractBetween(const std::string& text, const std::string& prefix, char endChar) {
		size_t pos = text.find(prefix);
		if (pos == std::string::npos) return "";
		pos += prefix.size();
		size_t end = text.find(endChar, pos);
		if (end == std::string::npos) return "";
		return text.substr(pos, end - pos);
	}
	static int parseVoteDigit(const std::string& msg) {
		size_t i = 0;
		while (i < msg.size() && std::isspace(static_cast<unsigned char>(msg[i]))) ++i;
		if (i >= msg.size() || !std::isdigit(static_cast<unsigned char>(msg[i]))) return -1;
		char digit = msg[i];
		size_t j = i + 1;
		while (j < msg.size() && std::isspace(static_cast<unsigned char>(msg[j]))) ++j;
		if (j != msg.size()) return -1;
		return (digit == '0') ? 9 : (digit - '1');
	}
	void fetchInitialSession() {
		if (m_inFlight || m_videoId.empty()) return;
		m_inFlight = true;
		std::string url = fmt::format("https://youtube.com{}", m_videoId);
		async::spawn([this, url]() -> arc::Future<> {
			web::WebRequest req;
			req.userAgent("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
			auto res = co_await req.get(url);
			m_inFlight = false;
			if (!res.ok()) co_return;
			auto bodyRes = res.string();
			if (!bodyRes) co_return;
			const std::string& html = bodyRes.unwrap();
			std::string key = extractBetween(html, "\"INNERTUBE_API_KEY\":\"", '"');
			std::string cont = extractBetween(html, "\"continuation\":\"", '"');
			if (!key.empty() && !cont.empty()) {
				m_apiKey = key;
				m_continuation = cont;
			}
		});
	}
	void pollContinuation() {
		if (m_inFlight || m_apiKey.empty() || m_continuation.empty()) return;
		m_inFlight = true;
		std::string url = fmt::format("https://youtube.com{}", m_apiKey);
		matjson::Value payload = matjson::makeObject({
			{ "context", matjson::makeObject({
				{ "client", matjson::makeObject({
					{ "clientName", "WEB" },
					{ "clientVersion", "2.20260101.00.00" }
				}) }
			}) },
			{ "continuation", m_continuation }
		});
		async::spawn([this, url, payload = std::move(payload)]() mutable -> arc::Future<> {
			web::WebRequest req;
			req.userAgent("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
			req.bodyJSON(payload);
			auto res = co_await req.post(url);
			m_inFlight = false;
			if (!res.ok()) {
				m_continuation.clear();
				co_return;
			}
			auto jsonRes = res.json();
			if (!jsonRes) co_return;
			const auto& root = jsonRes.unwrap();
			const auto& liveChatCont = root["continuationContents"]["liveChatContinuation"];
			if (liveChatCont["continuations"].isArray()) {
				for (const auto& c : liveChatCont["continuations"].asArray().unwrap()) {
					if (c["invalidationContinuationData"]["continuation"].isString()) {
						m_continuation = c["invalidationContinuationData"]["continuation"].asString().unwrap();
						break;
					}
					if (c["timedContinuationData"]["continuation"].isString()) {
						m_continuation = c["timedContinuationData"]["continuation"].asString().unwrap();
						break;
					}
				}
			}
			if (!m_active || !liveChatCont["actions"].isArray()) co_return;
			for (const auto& act : liveChatCont["actions"].asArray().unwrap()) {
				const auto& renderer = act["addChatItemAction"]["item"]["liveChatTextMessageRenderer"];
				if (!renderer.isObject()) continue;
				std::string msgId = renderer["id"].asString().unwrapOr("");
				if (msgId.empty() || m_seenMessageIds.count(msgId)) continue;
				m_seenMessageIds.insert(msgId);
				std::string authorId = renderer["authorExternalChannelId"].asString().unwrapOr(msgId);
				std::string text;
				if (renderer["message"]["runs"].isArray()) {
					for (const auto& run : renderer["message"]["runs"].asArray().unwrap()) {
						if (run["text"].isString()) text += run["text"].asString().unwrap();
					}
				}
				int choice = parseVoteDigit(text);
				if (choice < 0) continue;
				int prevChoice = -1;
				auto it = m_authorVotes.find(authorId);
				if (it != m_authorVotes.end()) {
					if (it->second == choice) continue;
					prevChoice = it->second;
					it->second = choice;
				} else {
					m_authorVotes[authorId] = choice;
				}
				if (m_onVoteChanged) m_onVoteChanged(prevChoice, choice);
			}
		});
	}
public:
	void setCallback(std::function<void(int, int)> cb) {
		m_onVoteChanged = std::move(cb);
	}
	bool hasStreamConfigured() const {
		return !extractVideoId(Mod::get()->getSettingValue<std::string>("youtube-stream-url")).empty();
	}
	void beginRound() {
		m_active = true;
		m_pollTimer = 0.0f;
		m_authorVotes.clear();
		std::string configuredId = extractVideoId(Mod::get()->getSettingValue<std::string>("youtube-stream-url"));
		if (configuredId != m_videoId) {
			m_videoId = configuredId;
			m_apiKey.clear();
			m_continuation.clear();
			m_seenMessageIds.clear();
		}
		if (m_videoId.empty()) return;
		if (m_continuation.empty()) {
			fetchInitialSession();
		} else {
			pollContinuation();
		}
	}
	void endRound() {
		m_active = false;
		m_authorVotes.clear();
	}
	void update(float dt) {
		if (!m_active || m_videoId.empty()) return;
		m_pollTimer += dt;
		if (m_pollTimer < 1.5f) return;
		m_pollTimer = 0.0f;
		if (m_continuation.empty()) {
			fetchInitialSession();
		} else {
			pollContinuation();
		}
	}
};
class DeletionHudNode : public CCNode {
protected:
	std::vector<WeightedObjectEntry> m_initialPool;
	std::vector<WeightedObjectEntry> m_pool;
	std::vector<CCNode*> m_stripCells;
	std::vector<VoteCandidate> m_voteCandidates;
	std::vector<int> m_lastRemovedIDs;
	YouTubeChatPoller m_ytPoller;
	CCNode* m_spinnerContainer = nullptr;
	CCNode* m_voteContainer = nullptr;
	CCLabelBMFont* m_statusLabel = nullptr;
	CCLabelBMFont* m_voteTimerLabel = nullptr;
	CCNode* m_removedIconHolder = nullptr;
	CCSprite* m_pointer = nullptr;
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
	static bool isPersistent() {
		return Mod::get()->getSettingValue<bool>("persistent");
	}
	static bool isChatVotesEnabled() {
		return isPersistent() && Mod::get()->getSettingValue<bool>("enable-chat-votes");
	}
	static int getVoteFrequency() {
		return std::max(1, static_cast<int>(Mod::get()->getSettingValue<int64_t>("chat-vote-frequency")));
	}
	static float getVoteDuration() {
		return std::max(1.0f, static_cast<float>(Mod::get()->getSettingValue<double>("chat-vote-duration")));
	}
	static float getSpinDuration() {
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
		m_ytPoller.setCallback([this](int prevIdx, int newIdx) {
			this->applyChatVoteChange(prevIdx, newIdx);
		});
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
	float getBannerY() const {
		return m_isVoting ? (22.0f + (2 * VOTE_CELL_H + VOTE_GAP) * 0.5f + 29.0f) : (BOX_HEIGHT * 0.5f + 23.f);
	}
	void transitionPanels(bool showVote) {
		m_spinnerContainer->stopAllActions();
		m_voteContainer->stopAllActions();
		auto* hideNode = showVote ? m_spinnerContainer : m_voteContainer;
		auto* showNode = showVote ? m_voteContainer : m_spinnerContainer;
		float hideY = showVote ? -90.f : -150.f;
		float startY = showVote ? -150.f : -90.f;
		hideNode->runAction(CCSequence::create(CCEaseIn::create(CCMoveTo::create(0.22f, { 0.f, hideY }), 2.0f), CCHide::create(), nullptr));
		showNode->setPosition({ 0.f, startY });
		showNode->runAction(CCSequence::create(CCDelayTime::create(0.12f), CCShow::create(), CCEaseBackOut::create(CCMoveTo::create(0.28f, { 0.f, 0.f })), nullptr));
	}
	CCNode* createSlotNode(int objID, float targetPx) {
		auto cell = CCNode::create();
		auto wrap = CCNode::create();
		wrap->setTag(10);
		cell->addChild(wrap, 1);
		float maxScale = targetPx / 28.0f;
		const char* frameName = ObjectToolbox::sharedState()->intKeyToFrame(objID);
		if (frameName && CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName(frameName)) {
			auto* sprite = CCSprite::createWithSpriteFrameName(frameName);
			auto size = sprite->getTextureRect().size;
			float maxDim = std::max(size.width, size.height);
			if (maxDim <= 0.f) maxDim = std::max(sprite->getContentWidth(), sprite->getContentHeight());
			if (maxDim > 0.f) sprite->setScale(std::clamp(targetPx / maxDim, 0.2f, maxScale));
			wrap->addChild(sprite, 1);
		} else if (auto* preview = GameObject::createWithKey(objID)) {
			preview->customSetup();
			preview->updateMainColor({ 255, 255, 255 });
			preview->updateSecondaryColor({ 255, 255, 255 });
			auto rect = preview->getObjectRect();
			float maxDim = std::max(rect.size.width, rect.size.height);
			preview->setScale(std::clamp(targetPx / (maxDim > 0.f ? maxDim : 30.f), 0.2f, maxScale));
			wrap->addChild(preview, 1);
		}
		return cell;
	}
	void updateRemovedBanner(const std::vector<int>& objIDs, bool popScale, bool slidePos) {
		m_lastRemovedIDs = objIDs;
		m_removedIconHolder->removeAllChildren();
		float bannerY = getBannerY();
		m_statusLabel->stopAllActions();
		m_removedIconHolder->stopAllActions();
		auto moveBanner = [&](float labelX) {
			if (slidePos) {
				m_statusLabel->runAction(CCEaseOut::create(CCMoveTo::create(0.24f, { labelX, bannerY }), 2.0f));
				m_removedIconHolder->runAction(CCEaseOut::create(CCMoveTo::create(0.24f, { 0.f, bannerY }), 2.0f));
			} else {
				m_statusLabel->setPosition({ labelX, bannerY });
				m_removedIconHolder->setPosition({ 0.f, bannerY });
			}
		};
		if (objIDs.empty()) {
			m_statusLabel->setColor({ 255, 255, 255 });
			m_statusLabel->setString(m_pool.empty() ? "EMPTY" : "SPINNING...");
			moveBanner(0.f);
			return;
		}
		m_statusLabel->setColor({ 255, 90, 90 });
		m_statusLabel->setString("REMOVED:");
		float labelW = m_statusLabel->getScaledContentWidth();
		float iconStep = 18.0f;
		float totalW = labelW + 6.0f + objIDs.size() * iconStep;
		moveBanner(-totalW * 0.5f + labelW * 0.5f);
		float firstX = -totalW * 0.5f + labelW + 6.0f + iconStep * 0.5f;
		for (size_t i = 0; i < objIDs.size(); ++i) {
			auto* icon = createSlotNode(objIDs[i], 15.f);
			icon->setPosition({ firstX + i * iconStep, 0.f });
			m_removedIconHolder->addChild(icon);
		}
		if (popScale) {
			m_statusLabel->setScale(0.52f);
			m_statusLabel->runAction(CCEaseBackOut::create(CCScaleTo::create(0.25f, 0.42f)));
		}
	}
	const std::vector<WeightedObjectEntry>& getPool() const { return m_pool; }
	int getEventCount() const { return m_eventCount; }
	void restoreState(const std::vector<WeightedObjectEntry>& pool, const std::vector<int>& lastRemovedIDs, int eventCount) {
		m_ytPoller.endRound();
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
		m_pendingWinnerIndex = -1;
		m_pendingWinnerID = -1;
		m_eventCount = eventCount;
		m_pool = pool;
		updateRemovedBanner(lastRemovedIDs, false, false);
		if (!m_pool.empty()) startNextEvent(false);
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
		if (isChatVotesEnabled() && ((m_eventCount + 1) % getVoteFrequency() == 0) && m_pool.size() > 1) {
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
		m_spinDuration = getSpinDuration();
		m_lastPassedSlot = 0;
		m_pendingWinnerIndex = pickWeightedIndex(m_pool);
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
		m_voteDuration = getVoteDuration();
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
		auto tempPool = m_pool;
		int choiceCount = std::min(VOTE_CHOICES, static_cast<int>(tempPool.size()));
		for (int i = 0; i < choiceCount; ++i) {
			int picked = pickWeightedIndex(tempPool);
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
		auto frames = CCDrawNode::create();
		float hw = gridW * 0.5f + 4.f;
		float hh = (gridH + 22.f) * 0.5f;
		frames->drawRect({ -hw, baseY + 6.f - hh }, { hw, baseY + 6.f + hh }, { 0, 0, 0, 0 }, 1.5f, { 0, 0, 0, 1 });
		m_voteContainer->addChild(frames, 2);
		m_voteTimerLabel = CCLabelBMFont::create(fmt::format("CHAT NUMBER TO VOTE: {:.1f}s", m_voteDuration).c_str(), "bigFont.fnt");
		m_voteTimerLabel->setScale(0.30f);
		m_voteTimerLabel->setColor({ 255, 220, 80 });
		m_voteTimerLabel->setPosition({ 0.f, baseY + gridH * 0.5f + 9.f });
		m_voteContainer->addChild(m_voteTimerLabel, 4);
		float chw = VOTE_CELL_W * 0.5f;
		float chh = VOTE_CELL_H * 0.5f;
		for (int i = 0; i < choiceCount; ++i) {
			float cx = ((i % 5) - 2.0f) * (VOTE_CELL_W + VOTE_GAP);
			float cy = baseY + (0.5f - (i / 5)) * (VOTE_CELL_H + VOTE_GAP) - 2.f;
			frames->drawRect({ cx - chw, cy - chh }, { cx + chw, cy + chh }, { 0, 0, 0, 0 }, 1.0f, { 1, 1, 1, 0.25f });
			auto keyLabel = CCLabelBMFont::create(fmt::format("{}", (i + 1) % 10).c_str(), "bigFont.fnt");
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
		m_ytPoller.beginRound();
	}
	std::vector<int> getSortedVoteOrder(bool shuffleTies) const {
		std::vector<int> order(m_voteCandidates.size());
		for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
		if (shuffleTies) std::shuffle(order.begin(), order.end(), sharedRng());
		std::stable_sort(order.begin(), order.end(), [this](int a, int b) {
			return m_voteCandidates[a].votes > m_voteCandidates[b].votes;
		});
		return order;
	}
	void applyChatVoteChange(int prevIndex, int newIndex) {
		if (!m_isVoting) return;
		if (prevIndex >= 0 && prevIndex < static_cast<int>(m_voteCandidates.size())) {
			m_voteCandidates[prevIndex].votes = std::max(0, m_voteCandidates[prevIndex].votes - 1);
		}
		if (newIndex >= 0 && newIndex < static_cast<int>(m_voteCandidates.size())) {
			m_voteCandidates[newIndex].votes += 1;
		}
		refreshVoteDisplay();
	}
	void refreshVoteDisplay() {
		auto order = getSortedVoteOrder(false);
		int n = static_cast<int>(order.size());
		int cutoff = std::min(VOTE_DELETE_COUNT, n);
		int boundaryVotes = (cutoff > 0) ? m_voteCandidates[order[cutoff - 1]].votes : 0;
		bool tied = (n > cutoff) && (m_voteCandidates[order[cutoff]].votes == boundaryVotes);
		for (size_t i = 0; i < m_voteCandidates.size(); ++i) {
			auto* lbl = m_voteCandidates[i].countLabel;
			if (!lbl) continue;
			int v = m_voteCandidates[i].votes;
			lbl->setString(fmt::format("{}", v).c_str());
			if (v > boundaryVotes || (!tied && v == boundaryVotes && cutoff > 0)) {
				lbl->setColor({ 80, 255, 110 });
			} else if (tied && v == boundaryVotes) {
				lbl->setColor({ 255, 225, 65 });
			} else {
				lbl->setColor({ 255, 255, 255 });
			}
		}
	}
	void onVoteFinished() {
		m_ytPoller.endRound();
		auto order = getSortedVoteOrder(true);
		int deleteCount = std::min(VOTE_DELETE_COUNT, static_cast<int>(order.size()));
		std::vector<int> deletedBatch;
		for (int k = 0; k < deleteCount; ++k) {
			int objID = m_voteCandidates[order[k]].objectID;
			deletedBatch.push_back(objID);
			if (m_onDeleteObject) m_onDeleteObject(objID);
			m_pool.erase(std::remove_if(m_pool.begin(), m_pool.end(), [objID](const auto& e) { return e.objectID == objID; }), m_pool.end());
		}
		m_eventCount += 1;
		m_isVoting = false;
		m_voteCandidates.clear();
		m_voteTimerLabel = nullptr;
		if (!deletedBatch.empty()) m_lastRemovedIDs = deletedBatch;
		startNextEvent(true);
	}
	void onSpinFinished() {
		if (m_pendingWinnerID > 0) {
			if (m_onDeleteObject) m_onDeleteObject(m_pendingWinnerID);
			updateRemovedBanner({ m_pendingWinnerID }, true, false);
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
	void update(float dt) override {
		static auto lastFrameTime = std::chrono::steady_clock::now();
		auto now = std::chrono::steady_clock::now();
		float realDt = std::chrono::duration<float>(now - lastFrameTime).count();
		lastFrameTime = now;
		realDt = std::min(realDt, 0.1f);
		if (m_onTickCheckpoints) m_onTickCheckpoints();
		if (m_isVoting) {
			m_voteElapsed += realDt;
			if (m_ytPoller.hasStreamConfigured()) {
				m_ytPoller.update(realDt);
			} else {
				m_simVoteAccum += realDt;
				if (m_simVoteAccum >= 0.35f && !m_voteCandidates.empty()) {
					m_simVoteAccum = 0.0f;
					std::uniform_int_distribution<int> dist(0, static_cast<int>(m_voteCandidates.size()) - 1);
					applyChatVoteChange(-1, dist(sharedRng()));
				}
			}
			if (m_voteTimerLabel) {
				m_voteTimerLabel->setString(fmt::format("CHAT NUMBER TO VOTE: {:.1f}s", std::max(0.0f, m_voteDuration - m_voteElapsed)).c_str());
			}
			if (m_voteElapsed >= m_voteDuration) onVoteFinished();
			return;
		}
		if (!m_isSpinning) return;
		m_spinElapsed += realDt;
		float t = std::min(1.0f, m_spinElapsed / m_spinDuration);
		float inv = 1.0f - t;
		float newX = m_spinTargetX * (1.0f - inv * inv);
		m_strip->setPositionX(newX);
		for (auto* cell : m_stripCells) {
			if (auto* wrap = cell ? cell->getChildByTag(10) : nullptr) {
				float factor = std::max(0.0f, 1.0f - std::abs(cell->getPositionX() + newX) / SLOT_WIDTH);
				wrap->setScale(1.0f + 0.20f * factor);
			}
		}
		int currentSlot = static_cast<int>(std::floor((-newX + SLOT_WIDTH * 0.5f) / SLOT_WIDTH));
		if (currentSlot > m_lastPassedSlot) {
			m_lastPassedSlot = currentSlot;
			std::uniform_real_distribution<float> jitter(-0.08f, 0.08f);
			FMODAudioEngine::sharedEngine()->playEffect("counter003.ogg", 0.80f + t * 0.45f + jitter(sharedRng()), 0.0f, 0.35f);
			if (m_pointer) {
				m_pointer->stopAllActions();
				m_pointer->setPosition({ 0.f, BOX_HEIGHT * 0.5f + 5.f });
				m_pointer->runAction(CCMoveTo::create(0.08f, { 0.f, BOX_HEIGHT * 0.5f + 8.f }));
			}
		}
		if (t >= 1.0f) onSpinFinished();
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
		if (obj->m_isDecoration || obj->m_isDecoration2 || obj->m_isNoTouch || obj->m_objectType == GameObjectType::Decoration) return 1.0;
		auto rect = obj->getObjectRect();
		return (rect.size.width > 0.0f && rect.size.height > 0.0f) ? 3.0 : 1.0;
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
			bool exists = false;
			for (unsigned int i = 0; i < count; ++i) {
				if (m_checkpointArray->objectAtIndex(i) == m_fields->m_checkpointStack.back().checkpointPtr) {
					exists = true;
					break;
				}
			}
			if (exists) break;
			m_fields->m_checkpointStack.pop_back();
		}
		if (m_fields->m_checkpointStack.empty() || m_fields->m_checkpointStack.back().checkpointPtr != latestCP) {
			m_fields->m_checkpointStack.push_back({ latestCP, m_fields->m_deletedIDs, m_fields->m_hud->getPool(), m_fields->m_hud->getEventCount() });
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
			if (list.empty()) pool.push_back({ obj->m_objectID, weight });
			list.push_back(obj);
		}
		if (m_uiLayer) {
			auto winSize = CCDirector::sharedDirector()->getWinSize();
			auto hud = DeletionHudNode::create(
				pool,
				[this](int objID) { this->deleteObjectsByID(objID); },
				[this]() { this->syncCheckpoints(); }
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
		auto prevDeleted = m_fields->m_deletedIDs;
		PlayLayer::resetLevel();
		m_isTestMode = true;
		if (DeletionHudNode::isPersistent()) {
			enforceDeletedObjects();
			return;
		}
		if (m_checkpointArray && m_checkpointArray->count() > 0 && !m_fields->m_checkpointStack.empty()) {
			const auto& snap = m_fields->m_checkpointStack.back();
			std::unordered_set<int> keep(snap.deletedIDs.begin(), snap.deletedIDs.end());
			for (int objID : prevDeleted) {
				if (keep.find(objID) == keep.end()) setObjectsDeletedState(objID, false);
			}
			m_fields->m_deletedIDs = snap.deletedIDs;
			enforceDeletedObjects();
			if (m_fields->m_hud) {
				int start = std::max(0, static_cast<int>(snap.deletedIDs.size()) - 5);
				std::vector<int> icons(snap.deletedIDs.begin() + start, snap.deletedIDs.end());
				m_fields->m_hud->restoreState(snap.pool, icons, snap.eventCount);
			}
		} else {
			for (int objID : prevDeleted) setObjectsDeletedState(objID, false);
			m_fields->m_deletedIDs.clear();
			m_fields->m_checkpointStack.clear();
			if (m_fields->m_hud) m_fields->m_hud->resetPool();
		}
	}
};
