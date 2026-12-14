#pragma once
#include <string>
// [private build] Misterix Mod (Automan & Zeb89, repack 2021) inside the co-op.
//
// The original mod lives in its own main.scm: 22 threads that wait for CJ at some spot and create a
// monster there. The co-op runs its own main.scm, so those threads are rewritten here, step by step, and
// shared: every myth exists once for the whole server (the server picks the owner, see misterix.h), the
// owner's game creates the monster, everybody sees it through the normal ped sync, it hunts the nearest
// player and its melee hits reach the other players (the ped sync alone does not carry melee).
//
// The models, map and vehicles of the mod are loaded by ModLoader (modloader\Misterix Mod). Without them
// (no "piggsy" ped model) this whole module stays off.
class CMisterix
{
public:
    static void Process();  // gameProcessEvent
    static void OnPacket(Packets::Misterix::Misterix* packet);

    // PlayerHooks: `damager` hurt the ped of the network player `victim` on this PC (the damage is thrown
    // away there). If the damager is one of my monsters and it was a melee hit, the victim is told.
    static void OnPedDamagedNetworkPlayer(CEntity* damager, CPed* victim, int weaponType, float damage);

    static bool IsInstalled();

    // damage on a monster this PC drives is multiplied by this (1 = not a monster)
    static float BossMultiplier(CPed* ped);
    // my melee hit on a ped another PC drives (see PlayerHooks)
    static void RelayMeleeHit(class CNetworkPed* networkPed, int weapon, float damage);

    // the bestiary (F2 menu): one progress for the whole server
    static int GuideCount();
    static int DiscoveredCount();
    static std::string BestiaryLabel(int i);  // "??? - Angel Pine" until the group finds it
    static std::string BestiaryState(int i);  // free / awake / resting
    static std::string BestiaryHint(int i);
};
