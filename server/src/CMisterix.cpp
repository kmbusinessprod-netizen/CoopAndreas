#include "stdafx.h"
#include "CMisterix.h"
#include <chrono>
#include <algorithm>
#include <fstream>
#include <map>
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

// ------------------------------------------------------------------------------------------ bosses
//
// The life of a monster is kept here, not in anybody's game: every PC reports the damage of its own player,
// the server takes it away and tells everybody. So the boss is the same for all, whoever syncs its ped.
struct Boss
{
    pedid_t ped;
    uint8_t myth = 0;
    float hp = 0.0f, maxHp = 0.0f;
    uint32_t createdAt = 0, lastSent = 0, deadAt = 0;
    bool dirty = false;
};
static std::map<uint64_t, Boss> s_bosses;

// what one player can take from a boss: a burst, then this much per second (no weapon melts it at once)
struct Bucket
{
    float tokens = 0.0f;
    uint32_t last = 0;
};
static std::map<CNetworkPlayer*, Bucket> s_buckets;
static const float BUCKET_MAX = 700.0f;   // (Leatherface for two players: about 1.5-2 minutes at best)
static const float BUCKET_PER_SECOND = 160.0f;
static const float HIT_MAX = 3000.0f;
static const float GENKIDAMA_SHARE = 0.25f;      // of the whole life
static const float EXTRA_LIFE_PER_PLAYER = 0.35f;  // 2 players: x1.35, 6 players: x2.75
static const uint32_t BOSS_EVERY_MS = 2000;
static const uint32_t BOSS_DEAD_MS = 8000;       // a dead boss is repeated this long, then forgotten
static const uint32_t BOSS_GRACE_MS = 6000;      // its ped may reach the server a moment after it

static void SendBoss(Boss& b, uint32_t now, CNetworkPlayer* onlyTo = nullptr)
{
    P p{};
    p.kind = P::BOSS;
    p.myth = b.myth;
    p.ped = b.ped;
    p.amount = b.hp;
    p.target = (uint32_t)b.maxHp;
    if (onlyTo)
        GetPacketFactory().Send(p, onlyTo);
    else
    {
        GetPacketFactory().SendToAll(p);
        b.lastSent = now;
        b.dirty = false;
    }
}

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
        if (packet->amount > 0.0f && !s_bosses.count(packet->ped.packed()))
        {
            if (s_bosses.size() > 200)
                s_bosses.clear();
            float base = std::min(std::max(packet->amount, 100.0f), 200000.0f);
            int players = (int)CNetworkPlayerManager::m_pPlayers.size();
            Boss b;
            b.ped = packet->ped;
            b.myth = packet->myth;
            b.maxHp = base * (1.0f + EXTRA_LIFE_PER_PLAYER * (float)std::max(0, players - 1));
            b.hp = b.maxHp;
            b.createdAt = NowMs();
            s_bosses[packet->ped.packed()] = b;
            SendBoss(s_bosses[packet->ped.packed()], NowMs());
            printf("[Misterix] : jefe del mito %d, vida %.0f (%d jugadores)\n", myth, b.maxHp, players);
        }
        break;
    }
    case P::PED_HIT:
    {
        if (!packet->ped.valid())
            return;
        auto it = s_bosses.find(packet->ped.packed());
        if (it == s_bosses.end())
        {
            // not a boss: its syncer applies the hit
            packet->senderPlayerid = player->m_playerId;
            GetPacketFactory().SendToAll(*packet, player);
            return;
        }
        Boss& b = it->second;
        if (b.hp <= 0.0f)
            return;
        uint32_t now = NowMs();
        float amount = packet->amount;
        if (packet->value == P::GENKIDAMA)
            amount = b.maxHp * GENKIDAMA_SHARE;
        else if (packet->value == P::DIED)
            amount = b.hp;
        else
        {
            if (!(amount > 0.0f))
                return;  // (also NaN)
            amount = std::min(amount, HIT_MAX);
            Bucket& bucket = s_buckets[player];
            if (bucket.last == 0)
                bucket.tokens = BUCKET_MAX;
            else
                bucket.tokens = std::min(BUCKET_MAX, bucket.tokens + (now - bucket.last) / 1000.0f * BUCKET_PER_SECOND);
            bucket.last = now ? now : 1;
            amount = std::min(amount, bucket.tokens);
            bucket.tokens -= amount;
            if (!(amount > 0.0f))
                return;
        }
        b.hp -= amount;
        if (b.hp <= 0.0f)
        {
            b.hp = 0.0f;
            b.deadAt = now ? now : 1;
            SendBoss(b, now);
            printf("[Misterix] : jefe del mito %d muerto (ultimo golpe: %s)\n", (int)b.myth, player->m_Name);
        }
        else
            b.dirty = true;
        break;
    }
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

void CMisterix::UpdateBosses(uint32_t now)
{
    for (auto it = s_bosses.begin(); it != s_bosses.end();)
    {
        Boss& b = it->second;
        bool gone = false;
        if (b.deadAt != 0)
            gone = now - b.deadAt > BOSS_DEAD_MS;
        else if (now - b.createdAt > BOSS_GRACE_MS)
            gone = CNetworkPedManager::GetPed(b.ped) == nullptr;  // removed (everybody went away...)
        if (gone)
        {
            P p{};
            p.kind = P::BOSS_GONE;
            p.myth = b.myth;
            p.ped = b.ped;
            GetPacketFactory().SendToAll(p);
            it = s_bosses.erase(it);
            continue;
        }
        uint32_t every = b.deadAt != 0 ? 1000 : BOSS_EVERY_MS;
        if ((b.dirty && now - b.lastSent >= 150) || now - b.lastSent >= every)
            SendBoss(b, now);
        ++it;
    }
}

void CMisterix::PlayerLeft(CNetworkPlayer* player)
{
    s_buckets.erase(player);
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
    static uint32_t lastRun = 0, lastTable = 0, lastBosses = 0;
    uint32_t now = NowMs();
    if (now - lastBosses >= 100)
    {
        lastBosses = now;
        if (!s_bosses.empty())
            UpdateBosses(now);
    }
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
