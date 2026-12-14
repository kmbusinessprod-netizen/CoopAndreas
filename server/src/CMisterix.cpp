#include "stdafx.h"
#include "CMisterix.h"
#include <chrono>
#include <fstream>
#include <string>

using P = Packets::Misterix::Misterix;

uint8_t CMisterix::ms_aState[P::MAX_MYTHS] = {};
CNetworkPlayer* CMisterix::ms_apOwner[P::MAX_MYTHS] = {};
uint32_t CMisterix::ms_anIdleAt[P::MAX_MYTHS] = {};
uint32_t CMisterix::ms_nDiscovered = 0;
std::set<uint64_t> CMisterix::ms_mythPeds;
static bool s_progressLoaded = false;

static const uint32_t OWNER_LEFT_COOLDOWN_S = 30;
static const uint32_t MAX_COOLDOWN_S = 3600;
static const uint32_t TABLE_EVERY_MS = 5000;

static uint32_t NowMs()
{
    using namespace std::chrono;
    return (uint32_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// misterix.txt: one name per line (P::NAMES), the myths the group has found. It survives server restarts.
void CMisterix::LoadProgress()
{
    if (s_progressLoaded)
        return;
    s_progressLoaded = true;
    std::ifstream file("misterix.txt");
    std::string line;
    while (std::getline(file, line))
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back();
        for (int i = 0; i < P::MYTH_COUNT; i++)
            if (line == P::NAMES[i])
                ms_nDiscovered |= 1u << i;
    }
}

void CMisterix::SaveProgress()
{
    std::ofstream file("misterix.txt", std::ios::trunc);
    for (int i = 0; i < P::MYTH_COUNT; i++)
        if (ms_nDiscovered & (1u << i))
            file << P::NAMES[i] << "\n";
}

void CMisterix::SendTable(CNetworkPlayer* onlyTo)
{
    LoadProgress();
    P p{};
    p.kind = P::TABLE;
    p.discovered = ms_nDiscovered;
    for (int i = 0; i < P::MAX_MYTHS; i++)
        p.states[i] = ms_aState[i];
    if (onlyTo)
        GetPacketFactory().Send(p, onlyTo);
    else
        GetPacketFactory().SendToAll(p);
}

void CMisterix::OnPacket(P* packet, CNetworkPlayer* player)
{
    int myth = packet->myth;
    switch (packet->kind)
    {
    case P::REQUEST:
    {
        if (myth >= P::MAX_MYTHS)
            return;
        if (ms_aState[myth] != P::IDLE)
        {
            SendTable(player);  // he did not know yet
            return;
        }
        ms_aState[myth] = P::ACTIVE;
        ms_apOwner[myth] = player;
        LoadProgress();
        if (myth < P::MYTH_COUNT && !(ms_nDiscovered & (1u << myth)))
        {
            ms_nDiscovered |= 1u << myth;
            SaveProgress();
        }

        P start{};
        start.kind = P::START;
        start.myth = (uint8_t)myth;
        start.senderPlayerid = player->m_playerId;
        GetPacketFactory().Send(start, player);
        SendTable();
        printf("[Misterix] : mito %d despertado por %s\n", myth, player->m_Name);
        break;
    }
    case P::DONE:
    {
        if (myth >= P::MAX_MYTHS || ms_aState[myth] != P::ACTIVE || ms_apOwner[myth] != player)
            return;
        uint32_t seconds = packet->value;
        if (seconds > MAX_COOLDOWN_S)
            seconds = MAX_COOLDOWN_S;
        ms_aState[myth] = P::COOLDOWN;
        ms_apOwner[myth] = nullptr;
        ms_anIdleAt[myth] = NowMs() + seconds * 1000;
        SendTable();
        printf("[Misterix] : mito %d terminado (%s), vuelve en %u s\n", myth, player->m_Name, seconds);
        break;
    }
    case P::PED:
    {
        if (!packet->ped.valid())
            return;
        if (ms_mythPeds.size() > 4000)
            ms_mythPeds.clear();  // (ids of long gone peds)
        ms_mythPeds.insert(packet->ped.packed());
        packet->senderPlayerid = player->m_playerId;
        GetPacketFactory().SendToAll(*packet, player);
        break;
    }
    case P::PED_HIT:
    case P::HIT:
    {
        packet->senderPlayerid = player->m_playerId;
        GetPacketFactory().SendToAll(*packet, player);
        break;
    }
    default:
        break;
    }
}

bool CMisterix::IsMythPed(const pedid_t& ped)
{
    return ms_mythPeds.count(ped.packed()) != 0;
}

void CMisterix::TellMythPed(CNetworkPlayer* player, const pedid_t& ped)
{
    P p{};
    p.kind = P::PED;
    p.ped = ped;
    GetPacketFactory().Send(p, player);
}

void CMisterix::PlayerLeft(CNetworkPlayer* player)
{
    bool changed = false;
    for (int i = 0; i < P::MAX_MYTHS; i++)
    {
        if (ms_apOwner[i] != player)
            continue;
        // his monsters leave with him
        ms_apOwner[i] = nullptr;
        if (ms_aState[i] == P::ACTIVE)
        {
            ms_aState[i] = P::COOLDOWN;
            ms_anIdleAt[i] = NowMs() + OWNER_LEFT_COOLDOWN_S * 1000;
            changed = true;
        }
    }
    if (changed)
        SendTable();
}

void CMisterix::Update()
{
    static uint32_t lastRun = 0, lastTable = 0;
    uint32_t now = NowMs();
    if (now - lastRun < 500)
        return;
    lastRun = now;

    bool changed = false;
    for (int i = 0; i < P::MAX_MYTHS; i++)
    {
        // (int32_t) difference: correct across the 49-day wrap of the millisecond counter
        if (ms_aState[i] == P::COOLDOWN && (int32_t)(now - ms_anIdleAt[i]) >= 0)
        {
            ms_aState[i] = P::IDLE;
            changed = true;
        }
    }
    if (changed || now - lastTable >= TABLE_EVERY_MS)
    {
        lastTable = now;
        if (!CNetworkPlayerManager::m_pPlayers.empty())
            SendTable();
    }
}
