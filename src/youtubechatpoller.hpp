#pragma once
#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <matjson.hpp>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <deque>
#include <functional>
#include <memory>
#include <cctype>
class YouTubeChatPoller {
protected:
	struct State {
		std::string videoId;
		std::string apiKey;
		std::string continuation;
		bool inFlight = false;
		bool active = false;
		std::unordered_set<std::string> seenIds;
		std::deque<std::string> seenOrder;
		std::unordered_map<std::string, int> authorVotes;
		std::function<void(int, int)> onVoteChanged;
	};
	static constexpr auto YT_HOST = "https://www.youtube.com";
	static constexpr auto YT_CLIENT_VERSION = "2.20260101.00.00";
	static constexpr size_t MAX_SEEN_IDS = 2000;
	std::shared_ptr<State> m_state = std::make_shared<State>();
	float m_pollTimer = 0.f;
	static geode::utils::web::WebRequest makeRequest() {
		geode::utils::web::WebRequest req;
		req.userAgent("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
		req.header("Accept-Language", "en-US,en;q=0.9");
		req.header("Origin", YT_HOST);
		req.header("X-YouTube-Client-Name", "1");
		req.header("X-YouTube-Client-Version", YT_CLIENT_VERSION);
		return req;
	}
	static std::string extractVideoId(std::string_view input) {
		std::string s = geode::utils::string::trim(std::string(input));
		if (s.empty()) return {};
		for (std::string_view marker : {"v=", "youtu.be/", "/live/", "/embed/", "/shorts/"}) {
			size_t pos = s.find(marker);
			if (pos != std::string::npos) {
				pos += marker.size();
				size_t end = s.find_first_of("&#?/ \t\r\n", pos);
				return s.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
			}
		}
		return s;
	}
	static std::string extractBetween(std::string_view text, std::string_view prefix, char endChar, size_t startPos = 0) {
		size_t pos = text.find(prefix, startPos);
		if (pos == std::string_view::npos) return {};
		pos += prefix.size();
		size_t end = text.find(endChar, pos);
		if (end == std::string_view::npos) return {};
		return std::string(text.substr(pos, end - pos));
	}
	static int parseVoteDigit(std::string_view raw) {
		std::string s = geode::utils::string::trim(std::string(raw));
		if (!s.empty() && s[0] == '#') s.erase(s.begin());
		if (s.empty() || !std::isdigit(static_cast<unsigned char>(s[0]))) return -1;
		if (s.size() > 1 && std::isdigit(static_cast<unsigned char>(s[1]))) return -1;
		return s[0] == '0' ? 9 : s[0] - '1';
	}
	static void rememberId(State& st, const std::string& id) {
		st.seenOrder.push_back(id);
		if (st.seenOrder.size() > MAX_SEEN_IDS) {
			st.seenIds.erase(st.seenOrder.front());
			st.seenOrder.pop_front();
		}
	}
	void fetchInitialTokens(const std::shared_ptr<State>& st, const std::string& videoId) {
		std::string url = fmt::format("{}/live_chat?is_popout=1&v={}", YT_HOST, videoId);
		geode::async::spawn([st, videoId, url = std::move(url)]() -> arc::Future<> {
			auto res = co_await makeRequest().get(url);
			std::string key;
			std::string cont;
			if (res.ok()) {
				std::string html = res.string().unwrapOr("");
				key = extractBetween(html, "\"INNERTUBE_API_KEY\":\"", '"');
				size_t chatPos = html.find("\"liveChatContinuation\"");
				cont = extractBetween(html, "\"continuation\":\"", '"', chatPos == std::string::npos ? 0 : chatPos);
				if (cont.empty()) cont = extractBetween(html, "\"continuation\":\"", '"');
			}
			geode::queueInMainThread([st, videoId, ok = res.ok(), code = res.code(), key = std::move(key), cont = std::move(cont)]() mutable {
				st->inFlight = false;
				if (st->videoId != videoId) return;
				if (!ok) {
					geode::log::warn("Failed to fetch live_chat page ({})", code);
					return;
				}
				if (key.empty() || cont.empty()) {
					geode::log::warn("No live chat token found for {}", videoId);
					return;
				}
				st->apiKey = std::move(key);
				st->continuation = std::move(cont);
				geode::log::info("Connected to YouTube live chat for {}", videoId);
			});
		});
	}
	void pollChatMessages(const std::shared_ptr<State>& st, const std::string& videoId) {
		std::string url = fmt::format("{}/youtubei/v1/live_chat/get_live_chat?key={}", YT_HOST, st->apiKey);
		auto payload = matjson::makeObject({
			{"context", matjson::makeObject({
				{"client", matjson::makeObject({
					{"clientName", "WEB"},
					{"clientVersion", YT_CLIENT_VERSION}
				})}
			})},
			{"continuation", st->continuation}
		});
		geode::async::spawn([st, videoId, url = std::move(url), payload = std::move(payload)]() mutable -> arc::Future<> {
			auto req = makeRequest();
			req.bodyJSON(payload);
			auto res = co_await req.post(url);
			std::string bodyStr = res.ok() ? res.string().unwrapOr("") : "";
			geode::queueInMainThread([st, videoId, ok = res.ok(), code = res.code(), bodyStr = std::move(bodyStr)]() {
				st->inFlight = false;
				if (st->videoId != videoId) return;
				if (!ok) {
					geode::log::warn("get_live_chat failed ({})", code);
					st->continuation.clear();
					return;
				}
				auto parsed = matjson::parse(bodyStr);
				if (!parsed || !parsed.unwrap().isObject()) return;
				const auto& chat = parsed.unwrap()["continuationContents"]["liveChatContinuation"];
				if (!chat.isObject()) return;
				if (auto conts = chat["continuations"].asArray()) {
					for (const auto& c : conts.unwrap()) {
						if (!c.isObject()) continue;
						for (const char* field : {"invalidationContinuationData", "timedContinuationData"}) {
							if (auto next = c[field]["continuation"].asString()) {
								st->continuation = next.unwrap();
								break;
							}
						}
					}
				}
				if (!st->active) return;
				auto actions = chat["actions"].asArray();
				if (!actions) return;
				for (const auto& act : actions.unwrap()) {
					if (!act.isObject()) continue;
					const auto& renderer = act["addChatItemAction"]["item"]["liveChatTextMessageRenderer"];
					if (!renderer.isObject()) continue;
					std::string msgId = renderer["id"].asString().unwrapOr("");
					if (msgId.empty() || !st->seenIds.insert(msgId).second) continue;
					rememberId(*st, msgId);
					std::string authorId = renderer["authorExternalChannelId"].asString().unwrapOr(msgId);
					std::string text;
					if (auto runs = renderer["message"]["runs"].asArray()) {
						for (const auto& run : runs.unwrap()) {
							if (run.isObject()) text += run["text"].asString().unwrapOr("");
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
	void requestNext() {
		auto st = m_state;
		if (st->inFlight || st->videoId.empty()) return;
		st->inFlight = true;
		std::string videoId = st->videoId;
		if (st->continuation.empty()) {
			fetchInitialTokens(st, videoId);
		} else {
			pollChatMessages(st, videoId);
		}
	}
public:
	~YouTubeChatPoller() {
		m_state->active = false;
		m_state->onVoteChanged = nullptr;
	}
	void setCallback(std::function<void(int, int)> cb) {
		m_state->onVoteChanged = std::move(cb);
	}
	void beginRound() {
		m_state->active = true;
		m_pollTimer = 0.f;
		m_state->authorVotes.clear();
		std::string id = extractVideoId(geode::Mod::get()->getSettingValue<std::string>("youtube-stream-url"));
		if (id != m_state->videoId) {
			m_state->videoId = std::move(id);
			m_state->apiKey.clear();
			m_state->continuation.clear();
			m_state->seenIds.clear();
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
		if (m_pollTimer >= 1.f) {
			m_pollTimer = 0.f;
			requestNext();
		}
	}
};
