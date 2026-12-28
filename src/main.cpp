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
		if (obj->m_isDecoration || obj->m_isDecoration2 || obj->m_isNoTouch || obj->m_objectType == GameObjectType::Decoration) {
			return 1.0;
		}
		auto rect = obj->getObjectRect();
		return (rect.size.width > 0.f && rect.size.height > 0.f) ? 3.0 : 1.0;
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
		auto fields = m_fields.self();
		if (!m_checkpointArray || !fields->m_hud) return;
		if (m_checkpointArray->count() == 0) {
			fields->m_checkpointStack.clear();
			enforceDeletedObjects();
			return;
		}
		auto* latestCP = m_checkpointArray->lastObject();
		auto checkpoints = CCArrayExt<CCObject>(m_checkpointArray);
		while (!fields->m_checkpointStack.empty()) {
			auto* target = fields->m_checkpointStack.back().checkpointPtr;
			if (std::ranges::contains(checkpoints, target)) break;
			fields->m_checkpointStack.pop_back();
		}
		if (fields->m_checkpointStack.empty() || fields->m_checkpointStack.back().checkpointPtr != latestCP) {
			fields->m_checkpointStack.push_back({
				latestCP,
				fields->m_deletedIDs,
				fields->m_hud->getPool(),
				fields->m_hud->getEventCount()
			});
		}
		enforceDeletedObjects();
	}
	void setupHasCompleted() {
		PlayLayer::setupHasCompleted();
		auto fields = m_fields.self();
		m_isTestMode = true;
		fields->m_groupedObjects.clear();
		fields->m_checkpointStack.clear();
		fields->m_deletedIDs.clear();
		std::vector<WeightedObjectEntry> pool;
		for (auto* obj : CCArrayExt<GameObject>(m_objects)) {
			double weight = getGameplayWeight(obj);
			if (weight <= 0.0) continue;
			auto& list = fields->m_groupedObjects[obj->m_objectID];
			if (list.empty()) pool.push_back({obj->m_objectID, weight});
			list.push_back(obj);
		}
		if (m_uiLayer) {
			auto winSize = CCDirector::get()->getWinSize();
			auto* hud = DeletionHudNode::create(
				std::move(pool),
				[this](int objID) { deleteObjectsByID(objID); },
				[this]() { syncCheckpoints(); }
			);
			hud->setPosition({winSize.width * 0.5f, 34.f});
			m_uiLayer->addChild(hud, 100);
			fields->m_hud = hud;
		}
	}
	void deleteObjectsByID(int objID) {
		auto fields = m_fields.self();
		if (!fields->m_groupedObjects.contains(objID)) return;
		fields->m_deletedIDs.push_back(objID);
		setObjectsDeletedState(objID, true);
		FMODAudioEngine::sharedEngine()->playEffect("explode_11.ogg", 1.1f, 0.f, 1.f);
	}
	void levelComplete() {
		m_isTestMode = true;
		PlayLayer::levelComplete();
	}
	void resetLevel() {
		auto fields = m_fields.self();
		auto prevDeleted = fields->m_deletedIDs;
		PlayLayer::resetLevel();
		m_isTestMode = true;
		if (DeletionHudNode::isPersistent()) {
			enforceDeletedObjects();
			return;
		}
		if (m_checkpointArray && m_checkpointArray->count() > 0 && !fields->m_checkpointStack.empty()) {
			const auto& snap = fields->m_checkpointStack.back();
			std::unordered_set<int> keep(snap.deletedIDs.begin(), snap.deletedIDs.end());
			for (int objID : prevDeleted) {
				if (!keep.contains(objID)) setObjectsDeletedState(objID, false);
			}
			fields->m_deletedIDs = snap.deletedIDs;
			enforceDeletedObjects();
			if (fields->m_hud) {
				size_t start = snap.deletedIDs.size() > 5 ? snap.deletedIDs.size() - 5 : 0;
				std::vector<int> icons(snap.deletedIDs.begin() + start, snap.deletedIDs.end());
				fields->m_hud->restoreState(snap.pool, icons, snap.eventCount);
			}
		} else {
			for (int objID : prevDeleted) {
				setObjectsDeletedState(objID, false);
			}
			fields->m_deletedIDs.clear();
			fields->m_checkpointStack.clear();
			if (fields->m_hud) fields->m_hud->resetPool();
		}
	}
};
