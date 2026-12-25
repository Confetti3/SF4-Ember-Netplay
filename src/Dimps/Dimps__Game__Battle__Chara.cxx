#include <windows.h>

#include "Dimps__Game__Battle__Chara.hxx"

namespace Chara = Dimps::Game::Battle::Chara;
using Chara::Unit;
using Chara::Actor;
using Chara::Afterimage;
using Chara::ItemCollection;

Actor::__publicMethods Actor::publicMethods;
Actor::__staticMethods Actor::staticMethods;

Unit::__publicMethods Unit::publicMethods;
ItemCollection::__publicMethods ItemCollection::publicMethods;
Afterimage::__mementoableMethods Afterimage::mementoableMethods;

void Chara::Locate(HMODULE peRoot) {
	Actor::Locate(peRoot);
	Afterimage::Locate(peRoot);
	ItemCollection::Locate(peRoot);
	Unit::Locate(peRoot);
}

void ItemCollection::Locate(HMODULE peRoot) {
	unsigned int peRootOffset = (unsigned int)peRoot;
	*(PVOID*)&publicMethods.GetItemByIndex = (PVOID)(peRootOffset + 0x16b3f0);
}

void Afterimage::Locate(HMODULE peRoot) {
	unsigned int peRootOffset = (unsigned int)peRoot;
	*(PVOID*)&mementoableMethods.GetMementoSize = (PVOID)(peRootOffset + 0x162040);
	*(PVOID*)&mementoableMethods.RecordToMemento = (PVOID)(peRootOffset + 0x1620a0);
	*(PVOID*)&mementoableMethods.RestoreFromMemento = (PVOID)(peRootOffset + 0x162100);
}

void Unit::Locate(HMODULE peRoot) {
	unsigned int peRootOffset = (unsigned int)peRoot;
	*(PVOID*)&publicMethods.GetActorByIndex = (PVOID)(peRootOffset + 0x165d10);
	*(PVOID*)&publicMethods.CanStoreMemento_MaybeActorExists = (PVOID)(peRootOffset + 0x165cd0);
	*(PVOID*)&publicMethods.RecordToInternalMementoKey = (PVOID)(peRootOffset + 0x1633a0);
	*(PVOID*)&publicMethods.RestoreFromInternalMementoKey = (PVOID)(peRootOffset + 0x1633f0);
}

unsigned char* Actor::GetBodyBox(Actor* a, BodyList list, unsigned index) {
	return (unsigned char*)a + (list == BodyList::Strike ? 0x26e0 : 0x44e0) + index * 0xa0;
}

// The masks in effect this frame, after the push boxes' at +0x6810.
unsigned int Actor::GetBodyMask(Actor* a, BodyList list) {
	return *(unsigned int*)((unsigned char*)a + (list == BodyList::Strike ? 0x6814 : 0x6818));
}

// After the throw mask, as the game keeps them.
unsigned int Actor::GetProjectileMask(Actor* a) {
	return *(unsigned int*)((unsigned char*)a + 0x681c);
}

// Six list pointers from +0x130; a list keeps its first box at +0x20 and its
// count at +0x2C.
unsigned char* Actor::GetAttackBoxes(const void* object, unsigned list, unsigned& count) {
	unsigned char* head = *(unsigned char* const*)((const unsigned char*)object + 0x130 + list * 4);
	count = head ? *(unsigned int*)(head + 0x2c) : 0;
	return count ? *(unsigned char**)(head + 0x20) : nullptr;
}

int Actor::GetJuggleCount(const Actor* a) {
	return *(const int*)((const unsigned char*)a + 0x6c7c);
}

float* Actor::GetFollowPoint(Actor* a) {
	return (float*)((unsigned char*)a + 0x1c30);
}

void Actor::Locate(HMODULE peRoot) {
	unsigned int peRootOffset = (unsigned int)peRoot;
	*(PVOID*)(&publicMethods.GetActorID) = (PVOID)(peRootOffset + 0x16c6a0);
	*(PVOID*)(&publicMethods.GetComboDamage) = (PVOID)(peRootOffset + 0x142410);
	*(PVOID*)(&publicMethods.GetCurrentSide) = (PVOID)(peRootOffset + 0x141d20);
	*(PVOID*)(&publicMethods.GetDamage) = (PVOID)(peRootOffset + 0x1423d0);
	*(PVOID*)(&publicMethods.GetStatus) = (PVOID)(peRootOffset + 0x142520);
	*(PVOID*)(&publicMethods.GetActionID) = (PVOID)(peRootOffset + 0x12d700);
	*(PVOID*)(&publicMethods.GetActionFrame) = (PVOID)(peRootOffset + 0x12d720);
	*(PVOID*)(&publicMethods.GetActionPosture) = (PVOID)(peRootOffset + 0x141ea0);
	*(PVOID*)(&publicMethods.GetBasicActionInhibit) = (PVOID)(peRootOffset + 0x142390);
	*(PVOID*)(&publicMethods.GetActionScript) = (PVOID)(peRootOffset + 0x12da50);
	*(PVOID*)(&publicMethods.GetCommandMove) = (PVOID)(peRootOffset + 0x1423b0);
	*(PVOID*)(&publicMethods.GetFramesUntilActionable) = (PVOID)(peRootOffset + 0x142480);
	*(PVOID*)(&publicMethods.IsInHitStop) = (PVOID)(peRootOffset + 0x12d980);
	*(PVOID*)(&publicMethods.IsAirborne) = (PVOID)(peRootOffset + 0x139f40);
	*(PVOID*)(&publicMethods.IsCrouching) = (PVOID)(peRootOffset + 0x13a020);

	*(PVOID*)(&publicMethods.GetVitalityAmt_FixedPoint) = (PVOID)(peRootOffset + 0x141ee0);
	*(PVOID*)(&publicMethods.GetVitalityMax_FixedPoint) = (PVOID)(peRootOffset + 0x141f00);
	*(PVOID*)(&publicMethods.GetVitalityPct_FixedPoint) = (PVOID)(peRootOffset + 0x141f20);

	*(PVOID*)(&publicMethods.GetRecoverableVitalityAmt_FixedPoint) = (PVOID)(peRootOffset + 0x141f80);
	*(PVOID*)(&publicMethods.GetRecoverableVitalityMax_FixedPoint) = (PVOID)(peRootOffset + 0x141fa0);
	*(PVOID*)(&publicMethods.GetRecoverableVitalityPct_FixedPoint) = (PVOID)(peRootOffset + 0x141fc0);

	*(PVOID*)(&publicMethods.GetSuperComboAmt_FixedPoint) = (PVOID)(peRootOffset + 0x142020);
	*(PVOID*)(&publicMethods.GetSuperComboMax_FixedPoint) = (PVOID)(peRootOffset + 0x142040);
	*(PVOID*)(&publicMethods.GetSuperComboPct_FixedPoint) = (PVOID)(peRootOffset + 0x142060);

	*(PVOID*)(&publicMethods.GetSCTimeAmt_FixedPoint) = (PVOID)(peRootOffset + 0x1420c0);
	*(PVOID*)(&publicMethods.GetSCTimeMax_FixedPoint) = (PVOID)(peRootOffset + 0x1420e0);
	*(PVOID*)(&publicMethods.GetSCTimePct_FixedPoint) = (PVOID)(peRootOffset + 0x142100);

	*(PVOID*)(&publicMethods.GetRevengeAmt_FixedPoint) = (PVOID)(peRootOffset + 0x142180);
	*(PVOID*)(&publicMethods.GetRevengeMax_FixedPoint) = (PVOID)(peRootOffset + 0x1421a0);
	*(PVOID*)(&publicMethods.GetRevengePct_FixedPoint) = (PVOID)(peRootOffset + 0x1421c0);

	*(PVOID*)(&publicMethods.GetUCTimeAmt_FixedPoint) = (PVOID)(peRootOffset + 0x142220);
	*(PVOID*)(&publicMethods.GetUCTimeMax_FixedPoint) = (PVOID)(peRootOffset + 0x142240);
	*(PVOID*)(&publicMethods.GetUCTimePct_FixedPoint) = (PVOID)(peRootOffset + 0x142260);
	*(PVOID*)(&publicMethods.GetStunAmt_FixedPoint) = (PVOID)(peRootOffset + 0x1422e0);
	*(PVOID*)(&publicMethods.GetStunMax_FixedPoint) = (PVOID)(peRootOffset + 0x142300);

	*(PVOID*)(&publicMethods.GetCurrentRootPosition) = (PVOID)(peRootOffset + 0x12d660);
	*(PVOID*)(&publicMethods.GetCurrentBonePositionByID) = (PVOID)(peRootOffset + 0x1427a0);

	staticMethods.GetBoneLabelByID = (char* (*)(int))(peRootOffset + 0x163260);
	staticMethods.GetLocatorPairEnd = (int (*)(unsigned int))(peRootOffset + 0x1632a0);
	staticMethods.ResetAfterMemento = (void(*)(Actor*))(peRootOffset + 0x151800);
	staticMethods.CopyBoneMatricesToLocators = (void(*)(Actor*, int))(peRootOffset + 0x153a60);
	staticMethods.UpdateLocatorWorldPositions = (void(*)(Actor*, int))(peRootOffset + 0x1538b0);
	staticMethods.BuildWorldMatrix = (void(*)(Actor*))(peRootOffset + 0x14f9c0);
	staticMethods.RebuildBodyBoxes = (void(*)(Actor*))(peRootOffset + 0x15fd40);
	staticMethods.LatchPreviousFrame = (void(*)(Actor*))(peRootOffset + 0x1537d0);
	staticMethods.LatchPrevHurtboxes = (void(*)(Actor*))(peRootOffset + 0x150060);
	staticMethods.LatchPrevPushboxes = (void(*)(Actor*))(peRootOffset + 0x1500b0);
	staticMethods.UpdateScreenRelativeEdges = (void(*)(Actor*))(peRootOffset + 0x153b60);
	staticMethods.ResetMotion = (void(__thiscall*)(void*))(peRootOffset + 0x12b530);
}

// Unit::cmdResetRound (0x563ca9..0x563cf5) after its setPosition, without
// stepping the animation: the rebuild runs only when the actor's vf_29c says
// it has a model, as there.
void Actor::PlaceAt(Actor* a, float x) {
	(a->*publicMethods.GetCurrentRootPosition)()[0] = x;
	staticMethods.ResetMotion((unsigned char*)a + 0xe0);
	typedef int(__thiscall* HasModel)(Actor*);
	if (!(*(HasModel**)a)[0x29c / 4](a)) return;
	staticMethods.CopyBoneMatricesToLocators(a, -1);
	staticMethods.UpdateLocatorWorldPositions(a, -1);
	staticMethods.BuildWorldMatrix(a);
	staticMethods.RebuildBodyBoxes(a);
	staticMethods.LatchPreviousFrame(a);
	staticMethods.LatchPrevHurtboxes(a);
	staticMethods.LatchPrevPushboxes(a);
}
