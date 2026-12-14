#pragma once
#include <map>
#include <set>
#include "network/packets/misterix.h"

// [private build] Misterix Mod: the server decides who wakes up each myth (see misterix.h). One owner per
// myth, first come first served; when it is over it rests for a while and can be woken up again.
class CMisterix
{
public:
    static void OnPacket(Packets::Misterix::Misterix* packet, CNetworkPlayer* player);
    static void PlayerLeft(CNetworkPlayer* player);
    static void Update();
    static bool IsMythPed(const pedid_t& ped);
    static void TellMythPed(CNetworkPlayer* player, const pedid_t& ped);  // before handing it to him

private:
    static void SendTable(CNetworkPlayer* onlyTo = nullptr);
    static void LoadProgress();
    static void SaveProgress();
    static void UpdateBosses(uint32_t now);

    static uint32_t ms_nDiscovered;  // the group's progress (misterix.txt)
    static std::set<uint64_t> ms_mythPeds;  // packed pedids of the monsters

    static uint8_t ms_aState[Packets::Misterix::Misterix::MAX_MYTHS];
    static CNetworkPlayer* ms_apOwner[Packets::Misterix::Misterix::MAX_MYTHS];
    static uint32_t ms_anIdleAt[Packets::Misterix::Misterix::MAX_MYTHS];  // COOLDOWN ends at
};
