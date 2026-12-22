#include "sf4e__BattleFighters.hxx"

#include "../Dimps/Dimps__Game__Battle__Camera.hxx"
#include "../Dimps/Dimps__Game__Battle__Chara.hxx"
#include "../Dimps/Dimps__Game__Battle__Effect.hxx"
#include "../Dimps/Dimps__Game__Battle__System.hxx"

#include <algorithm>
#include <cstring>

using Actor = Dimps::Game::Battle::Chara::Actor;

std::array<Actor*, 2> sf4e::battle::ReadActors(Dimps::Game::Battle::System* system) {
	using System = Dimps::Game::Battle::System;
	using Unit = Dimps::Game::Battle::Chara::Unit;
	std::array<Actor*, 2> actors{};
	Unit* unit = system ? (system->*System::publicMethods.GetCharaUnit)() : nullptr;
	for (unsigned side = 0; side < 2 && unit; ++side) actors[side] = (unit->*Unit::publicMethods.GetActorByIndex)(side);
	return actors;
}

sf4e::training::FighterRoots sf4e::battle::ReadRoots(Dimps::Game::Battle::System* system) {
	training::FighterRoots roots{};
	const auto actors = ReadActors(system);
	for (unsigned side = 0; side < 2; ++side) if (actors[side]) roots[side] = (actors[side]->*Actor::publicMethods.GetCurrentRootPosition)();
	return roots;
}

bool sf4e::battle::PlaceFighters(Dimps::Game::Battle::System* system, const float (&x)[2]) {
	using System = Dimps::Game::Battle::System;
	const auto actors = ReadActors(system);
	if (!actors[0] || !actors[1]) return false;
	// A fighter that has not moved since the press stays as it is (motion,
	// boxes, camera), which is always so for the bound Save. View's hold puts
	// a fighter that moved meanwhile back at the press-down x in full.
	const float now[2] = {(actors[0]->*Actor::publicMethods.GetCurrentRootPosition)()[0], (actors[1]->*Actor::publicMethods.GetCurrentRootPosition)()[0]};
	const training::Placement plan = training::PlanPlacement(now, x);
	for (unsigned side = 0; side < 2; ++side) {
		if (!plan.move[side]) continue;
		Actor::PlaceAt(actors[side], x[side]);
		training::FollowAt(Actor::GetFollowPoint(actors[side]), (actors[side]->*Actor::publicMethods.GetCurrentBonePositionByID)(Actor::BP_TRS));
	}
	if (!plan.camera) return true;
	System::SetCameraX(system, training::CameraFor(x));
	for (unsigned side = 0; side < 2; ++side) Actor::staticMethods.UpdateScreenRelativeEdges(actors[side]);
	return true;
}

sf4e::battle::Camera sf4e::battle::ReadCamera(Dimps::Game::Battle::System* system) {
	using Native = Dimps::Game::Battle::System;
	using Unit = Dimps::Game::Battle::Camera::Unit;
	Camera result;
	const auto actors = ReadActors(system);
	Unit* unit = system ? (Unit*)(system->*Native::publicMethods.GetUnitByIndex)(Native::U_CAMERA) : nullptr;
	if (!unit || !actors[0] || !actors[1]) return result;
	std::memcpy(result.targets, (const unsigned char*)system + 0x10, sizeof(result.targets));
	for (unsigned side = 0; side < 2; ++side) std::memcpy(result.follow[side], Actor::GetFollowPoint(actors[side]), sizeof(result.follow[side]));
	std::memcpy(result.view, Unit::GetViewMatrix(unit), sizeof(result.view));
	result.valid = true;
	return result;
}

// The boxes and the camera as the game holds them now. Game thread, in a fight.
sf4e::training::BoxView sf4e::battle::ReadBoxes(Dimps::Game::Battle::System* system) {
	using namespace training;
	using Native = Dimps::Game::Battle::System;
	using Unit = Dimps::Game::Battle::Chara::Unit;
	using Camera = Dimps::Game::Battle::Camera::Unit;
	using Effects = Dimps::Game::Battle::Effect::Unit;
	BoxView result;
	Unit* unit = (system->*Native::publicMethods.GetCharaUnit)();
	Camera* camera = (Camera*)(system->*Native::publicMethods.GetUnitByIndex)(Native::U_CAMERA);
	Effects* effects = (Effects*)(system->*Native::publicMethods.GetUnitByIndex)(Native::U_EFFECT);
	if (!unit || !camera) return result;
	std::memcpy(result.view, Camera::GetViewMatrix(camera), sizeof(result.view));
	std::memcpy(result.projection, Camera::GetProjectionMatrix(camera), sizeof(result.projection));
	Box box{};
	for (unsigned side = 0; side < 2; ++side) {
		Actor* actor = (unit->*Unit::publicMethods.GetActorByIndex)(side);
		if (!actor) continue;
		const auto add = [&](const unsigned char* record, BoxKind kind) { if (ReadBox(record, kind, box)) { box.side = static_cast<std::uint8_t>(side); result.boxes.push_back(box); } };
		// The boxes the game tests this frame, as its masks say.
		const unsigned strike = Actor::GetBodyMask(actor, Actor::BodyList::Strike), throwable = Actor::GetBodyMask(actor, Actor::BodyList::Throw);
		for (unsigned part = 0; part < Actor::BODY_STRIKE_COUNT; ++part) {
			if (strike >> part & 1) add(Actor::GetBodyBox(actor, Actor::BodyList::Strike, part), BoxKind::Hurt);
			const int end = Actor::staticMethods.GetLocatorPairEnd(part);
			// A part on one locator (the head, a hand) has no line to draw.
			if (end < 0 || end == static_cast<int>(part)) continue;
			const float* from = (actor->*Actor::publicMethods.GetCurrentBonePositionByID)(part);
			const float* to = (actor->*Actor::publicMethods.GetCurrentBonePositionByID)(end);
			if (from && to) result.bones.push_back({{from[0], to[0]}, {from[1], to[1]}, static_cast<std::uint8_t>(side)});
		}
		for (unsigned part = 0; part < Actor::BODY_THROW_COUNT; ++part)
			if (throwable >> part & 1) add(Actor::GetBodyBox(actor, Actor::BodyList::Throw, part), BoxKind::Throwable);
		const auto attack = [&](const void* from, unsigned list, BoxKind kind) {
			unsigned count = 0;
			const unsigned char* record = Actor::GetAttackBoxes(from, list, count);
			// The chain can close on itself, so the count ends it.
			for (unsigned n = 0; record && n < (std::min)(count, 32u); ++n, record = *(const unsigned char* const*)(record + Actor::BOX_NEXT))
				if (record[Actor::BOX_STATE] == Actor::BOX_LIVE) add(record, kind);
		};
		attack(actor, Actor::BOXES_HIT, BoxKind::Hit);
		attack(actor, Actor::BOXES_THROW, BoxKind::Throw);
		if (const void* effect = effects ? Effects::GetFirstEffect(effects, side) : nullptr) attack(effect, Effects::BOXES_HIT, BoxKind::Hit);
	}
	result.valid = true;
	return result;
}
