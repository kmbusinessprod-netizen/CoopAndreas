#pragma once
#include "network/packets/misterix.h"

// [private build] Misterix Mod: the server decides who wakes up each myth (see misterix.h). One owner per
// myth, first come first served; when it is over it rests for a while and can be woken up again.
class CMisterix
{
public:
    static void OnPacket(Packets::Misterix::Misterix* packet, CNetworkPlayer* player);
    static void PlayerLeft(CNetworkPlayer* player);
    static void Update();

private:
    static void SendTable(CNetworkPlayer* onlyTo = nullptr);
    static void LoadProgress();
    static void SaveProgress();

    static uint32_t ms_nDiscovered;  // the group's progress (misterix.txt)

    static uint8_t ms_aState[Packets::Misterix::Misterix::MAX_MYTHS];
    static CNetworkPlayer* ms_apOwner[Packets::Misterix::Misterix::MAX_MYTHS];
    static uint32_t ms_anIdleAt[Packets::Misterix::Misterix::MAX_MYTHS];  // COOLDOWN ends at
};
