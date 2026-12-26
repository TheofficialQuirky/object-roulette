#pragma once
#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <matjson.hpp>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <functional>
#include <cstring>
#include <cctype>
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
	void requestNext() {
		if (m_inFlight || m_videoId.empty()) return;
		m_inFlight = true;
		if (m_continuation.empty()) {
			std::string url = fmt::format("{}/live_chat?is_popout=1&v={}", baseHost(), m_videoId);
			geode::async::spawn([this, url]() -> arc::Future<> {
				auto res = co_await makeRequest().get(url);
				m_inFlight = false;
				if (!res.ok()) {
					geode::log::warn("[ObjectRoulette] Failed to fetch live_chat page (status {})", res.code());
					co_return;
				}
				if (auto body = res.string()) {
					const auto& html = body.unwrap();
					std::string key = extractBetween(html, "\"INNERTUBE_API_KEY\":\"", '"');
					size_t chatPos = html.find("\"liveChatContinuation\"");
					std::string cont = extractBetween(html, "\"continuation\":\"", '"', chatPos == std::string::npos ? 0 : chatPos);
					if (cont.empty()) cont = extractBetween(html, "\"continuation\":\"", '"');
					if (!key.empty() && !cont.empty()) {
						m_apiKey = key;
						m_continuation = cont;
						geode::log::info("[ObjectRoulette] Connected to YouTube live chat for {}", m_videoId);
					} else {
						geode::log::warn("[ObjectRoulette] Could not find live chat token for {} (stream may be offline or chat disabled)", m_videoId);
					}
				}
			});
			return;
		}
		std::string url = fmt::format("{}/youtubei/v1/live_chat/get_live_chat?key={}", baseHost(), m_apiKey);
		matjson::Value payload = matjson::makeObject({
			{ "context", matjson::makeObject({
				{ "client", matjson::makeObject({
					{ "clientName", "WEB" },
					{ "clientVersion", "2.20260101.00.00" }
				}) }
			}) },
			{ "continuation", m_continuation }
		});
		geode::async::spawn([this, url, payload = std::move(payload)]() mutable -> arc::Future<> {
			auto req = makeRequest();
			req.bodyJSON(payload);
			auto res = co_await req.post(url);
			m_inFlight = false;
			if (!res.ok()) {
				geode::log::warn("[ObjectRoulette] get_live_chat failed (status {})", res.code());
				m_continuation.clear();
				co_return;
			}
			auto jsonRes = res.json();
			if (!jsonRes) co_return;
			const auto& chat = jsonRes.unwrap()["continuationContents"]["liveChatContinuation"];
			if (chat["continuations"].isArray()) {
				for (const auto& c : chat["continuations"].asArray().unwrap()) {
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
			if (!m_active || !chat["actions"].isArray()) co_return;
			for (const auto& act : chat["actions"].asArray().unwrap()) {
				const auto& renderer = act["addChatItemAction"]["item"]["liveChatTextMessageRenderer"];
				if (!renderer.isObject()) continue;
				std::string msgId = renderer["id"].asString().unwrapOr("");
				if (msgId.empty() || !m_seenMessageIds.insert(msgId).second) continue;
				std::string authorId = renderer["authorExternalChannelId"].asString().unwrapOr(msgId);
				std::string text;
				if (renderer["message"]["runs"].isArray()) {
					for (const auto& run : renderer["message"]["runs"].asArray().unwrap()) {
						if (run["text"].isString()) text += run["text"].asString().unwrap();
					}
				}
				int choice = parseVoteDigit(text);
				if (choice < 0) continue;
				int prev = -1;
				auto [it, inserted] = m_authorVotes.try_emplace(authorId, choice);
				if (!inserted) {
					if (it->second == choice) continue;
					prev = it->second;
					it->second = choice;
				}
				if (m_onVoteChanged) m_onVoteChanged(prev, choice);
			}
		});
	}
public:
	void setCallback(std::function<void(int, int)> cb) { m_onVoteChanged = std::move(cb); }
	void beginRound() {
		m_active = true;
		m_pollTimer = 0.0f;
		m_authorVotes.clear();
		std::string id = extractVideoId(geode::Mod::get()->getSettingValue<std::string>("youtube-stream-url"));
		if (id != m_videoId) {
			m_videoId = id;
			m_apiKey.clear();
			m_continuation.clear();
			m_seenMessageIds.clear();
		}
		requestNext();
	}
	void endRound() {
		m_active = false;
		m_authorVotes.clear();
	}
	void update(float dt) {
		if (!m_active || m_videoId.empty()) return;
		m_pollTimer += dt;
		if (m_pollTimer >= 1.0f) {
			m_pollTimer = 0.0f;
			requestNext();
		}
	}
};
