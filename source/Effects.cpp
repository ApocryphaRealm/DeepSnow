#include "PCH.h"

#include "Effects.h"

#include "Settings.h"
#include "utils/Logger.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <format>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace effects
{
	namespace
	{
		constexpr const char* kPlugin = "DeepSnow.esp";
		constexpr RE::FormID kSlowEffect = 0x801;
		constexpr RE::FormID kFastEffect = 0x802;
		constexpr RE::FormID kBandSpell[settings::kBandCount] = { 0x803, 0x804, 0x805, 0x806, 0x807 };
		constexpr RE::FormID kRoadSpell = 0x808;
		// 1.3.0: the stamina regen penalty - its own magic effect (Value Modifier on StaminaRateMult, detrimental) in its
		// own band abilities, so it can reach an NPC only within [NPCs] fRegenRadius while the speed ability does not care.
		constexpr RE::FormID kRegenEffect = 0x809;
		constexpr RE::FormID kRegenSpell[settings::kBandCount] = { 0x80A, 0x80B, 0x80C, 0x80D, 0x80E };

		std::array<RE::SpellItem*, settings::kBandCount> bandSpells{};
		std::array<RE::SpellItem*, settings::kBandCount> regenSpells{};
		RE::SpellItem* roadSpell = nullptr;
		std::atomic<bool> ready{ false };
		std::atomic<bool> regenReady{ false };

		std::mutex appliedLock;
		std::unordered_set<std::uint32_t> applied;                  // guarded by appliedLock
		std::unordered_map<std::uint32_t, int> regenHeld;           // actor -> the regen band it holds; guarded by appliedLock

		RE::SpellItem* Find(RE::TESDataHandler* a_dh, RE::FormID a_id, const char* a_what)
		{
			auto* spell = a_dh->LookupForm<RE::SpellItem>(a_id, kPlugin);
			if (!spell) { logger::error("[effects] {} ({:03X}) not found in {}", a_what, a_id, kPlugin); return nullptr; }
			if (spell->effects.empty() || !spell->effects[0] || !spell->effects[0]->baseEffect)
			{
				logger::error("[effects] {} ({:08X}) has no magic effect; the plugin is damaged", a_what, spell->GetFormID());
				return nullptr;
			}
			logger::info("[effects] {} = {:08X} '{}' (effect {:08X}, magnitude {:.1f})", a_what, spell->GetFormID(), spell->GetFullName(),
				spell->effects[0]->baseEffect->GetFormID(), spell->effects[0]->effectItem.magnitude);
			return spell;
		}

		void SetMagnitude(RE::SpellItem* a_spell, float a_value)
		{
			if (!a_spell || a_spell->effects.empty() || !a_spell->effects[0]) { return; }
			a_spell->effects[0]->effectItem.magnitude = a_value;
		}

		// A SpeedMult change only reaches the character's movement when the game recalculates it, which a CarryWeight
		// change does.
		//
		// 1.4.1 (Nexus: Talyna23, sabinoplane, laura633 - carry weight dropped the moment snow was touched, or after
		// reloading a save made in snow, until a reload made on bare ground): up to 1.4.0 the nudge was +0.01 then -0.01
		// through vtable slot 05 (SE's ModActorValue, CommonLibSSE-NG 7.2's ModBaseActorValue), which READS the base,
		// adds and WRITES the base back. The game rebuilds the player's base carry weight at every load (Carryweight on
		// Level Up 1.0.7: 400 saved, 300 after the load), so the base is not a value of ours to rewrite - and the drop
		// lasted exactly until the next load. The nudge now moves the TEMPORARY modifier (slot 06, the one potions and
		// spells move), never the base, and puts back exactly what it found: the modifier is read before and after and any
		// float remainder of the pair is taken back. The base is read before and after too; a base that moved is logged
		// and counted (it would mean something else changed it in the same call - never us).
		constexpr float kNudge = 0.01F;

		std::atomic<std::uint32_t> nudges{ 0 };
		std::atomic<std::uint32_t> nudgeCorrections{ 0 };   // a float remainder of the pair taken back
		std::atomic<std::uint32_t> baseMovedDuringNudge{ 0 };
		std::atomic<std::uint32_t> legacyNudges{ 0 };       // deepsnow.control op=nudge mode=legacy (diagnostic only)
		std::mutex carryLock;
		std::string carrySnapshot = "null";                  // the player's carry weight at the last tick; guarded by carryLock
		std::string lastDiagnostic = "null";                 // the last op=nudge result; guarded by carryLock

		void ModTemporary(RE::ActorValueOwner* a_avo, float a_delta)
		{
#if RUNTIME_LINE == 17
			a_avo->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight, a_delta);   // slot 06
#else
			a_avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight, a_delta);  // slot 06
#endif
		}

		void NudgeTemporary(RE::Actor* a_actor, RE::ActorValueOwner* a_avo, const char* a_why)
		{
			const float baseBefore = a_avo->GetBaseActorValue(RE::ActorValue::kCarryWeight);
			const float tempBefore = a_actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight);
			ModTemporary(a_avo, kNudge);
			ModTemporary(a_avo, -kNudge);
			const float tempAfter = a_actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight);
			if (tempAfter != tempBefore)
			{
				// Only the remainder of our own +x/-x pair, measured within this call - never anything else's change.
				ModTemporary(a_avo, tempBefore - tempAfter);
				++nudgeCorrections;
				logger::debug("[effects] {:08X} carry-weight nudge left {:+.6f} on the temporary modifier; taken back", a_actor->GetFormID(), tempAfter - tempBefore);
			}
			const float baseAfter = a_avo->GetBaseActorValue(RE::ActorValue::kCarryWeight);
			if (baseAfter != baseBefore)
			{
				++baseMovedDuringNudge;
				logger::warn("[effects] {:08X} base carry weight moved during the speed refresh ({:.2f} -> {:.2f}); Deep Snow does not write the base", a_actor->GetFormID(), baseBefore, baseAfter);
			}
			++nudges;
			logger::debug("[effects] {:08X} speed refresh ({}): carry weight base {:.2f}, temporary {:.4f} -> {:.4f}, total {:.2f}", a_actor->GetFormID(), a_why,
				baseAfter, tempBefore, a_actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight),
				a_avo->GetActorValue(RE::ActorValue::kCarryWeight));
		}

		void RefreshSpeed(RE::Actor* a_actor, const char* a_why)
		{
			if (!settings::general::refreshSpeed || !a_actor) { return; }
			RE::ActorValueOwner* avo = a_actor->AsActorValueOwner();
			if (!avo) { return; }
			NudgeTemporary(a_actor, avo, a_why);
		}

		bool Holds(RE::Actor* a_actor)
		{
			for (auto* s : bandSpells) { if (s && a_actor->HasSpell(s)) { return true; } }
			for (auto* s : regenSpells) { if (s && a_actor->HasSpell(s)) { return true; } }
			return roadSpell && a_actor->HasSpell(roadSpell);
		}

		// After a change: remember the actor while it holds anything of ours (co-save APLD, clean-up after a load).
		void Track(RE::Actor* a_actor)
		{
			const bool holds = Holds(a_actor);
			std::scoped_lock l(appliedLock);
			if (holds) { applied.insert(a_actor->GetFormID()); }
			else { applied.erase(a_actor->GetFormID()); }
		}

		float RegenMagnitude(int a_band)
		{
			return std::clamp(100.0F - settings::bands[a_band].regen.load(), 0.0F, 100.0F);
		}
	}

	bool Init()
	{
		RE::TESDataHandler* dh = RE::TESDataHandler::GetSingleton();
		if (!dh) { logger::error("[effects] TESDataHandler is null at data load; the effects stay off"); return false; }
		if (!dh->LookupModByName(kPlugin) && !dh->LookupLoadedLightModByName(kPlugin))
		{
			logger::error("[effects] {} is not active: no speed or stamina effect can be applied. Enable it in the load order.", kPlugin);
			return false;
		}
		bool ok = true;
		for (int i = 0; i < settings::kBandCount; ++i)
		{
			bandSpells[i] = Find(dh, kBandSpell[i], std::format("band {} ability", i + 1).c_str());
			ok &= bandSpells[i] != nullptr;
		}
		roadSpell = Find(dh, kRoadSpell, "road ability");
		ok &= roadSpell != nullptr;
		// The regen abilities are optional for the rest of the mechanism: an older DeepSnow.esp (before 1.3.0) lacks
		// them, and then only the regen penalty is off.
		bool regenOk = dh->LookupForm<RE::EffectSetting>(kRegenEffect, kPlugin) != nullptr;
		for (int i = 0; i < settings::kBandCount; ++i)
		{
			regenSpells[i] = Find(dh, kRegenSpell[i], std::format("band {} regen ability", i + 1).c_str());
			regenOk &= regenSpells[i] != nullptr;
		}
		if (const auto* regen = dh->LookupForm<RE::EffectSetting>(kRegenEffect, kPlugin))
		{
			logger::info("[effects] regen effect {:08X} (archetype {}, actor value {}; StaminaRateMult is {})", regen->GetFormID(), static_cast<int>(regen->data.archetype),
				static_cast<int>(regen->data.primaryAV), static_cast<int>(RE::ActorValue::kStaminaRateMult));
		}
		if (!regenOk)
		{
			logger::warn("[effects] the stamina regen forms ({:03X}, {:03X}-{:03X}) are missing from {} - an older plugin? The regen penalty stays off; speed and drain work.",
				kRegenEffect, kRegenSpell[0], kRegenSpell[settings::kBandCount - 1], kPlugin);
			regenSpells.fill(nullptr);
		}
		regenReady = regenOk;
		const auto* slow = dh->LookupForm<RE::EffectSetting>(kSlowEffect, kPlugin);
		const auto* fast = dh->LookupForm<RE::EffectSetting>(kFastEffect, kPlugin);
		if (slow && fast)
		{
			logger::info("[effects] slow effect {:08X} (archetype {}, actor value {}), fast effect {:08X} (archetype {}, actor value {})", slow->GetFormID(),
				static_cast<int>(slow->data.archetype), static_cast<int>(slow->data.primaryAV), fast->GetFormID(), static_cast<int>(fast->data.archetype),
				static_cast<int>(fast->data.primaryAV));
		}
		else
		{
			logger::error("[effects] the magic effects are missing from {}", kPlugin);
			ok = false;
		}
		ready = ok;
		if (ok) { ApplyMagnitudes(); }
		logger::info("[effects] {}", ok ? "ready" : "NOT ready - nothing will be applied");
		return ok;
	}

	bool Ready() { return ready.load(); }

	void ApplyMagnitudes()
	{
		if (!ready) { return; }
		std::string log;
		for (int i = 0; i < settings::kBandCount; ++i)
		{
			const float m = std::clamp(100.0F - settings::bands[i].speed.load(), 0.0F, 90.0F);
			SetMagnitude(bandSpells[i], m);
			log += std::format(" band{}=-{:.0f}", i + 1, m);
		}
		const float road = std::clamp(settings::roads::speed.load() - 100.0F, 0.0F, 50.0F);
		SetMagnitude(roadSpell, road);
		std::string regenLog;
		for (int i = 0; i < settings::kBandCount; ++i)
		{
			SetMagnitude(regenSpells[i], RegenMagnitude(i));
			regenLog += std::format(" band{}=-{:.0f}", i + 1, RegenMagnitude(i));
		}
		logger::debug("[effects] SpeedMult magnitudes:{} road=+{:.0f}; StaminaRateMult magnitudes:{}{}", log, road, regenLog, regenReady ? "" : " (regen forms missing)");
	}

	bool RegenReady() { return regenReady.load(); }

	bool RegenWanted(int a_band)
	{
		return regenReady && a_band >= 1 && a_band <= settings::kBandCount && settings::bands[a_band - 1].regen.load() < 99.95F;
	}

	bool SetRegen(RE::Actor* a_actor, int a_band)
	{
		if (!ready || !a_actor) { return false; }
		const int want = RegenWanted(a_band) ? a_band : 0;
		bool changed = false;
		for (int i = 0; i < settings::kBandCount; ++i)
		{
			RE::SpellItem* s = regenSpells[i];
			if (!s) { continue; }
			const bool w = want == i + 1;
			const bool has = a_actor->HasSpell(s);
			if (w && !has) { a_actor->AddSpell(s); changed = true; }
			else if (!w && has) { a_actor->RemoveSpell(s); changed = true; }
		}
		{
			std::scoped_lock l(appliedLock);
			if (want > 0) { regenHeld[a_actor->GetFormID()] = want; }
			else { regenHeld.erase(a_actor->GetFormID()); }
		}
		if (changed)
		{
			Track(a_actor);
			logger::debug("[effects] {:08X} '{}': stamina regen ability {}", a_actor->GetFormID(), a_actor->GetName(),
				want > 0 ? std::format("band {} ({:.0f}% of normal regen)", want, settings::bands[want - 1].regen.load()) : std::string("removed"));
		}
		return changed;
	}

	std::vector<std::pair<std::uint32_t, int>> RegenHolders()
	{
		std::scoped_lock l(appliedLock);
		return { regenHeld.begin(), regenHeld.end() };
	}

	bool Set(RE::Actor* a_actor, int a_band, bool a_road)
	{
		if (!ready || !a_actor) { return false; }
		bool changed = false;
		for (int i = 0; i < settings::kBandCount; ++i)
		{
			RE::SpellItem* s = bandSpells[i];
			if (!s) { continue; }
			const bool want = a_band == i + 1;
			const bool has = a_actor->HasSpell(s);
			if (want && !has) { a_actor->AddSpell(s); changed = true; }
			else if (!want && has) { a_actor->RemoveSpell(s); changed = true; }
		}
		if (roadSpell)
		{
			const bool has = a_actor->HasSpell(roadSpell);
			if (a_road && !has) { a_actor->AddSpell(roadSpell); changed = true; }
			else if (!a_road && has) { a_actor->RemoveSpell(roadSpell); changed = true; }
		}
		if (changed)
		{
			RefreshSpeed(a_actor, "band change");
			Track(a_actor);
		}
		// The tick calls Set for the player every tick: keep its carry weight for deepsnow.state op=carryweight (1.4.1).
		if (a_actor->IsPlayerRef()) { SnapshotCarryWeight(a_actor); }
		return changed;
	}

	void Reapply(RE::Actor* a_actor)
	{
		if (!ready || !a_actor) { return; }
		for (int i = 0; i < settings::kBandCount; ++i)
		{
			if (bandSpells[i] && a_actor->HasSpell(bandSpells[i])) { a_actor->RemoveSpell(bandSpells[i]); a_actor->AddSpell(bandSpells[i]); }
		}
		if (roadSpell && a_actor->HasSpell(roadSpell)) { a_actor->RemoveSpell(roadSpell); a_actor->AddSpell(roadSpell); }
		for (auto* s : regenSpells)
		{
			if (s && a_actor->HasSpell(s)) { a_actor->RemoveSpell(s); a_actor->AddSpell(s); }
		}
		RefreshSpeed(a_actor, "re-apply");
	}

	float Drain(RE::Actor* a_actor, int a_band, float a_seconds)
	{
		if (!a_actor || a_band < 1 || a_band > settings::kBandCount || !settings::stamina::drain || a_seconds <= 0.0F) { return 0.0F; }
		// tgm: the console's god mode spends no stamina, so the snow takes none either (the owner, 2026-11-08)
		if (a_actor->IsPlayerRef() && RE::PlayerCharacter::IsGodMode()) { return 0.0F; }
		RE::ActorValueOwner* avo = a_actor->AsActorValueOwner();
		if (!avo) { return 0.0F; }
		const float perSecond = settings::bands[a_band - 1].drain.load();
		if (perSecond <= 0.0F) { return 0.0F; }
		const float max = avo->GetPermanentActorValue(RE::ActorValue::kStamina) + a_actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kStamina);
		const float now = avo->GetActorValue(RE::ActorValue::kStamina);
		const float floor = max * settings::stamina::floor.load() / 100.0F;
		const float take = std::min(perSecond * a_seconds, now - floor);
		if (take <= 0.0F) { return 0.0F; }
#if RUNTIME_LINE == 17
		avo->DamageActorValue(RE::ActorValue::kStamina, take);   // 7.2: Damage/Restore take a positive amount
#else
		avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kStamina, -take);
#endif
		return take;
	}

	std::vector<std::uint32_t> Applied()
	{
		std::scoped_lock l(appliedLock);
		return { applied.begin(), applied.end() };
	}

	std::size_t AppliedCount()
	{
		std::scoped_lock l(appliedLock);
		return applied.size();
	}

	void ForgetAll()
	{
		std::scoped_lock l(appliedLock);
		applied.clear();
		regenHeld.clear();
	}

	void Remember(std::uint32_t a_formId)
	{
		std::scoped_lock l(appliedLock);
		applied.insert(a_formId);
	}

	void ResetAfterLoad()
	{
		if (!ready) { return; }
		std::vector<std::uint32_t> ids = Applied();
		if (auto* player = RE::PlayerCharacter::GetSingleton()) { ids.push_back(player->GetFormID()); }
		int cleared = 0, missing = 0;
		for (const std::uint32_t id : ids)
		{
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
			if (!actor) { ++missing; continue; }
			if (!Holds(actor)) { continue; }
			const bool speed = Set(actor, 0, false);
			const bool regen = SetRegen(actor, 0);
			if (speed || regen) { ++cleared; }
		}
		ForgetAll();
		logger::info("[effects] after load: our abilities taken off {} actor(s) ({} remembered, {} no longer exist); the next tick re-applies by the ground",
			cleared, ids.size(), missing);
	}

	std::string Json()
	{
		std::string mags;
		for (int i = 0; i < settings::kBandCount; ++i)
		{
			if (i) { mags += ","; }
			const RE::SpellItem* s = bandSpells[i];
			mags += std::format("{{\"band\":{},\"spell\":\"{:08X}\",\"magnitude\":{:.1f}}}", i + 1, s ? s->GetFormID() : 0u,
				s && !s->effects.empty() && s->effects[0] ? s->effects[0]->effectItem.magnitude : -1.0F);
		}
		std::string regen;
		for (int i = 0; i < settings::kBandCount; ++i)
		{
			if (i) { regen += ","; }
			const RE::SpellItem* s = regenSpells[i];
			regen += std::format("{{\"band\":{},\"spell\":\"{:08X}\",\"regenPercent\":{:.1f},\"magnitude\":{:.1f},\"wanted\":{}}}", i + 1, s ? s->GetFormID() : 0u,
				settings::bands[i].regen.load(), s && !s->effects.empty() && s->effects[0] ? s->effects[0]->effectItem.magnitude : -1.0F, RegenWanted(i + 1) ? "true" : "false");
		}
		std::size_t regenHolders = 0;
		{
			std::scoped_lock l(appliedLock);
			regenHolders = regenHeld.size();
		}
		return std::format("{{\"ready\":{},\"plugin\":\"{}\",\"bands\":[{}],\"road\":{{\"spell\":\"{:08X}\",\"magnitude\":{:.1f}}},\"applied\":{},"
			"\"regenReady\":{},\"regen\":[{}],\"regenHolders\":{}}}", ready ? "true" : "false",
			kPlugin, mags, roadSpell ? roadSpell->GetFormID() : 0u,
			roadSpell && !roadSpell->effects.empty() && roadSpell->effects[0] ? roadSpell->effects[0]->effectItem.magnitude : -1.0F, AppliedCount(),
			regenReady ? "true" : "false", regen, regenHolders);
	}

	std::string CarryWeightJson(RE::Actor* a_actor)
	{
		RE::ActorValueOwner* avo = a_actor ? a_actor->AsActorValueOwner() : nullptr;
		if (!avo) { return "null"; }
		using M = RE::ACTOR_VALUE_MODIFIER;
		constexpr auto cw = RE::ActorValue::kCarryWeight;
		return std::format("{{\"base\":{:.4f},\"permanentModifier\":{:.4f},\"temporaryModifier\":{:.4f},\"damageModifier\":{:.4f},\"permanent\":{:.4f},\"total\":{:.4f},"
			"\"refreshSpeed\":{},\"nudges\":{},\"nudgeCorrections\":{},\"baseMovedDuringNudge\":{},\"legacyNudges\":{}}}",
			avo->GetBaseActorValue(cw), a_actor->GetActorValueModifier(M::kPermanent, cw), a_actor->GetActorValueModifier(M::kTemporary, cw),
			a_actor->GetActorValueModifier(M::kDamage, cw), avo->GetPermanentActorValue(cw), avo->GetActorValue(cw),
			settings::general::refreshSpeed.load() ? "true" : "false", nudges.load(), nudgeCorrections.load(), baseMovedDuringNudge.load(), legacyNudges.load());
	}

	std::string DiagnosticNudge(RE::Actor* a_actor, bool a_legacy)
	{
		RE::ActorValueOwner* avo = a_actor ? a_actor->AsActorValueOwner() : nullptr;
		if (!avo) { return "{\"ok\":false,\"why\":\"no actor\"}"; }
		const std::string before = CarryWeightJson(a_actor);
		if (a_legacy)
		{
			// The 1.4.0 refresh, kept ONLY so an in-game test can show what it did to the base (falsification episode 151).
			// Never called by the mechanism.
#if RUNTIME_LINE == 17
			avo->ModBaseActorValue(RE::ActorValue::kCarryWeight, kNudge);
			avo->ModBaseActorValue(RE::ActorValue::kCarryWeight, -kNudge);
#else
			avo->ModActorValue(RE::ActorValue::kCarryWeight, kNudge);
			avo->ModActorValue(RE::ActorValue::kCarryWeight, -kNudge);
#endif
			++legacyNudges;
		}
		else
		{
			NudgeTemporary(a_actor, avo, "diagnostic");
		}
		const std::string after = CarryWeightJson(a_actor);
		logger::info("[effects] diagnostic {} carry-weight nudge on {:08X}: before {} after {}", a_legacy ? "LEGACY (1.4.0, slot 05 base)" : "current (temporary modifier)",
			a_actor->GetFormID(), before, after);
		std::string result = std::format("{{\"ok\":true,\"mode\":\"{}\",\"before\":{},\"after\":{}}}", a_legacy ? "legacy" : "current", before, after);
		{
			std::scoped_lock l(carryLock);
			lastDiagnostic = result;
		}
		return result;
	}

	void SnapshotCarryWeight(RE::Actor* a_actor)
	{
		std::string j = CarryWeightJson(a_actor);
		std::scoped_lock l(carryLock);
		carrySnapshot = std::move(j);
	}

	std::string CarryWeightState()
	{
		std::scoped_lock l(carryLock);
		return std::format("{{\"player\":{},\"lastDiagnosticNudge\":{}}}", carrySnapshot, lastDiagnostic);
	}

	void Save(const SKSE::SerializationInterface* a_intfc)
	{
		if (!a_intfc) { return; }
		const std::vector<std::uint32_t> ids = Applied();
		const auto n = static_cast<std::uint32_t>(ids.size());
		if (!a_intfc->OpenRecord('APLD', 1) || !a_intfc->WriteRecordData(n))
		{
			logger::error("[co-save] could not write the applied-actor record");
			return;
		}
		for (const std::uint32_t id : ids) { a_intfc->WriteRecordData(id); }
		logger::info("[co-save] saved {} actor(s) holding a Deep Snow ability (record APLD v1)", n);
	}

	void Load(const SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length)
	{
		if (!a_intfc) { return; }
		if (a_version != 1 || a_length < 4)
		{
			logger::warn("[co-save] applied-actor record version {} / {} bytes is not known (expects v1); only the player is cleaned after load", a_version, a_length);
			return;
		}
		std::uint32_t n = 0;
		a_intfc->ReadRecordData(n);
		if (4 + static_cast<std::uint64_t>(n) * 4 != a_length) { logger::error("[co-save] applied-actor record says {} but holds {} bytes", n, a_length); return; }
		int kept = 0;
		for (std::uint32_t i = 0; i < n; ++i)
		{
			std::uint32_t id = 0;
			RE::FormID resolved = 0;
			if (a_intfc->ReadRecordData(id) != 4) { break; }
			if (a_intfc->ResolveFormID(id, resolved) && resolved) { Remember(resolved); ++kept; }
		}
		logger::info("[co-save] loaded {} remembered actor(s) of {}", kept, n);
	}
}
