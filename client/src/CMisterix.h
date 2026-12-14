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

    static void Draw();  // drawingEvent: the life of the boss

    // A boss (a monster to kill) has one life for the whole server; its ped cannot be hurt on any PC.
    // PlayerHooks asks here before the game hurts a ped: true = it is a living boss, throw the damage
    // away (if my own player did it, it is counted and sent to the server).
    //  - OnDamageEvent: before the game even builds the damage (melee, bullets): no proof check, no flinch
    //  - OnDamageComputed: the rest (explosions, fire, cars...), `damage` = what the weapon wanted to do
    static bool OnDamageEvent(CPed* victim, CEntity* damager, int weaponType, float damage);
    static bool OnDamageComputed(CPed* victim, CEntity* damager, int weaponType, float damage);
    static bool IsBoss(CPed* ped);  // a living one
    // my kamehameha blew up here: `amount` for the bosses within `radius`
    static void BlastDamage(const CVector& pos, float radius, float amount);
    // a genkidama's wave reached `ped`. True = it is a boss: leave it alone (if the genkidama is mine it
    // takes a share of its life)
    static bool OnGenkidama(CPed* ped, bool mine);
    // my melee hit on a ped (not a boss) another PC drives (see PlayerHooks)
    static void RelayMeleeHit(class CNetworkPed* networkPed, int weapon, float damage);

    // the bestiary (F2 menu): one progress for the whole server
    static int GuideCount();
    static int DiscoveredCount();
    static std::string BestiaryLabel(int i);  // "??? - Angel Pine" until the group finds it
    static std::string BestiaryState(int i);  // free / awake / resting
    static std::string BestiaryHint(int i);
};
