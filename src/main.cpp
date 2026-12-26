#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include "deletionHUDnode.hpp"
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <algorithm>
using namespace geode::prelude;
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
		for (int objID : m_fields->m_deletedIDs) setObjectsDeletedState(objID, true);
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
		for (auto* obj : CCArrayExt<GameObject>(m_objects)) {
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
				[this](int objID) { deleteObjectsByID(objID); },
				[this]() { syncCheckpoints(); }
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
