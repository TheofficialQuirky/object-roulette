#pragma once
#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <matjson.hpp>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <deque>
#include <functional>
#include <memory>
#include <cstring>
#include <cctype>
class YouTubeChatPoller {
protected:
	struct State {
		std::string videoId;
		std::string apiKey;
		std::string continuation;
		bool inFlight = false;
		bool active = false;
		std::unordered_set<std::string> seenMessageIds;
		std::deque<std::string> seenOrder;
		std::unordered_map<std::string, int> authorVotes;
		std::function<void(int, int)> onVoteChanged;
	};
	std::shared_ptr<State> m_state = std::make_shared<State>();
	float m_pollTimer = 0.0f;
	static std::string baseHost() {
		return "https://www.youtube.com";
	}
	static geode::utils::web::WebRequest makeRequest() {
		geode::utils::web::WebRequest req;
		req.userAgent("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
		req.header("Accept-Language", "en-US,en;q=0.9");
		req.header("Origin", baseHost());
		req.header("X-YouTube-Client-Name", "1");
		req.header("X-YouTube-Client-Version", "2.20260101.00.00");
		return req;
	}
	static std::string extractVideoId(const std::string& input) {
		std::string s = geode::utils::string::trim(input);
		if (s.empty()) return "";
		for (const char* marker : { "v=", "youtu.be/", "/live/", "/embed/", "/shorts/" }) {
			size_t pos = s.find(marker);
			if (pos != std::string::npos) {
				pos += std::strlen(marker);
				size_t end = s.find_first_of("&#?/ \t\r\n", pos);
				return s.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
			}
		}
		return s;
	}
	static std::string extractBetween(const std::string& text, const std::string& prefix, char endChar, size_t startPos = 0) {
		size_t pos = text.find(prefix, startPos);
		if (pos == std::string::npos) return "";
		pos += prefix.size();
		size_t end = text.find(endChar, pos);
		return (end == std::string::npos) ? "" : text.substr(pos, end - pos);
	}
	static int parseVoteDigit(const std::string& raw) {
		std::string s = geode::utils::string::trim(raw);
		if (s.empty()) return -1;
		if (s[0] == '#') s.erase(s.begin());
		if (s.empty() || !std::isdigit(static_cast<unsigned char>(s[0]))) return -1;
		if (s.size() > 1 && std::isdigit(static_cast<unsigned char>(s[1]))) return -1;
		return (s[0] == '0') ? 9 : (s[0] - '1');
	}
	static void trackSeenId(const std::shared_ptr<State>& st, const std::string& id) {
		st->seenOrder.push_back(id);
		if (st->seenOrder.size() > 2000) {
			st->seenMessageIds.erase(st->seenOrder.front());
			st->seenOrder.pop_front();
		}
	}
	void requestNext() {
		auto st = m_state;
		if (st->inFlight || st->videoId.empty()) return;
		st->inFlight = true;
		if (st->continuation.empty()) {
			std::string videoId = st->videoId;
			std::string url = fmt::format("{}/live_chat?is_popout=1&v={}", baseHost(), videoId);
			geode::async::spawn([st, videoId, url]() -> arc::Future<> {
				auto res = co_await makeRequest().get(url);
				std::string key;
				std::string cont;
				int code = res.code();
				bool ok = res.ok();
				if (ok) {
					if (auto body = res.string()) {
						const auto& html = body.unwrap();
						key = extractBetween(html, "\"INNERTUBE_API_KEY\":\"", '"');
						size_t chatPos = html.find("\"liveChatContinuation\"");
						cont = extractBetween(html, "\"continuation\":\"", '"', chatPos == std::string::npos ? 0 : chatPos);
						if (cont.empty()) cont = extractBetween(html, "\"continuation\":\"", '"');
					}
				}
				geode::queueInMainThread([st, videoId, ok, code, key = std::move(key), cont = std::move(cont)]() {
					st->inFlight = false;
					if (st->videoId != videoId) return;
					if (!ok) {
						geode::log::warn("[ObjectRoulette] Failed to fetch live_chat page (status {})", code);
						return;
					}
					if (!key.empty() && !cont.empty()) {
						st->apiKey = key;
						st->continuation = cont;
						geode::log::info("[ObjectRoulette] Connected to YouTube live chat for {}", videoId);
					} else {
						geode::log::warn("[ObjectRoulette] Could not find live chat token for {} (stream may be offline or chat disabled)", videoId);
					}
				});
			});
			return;
		}
		std::string videoId = st->videoId;
		std::string url = fmt::format("{}/youtubei/v1/live_chat/get_live_chat?key={}", baseHost(), st->apiKey);
		matjson::Value payload = matjson::makeObject({
			{ "context", matjson::makeObject({
				{ "client", matjson::makeObject({
					{ "clientName", "WEB" },
					{ "clientVersion", "2.20260101.00.00" }
				}) }
			}) },
			{ "continuation", st->continuation }
		});
		geode::async::spawn([st, videoId, url, payload = std::move(payload)]() mutable -> arc::Future<> {
			auto req = makeRequest();
			req.bodyJSON(payload);
			auto res = co_await req.post(url);
			int code = res.code();
			bool ok = res.ok();
			std::string bodyStr;
			if (ok) {
				if (auto strRes = res.string()) bodyStr = strRes.unwrap();
			}
			geode::queueInMainThread([st, videoId, ok, code, bodyStr = std::move(bodyStr)]() {
				st->inFlight = false;
				if (st->videoId != videoId) return;
				if (!ok) {
					geode::log::warn("[ObjectRoulette] get_live_chat failed (status {})", code);
					st->continuation.clear();
					return;
				}
				if (bodyStr.empty()) return;
				auto jsonRes = matjson::parse(bodyStr);
				if (!jsonRes) return;
				const auto& root = jsonRes.unwrap();
				if (!root.isObject()) return;
				const auto& contContents = root["continuationContents"];
				if (!contContents.isObject()) return;
				const auto& chat = contContents["liveChatContinuation"];
				if (!chat.isObject()) return;
				if (chat["continuations"].isArray()) {
					for (const auto& c : chat["continuations"].asArray().unwrap()) {
						if (!c.isObject()) continue;
						if (c["invalidationContinuationData"].isObject() && c["invalidationContinuationData"]["continuation"].isString()) {
							st->continuation = c["invalidationContinuationData"]["continuation"].asString().unwrap();
							break;
						}
						if (c["timedContinuationData"].isObject() && c["timedContinuationData"]["continuation"].isString()) {
							st->continuation = c["timedContinuationData"]["continuation"].asString().unwrap();
							break;
						}
					}
				}
				if (!st->active || !chat["actions"].isArray()) return;
				for (const auto& act : chat["actions"].asArray().unwrap()) {
					if (!act.isObject()) continue;
					const auto& addAction = act["addChatItemAction"];
					if (!addAction.isObject()) continue;
					const auto& item = addAction["item"];
					if (!item.isObject()) continue;
					const auto& renderer = item["liveChatTextMessageRenderer"];
					if (!renderer.isObject()) continue;
					std::string msgId = renderer["id"].asString().unwrapOr("");
					if (msgId.empty() || !st->seenMessageIds.insert(msgId).second) continue;
					trackSeenId(st, msgId);
					std::string authorId = renderer["authorExternalChannelId"].asString().unwrapOr(msgId);
					std::string text;
					if (renderer["message"].isObject() && renderer["message"]["runs"].isArray()) {
						for (const auto& run : renderer["message"]["runs"].asArray().unwrap()) {
							if (run.isObject() && run["text"].isString()) text += run["text"].asString().unwrap();
						}
					}
					int choice = parseVoteDigit(text);
					if (choice < 0) continue;
					int prev = -1;
					auto [it, inserted] = st->authorVotes.try_emplace(authorId, choice);
					if (!inserted) {
						if (it->second == choice) continue;
						prev = it->second;
						it->second = choice;
					}
					if (st->onVoteChanged) st->onVoteChanged(prev, choice);
				}
			});
		});
	}
public:
	~YouTubeChatPoller() {
		m_state->active = false;
		m_state->onVoteChanged = nullptr;
	}
	void setCallback(std::function<void(int, int)> cb) { m_state->onVoteChanged = std::move(cb); }
	void beginRound() {
		m_state->active = true;
		m_pollTimer = 0.0f;
		m_state->authorVotes.clear();
		std::string id = extractVideoId(geode::Mod::get()->getSettingValue<std::string>("youtube-stream-url"));
		if (id != m_state->videoId) {
			m_state->videoId = id;
			m_state->apiKey.clear();
			m_state->continuation.clear();
			m_state->seenMessageIds.clear();
			m_state->seenOrder.clear();
		}
		requestNext();
	}
	void endRound() {
		m_state->active = false;
		m_state->authorVotes.clear();
	}
	void update(float dt) {
		if (!m_state->active || m_state->videoId.empty()) return;
		m_pollTimer += dt;
		if (m_pollTimer >= 1.0f) {
			m_pollTimer = 0.0f;
			requestNext();
		}
	}
};
