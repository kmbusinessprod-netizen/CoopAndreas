#include "stdafx.h"
#include "CMisterix.h"
#include "CRadarSync.h"
#include "CSoundFile.h"
#include <CModelInfo.h>
#include <CRadar.h>
#include <CGame.h>
#include <map>
#include <set>

// Everything below follows data\script\main.scm of "Misterix Mod (Repack 2021)" instruction by
// instruction (the offsets in the comments are the ones of that file). The parameter types matter:
// where the script passes a float (150.0) a float is passed here, where it passes an integer an integer.
//
// Left out on purpose:
//  - 02A9 "immune to non-player" on every monster: the game only accepts damage from the LOCAL player
//    for such a ped, so the other players could never hurt it. Their proofs and health are kept.
//  - the thread that speeds the game clock up while CJ meditates (68052): one clock for everybody.
//  - what the mod changes at the start of a new game (all stats and cities unlocked, money, black suit):
//    the co-op has its own unlock menu and skins.

using namespace plugin;
using P = Packets::Misterix::Misterix;

namespace
{
// ------------------------------------------------------------------------------------------ the myths

enum eMyth
{
    M_PIG = 0,   // Piggsy with a chainsaw, Angel Pine sawmill
    M_BIGF,      // Bigfoot, Back o' Beyond
    M_NESSIE,    // the monster of the lake east of Palomino Creek
    M_GHOST,     // the ghost in the Johnson house
    M_LEATHER,   // Leatherface, the farm in Blueberry Acres
    M_JASON,     // Jason, the cabin in Shady Creeks
    M_YETI,      // the Yeti on Mount Chiliad
    M_ALIEN,     // the UFO and its aliens, Verdant Meadows
    M_NEMESIS,   // Nemesis with a rocket launcher, San Fierro
    M_COWBOY,    // the ghost cowboy, Las Payasadas
    M_DEAMON,    // the demons of the Green Palms refinery
    M_LIZARD,    // the lizard karateka, LV freight depot
    M_CHUCKUP,   // the guards of the Chuckup complex (MIB base)
    M_KIFFLOM,   // the Epsilon preacher in the sky temple
    M_EPSILON,   // the Epsilon truck that takes you up
    M_WORK,      // the two junkies of the underground lab
    M_SAMARA,    // Samara, the well in Montgomery
    M_GLOOP,     // the green goo delivery
    M_COUNT
};
static_assert(M_COUNT <= P::MAX_MYTHS, "too many myths for the packet");
static_assert(M_COUNT == P::MYTH_COUNT, "misterix.h NAMES must list the myths in this order");

struct Trigger
{
    float x, y, z, r;  // LOCATE_CHAR_ON_FOOT_3D: a box of +-r around the point, on foot only
    int rearmSeconds;  // how long it rests once it is over
    const char* name;
};

const Trigger TRIGGERS[M_COUNT] = {
    {-2229.3601f, -1149.094f, 15.6719f, 20.0f, 600, "PIG"},        // 62736
    {-865.3514f, -2181.0029f, 26.4099f, 30.0f, 600, "BIGF"},       // 62985
    {2007.941f, -132.3266f, 0.6068f, 500.0f, 120, "NESSIE"},       // 63614
    {2490.5701f, -1700.295f, 1014.742f, 3.0f, 600, "GHOST"},       // 63841
    {-529.9094f, -102.789f, 63.2969f, 50.0f, 600, "LEATHER"},      // 64092
    {-1640.663f, -2239.396f, 31.4766f, 10.0f, 600, "JASON"},       // 64334
    {-2582.4231f, -1543.739f, 434.9845f, 100.0f, 600, "YETI"},     // 64576
    {228.7055f, 2503.0061f, 16.4844f, 50.0f, 900, "ALIEN"},        // 64873
    {-1964.176f, 639.2203f, 46.5625f, 20.0f, 600, "NEMESIS"},      // 67034
    {-227.1285f, 2694.634f, 62.6875f, 40.0f, 600, "COWBOY"},       // 67264
    {-418.1245f, 1361.887f, 12.6535f, 10.0f, 600, "DEAMON"},       // 67570
    {1088.856f, 1072.5909f, 10.8359f, 60.0f, 600, "LIZARD"},       // 67866
    {1404.796f, 1059.088f, 10.8203f, 100.0f, 20, "CHUCKUP"},       // 68513
    {2517.9871f, 1544.8199f, 2011.106f, 5.0f, 20, "KIFFLOM"},      // 69443
    {2598.771f, 1553.548f, 2000.894f, 30.0f, 60, "EPSILON"},       // 69600
    {1459.155f, 1044.9301f, 1900.608f, 100.0f, 20, "WORK"},        // 69985
    {1271.765f, 295.104f, 18.8828f, 8.0f, 600, "SAMARA"},          // 70722
    {1404.796f, 1059.088f, 10.8203f, 100.0f, 300, "GLOOP"},        // 70979
};

// The guide: a "?" on the map for each myth that can be woken up, a vague hint when somebody gets close and
// the bestiary of the F2 menu. Text without accents: the game's font has none.
struct Guide
{
    bool marker;    // a "?" on the map (the two of the Chuckup base have the base icon already)
    float x, y, z;  // where the "?" goes: the spot, or the door that leads to it when it is inside
    const char* name;
    const char* zone;
    const char* hint;
};

const Guide GUIDES[M_COUNT] = {
    {true, -2229.3601f, -1149.094f, 15.6719f, "Piggsy", "Angel Pine",
        "Se escucha una motosierra entre los arboles..."},
    {true, -865.3514f, -2181.0029f, 26.4099f, "Bigfoot", "Back o Beyond", "Hay huellas enormes en el barro..."},
    {true, 2007.941f, -132.3266f, 0.6068f, "Monstruo del lago", "Red County", "Algo grande se mueve bajo el agua..."},
    // the house is interior 3: the "?" goes on its front door
    {true, 2495.3f, -1687.5f, 13.5f, "Fantasma de los Johnson", "Grove Street",
        "Hace un frio extrano en esta casa..."},
    {true, -529.9094f, -102.789f, 63.2969f, "Leatherface", "Red County", "Huele a carne podrida..."},
    {true, -1640.663f, -2239.396f, 31.4766f, "Jason", "Shady Creeks", "Hay una mascara de hockey tirada en el suelo..."},
    {true, -2582.4231f, -1543.739f, 434.9845f, "Yeti", "Monte Chiliad", "Algo aulla en lo alto de la montana..."},
    {true, 228.7055f, 2503.0061f, 16.4844f, "OVNI", "Verdant Meadows", "Luces raras en el cielo del desierto..."},
    {true, -1964.176f, 639.2203f, 46.5625f, "Nemesis", "San Fierro", "Pasos pesados... alguien busca a los S.T.A.R.S."},
    {true, -227.1285f, 2694.634f, 62.6875f, "Vaquero fantasma", "Las Payasadas", "Una armonica suena con el viento..."},
    {true, -418.1245f, 1361.887f, 12.6535f, "Demonios", "Green Palms", "Huele a azufre..."},
    {true, 1088.856f, 1072.5909f, 10.8359f, "Lagarto karateka", "Las Venturas", "Ruidos de pelea... pero no se ve a nadie."},
    {false, 1404.796f, 1059.088f, 10.8203f, "Hombres de negro", "Base Chuckup", nullptr},
    // inside the sky temple: the "?" on the mod's door "DUMP003" (vegasN.ipl)
    {true, 1415.2f, 2027.0f, 13.65f, "Predicador Epsilon", "Las Venturas", "Una voz repite: Kifflom..."},
    // the temple floor reached through the offices of the base (doors "OFFICES" and "DUNMP200")
    {true, 1374.653f, 1019.972f, 10.8f, "Camion Epsilon", "Base Chuckup",
        "Detras de estas oficinas hay algo que no deberia estar aqui..."},
    // the underground lab (door "BEIAMME")
    {true, 1464.105f, 1045.14f, 10.8f, "Laboratorio", "Base Chuckup", "Se oyen voces bajo tierra..."},
    {true, 1271.765f, 295.104f, 18.8828f, "Samara", "Montgomery", "Una nina llora dentro de un pozo..."},
    {false, 1404.796f, 1059.088f, 10.8203f, "Barril verde", "Base Chuckup", nullptr},
};

const float HINT_DISTANCE = 120.0f;  // a hint when somebody gets this close to a sleeping myth...
const float HINT_RESET = 250.0f;     // ...once per visit: again after going this far
const int SPRITE_MYSTERY = 37;       // the game's "?" radar icon

struct Hunter
{
    int ped;
    int target;  // ped handle of the player it is after, 0 = none (he died: pick again)
};

struct Run
{
    bool active = false;
    int pc = 0;              // where the script is (line number of the last wait)
    unsigned int wake = 0;   // game time it sleeps until
    unsigned int loadStart = 0;
    unsigned int startedAt = 0;
    bool bodyDone = false;   // the script ended; what it created is looked after until it is gone
    int h[40];               // the script's local variables (handles)
    int i = 0;               // loop counter
    std::vector<int> peds;   // every ped it created
    std::vector<int> cars;
    std::vector<Hunter> hunters;
    int object = -1;
    int blip = -1;
    unsigned int farSince = 0;
    unsigned int lastCare = 0;

    Run()
    {
        for (int& v : h)
            v = -1;
    }
};

Run s_runs[M_COUNT];
uint8_t s_table[M_COUNT] = {};            // the server's table (offline: mine)
uint32_t s_discovered = 0;                // the group's progress (from the server)
bool s_tableSeen = false;                 // the first table of a session only sets it, without announcing
int s_markers[M_COUNT] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
bool s_hinted[M_COUNT] = {};
std::set<uint64_t> s_mythPeds;  // packed pedids of every monster (mine and the others')
unsigned int s_lastRequest[M_COUNT] = {};
unsigned int s_offlineIdleAt[M_COUNT] = {};

const unsigned int BODY_TIMEOUT_MS = 15 * 60 * 1000;  // a script stuck this long is cleaned up
const float FAR_DISTANCE = 400.0f;                    // nobody this close to what it created...
const unsigned int FAR_MS = 45000;                    // ...for this long: remove it

// ------------------------------------------------------------------------------------------ helpers

unsigned int Now()
{
    return CTimer::m_snTimeInMilliseconds;
}

// (int) difference: fine across the wrap of the counter
bool Reached(unsigned int now, unsigned int when)
{
    return (int)(now - when) >= 0;
}

CPed* Ped(int handle)
{
    return handle > 0 ? CPools::GetPed(handle) : nullptr;
}

CVehicle* Car(int handle)
{
    return handle > 0 ? CPools::GetVehicle(handle) : nullptr;
}

CObject* Obj(int handle)
{
    return handle > 0 ? CPools::GetObject(handle) : nullptr;
}

// a command on a ped / car that may be gone already: the game does not check the handle
template <plugin::Commands C, typename... A>
void PedDo(int handle, A... args)
{
    if (Ped(handle))
        Command<C>(handle, args...);
}

template <plugin::Commands C, typename... A>
void CarDo(int handle, A... args)
{
    if (Car(handle))
        Command<C>(handle, args...);
}

// this PC drives the ped: not synced at all, or synced by me (after a handover another PC may drive it)
bool ISync(CPed* ped)
{
    CNetworkPed* networkPed = ped ? CNetworkPedManager::GetPed(ped) : nullptr;
    return !networkPed || networkPed->m_bSyncing;
}

bool IsMythPed(CPed* ped)
{
    CNetworkPed* networkPed = ped ? CNetworkPedManager::GetPed(ped) : nullptr;
    return networkPed && s_mythPeds.count(networkPed->m_pedId.packed()) != 0;
}

int MyRef()
{
    CPlayerPed* me = FindPlayerPed(0);
    return me ? CPools::GetPedRef(me) : -1;
}

// me and every other player that has a ped here
void ForEachPlayer(const std::function<void(CPed*)>& fn)
{
    if (CPlayerPed* me = FindPlayerPed(0))
        fn(me);
    for (CNetworkPlayer* player : CNetworkPlayerManager::m_pPlayers)
        if (player->m_pPed && CPoolGuard::IsPedAlive(player->m_pPed))
            fn(player->m_pPed);
}

bool InBox(const CVector& p, float x, float y, float z, float r)
{
    return fabsf(p.x - x) <= r && fabsf(p.y - y) <= r && fabsf(p.z - z) <= r;
}

bool AnyPlayerInBox(float x, float y, float z, float r)
{
    bool found = false;
    ForEachPlayer([&](CPed* ped) { found |= InBox(ped->GetPosition(), x, y, z, r); });
    return found;
}

bool AnyPlayerNearPed(int handle, float r)
{
    CPed* ped = Ped(handle);
    if (!ped)
        return false;
    CVector p = ped->GetPosition();
    return AnyPlayerInBox(p.x, p.y, p.z, r);
}

float NearestPlayerDistance(const CVector& pos)
{
    float best = 1e9f;
    ForEachPlayer([&](CPed* ped) { best = std::min(best, (ped->GetPosition() - pos).Magnitude()); });
    return best;
}

// the living player closest to `pos`
CPed* NearestLivingPlayer(const CVector& pos, float maxDistance, float* outDistance = nullptr)
{
    CPed* best = nullptr;
    float bestD = maxDistance;
    ForEachPlayer(
        [&](CPed* ped)
        {
            if (ped->m_fHealth <= 0.0f)
                return;
            float d = (ped->GetPosition() - pos).Magnitude();
            if (d < bestD)
            {
                bestD = d;
                best = ped;
            }
        });
    if (outDistance)
        *outDistance = bestD;
    return best;
}

bool PlayerInCar(CVehicle* car)
{
    bool found = false;
    ForEachPlayer([&](CPed* ped) { found |= ped->m_nPedFlags.bInVehicle && ped->m_pVehicle == car; });
    return found;
}

bool ModelExists(int id)
{
    return id >= 0 && id < 20000 && CModelInfo::ms_modelInfoPtrs[id] != nullptr;
}

int ModelByName(const char* name)
{
    int index = -1;
    char buffer[32];
    strncpy_s(buffer, name, _TRUNCATE);
    return CModelInfo::GetModelInfo(buffer, &index) ? index : -1;
}

// REQUEST_MODEL for every id, true once they are all in memory
bool ModelsReady(const int* ids, int count)
{
    bool ready = true;
    for (int i = 0; i < count; i++)
    {
        if (!ModelExists(ids[i]))
            return false;  // (the caller times out and gives up)
        if (!Command<Commands::HAS_MODEL_LOADED>(ids[i]))
        {
            Command<Commands::REQUEST_MODEL>(ids[i]);
            ready = false;
        }
    }
    return ready;
}

bool TwoModelsReady(int a, int b)
{
    const int ids[] = {a, b};
    return ModelsReady(ids, 2);
}

bool AnimReady(const char* block)
{
    if (Command<Commands::HAS_ANIMATION_LOADED>(block))
        return true;
    Command<Commands::REQUEST_ANIMATION>(block);
    return false;
}

void Release(std::initializer_list<int> ids)
{
    for (int id : ids)
        if (ModelExists(id))
            Command<Commands::MARK_MODEL_AS_NO_LONGER_NEEDED>(id);
}

// ------------------------------------------------------------------------------------------ bosses
//
// A monster to kill has ONE life for the whole server (misterix.h, BOSS). Nobody's game decides it: on
// every PC the ped itself cannot be hurt (the hooks below swallow the damage, whatever its proofs are and
// whoever syncs it), each PC reports the damage of its own player, the server takes it from the shared
// life and tells everybody; at 0 the PC that syncs the ped kills it. Offline this PC is its own server.

// the shared life of each monster, in points of weapon damage (an M4 bullet is 30, see ShapeDamage)
int BossLife(int model)
{
    switch (model)
    {
    case 265: return 24000;  // Piggsy
    case 144: return 24000;  // Leatherface
    case 166: return 24000;  // Jason
    case 266: return 14000;  // Bigfoot
    case 33: return 5000;    // the cowboy
    case 252: return 4000;   // Nemesis
    case 165: return 3000;   // the lizard
    case 145: return 2500;   // the demons
    case 179: return 2000;   // Samara
    case 214: return 1500;   // the yeti
    case 146: return 800;    // the aliens
    default: return 0;
    }
}

struct Boss
{
    pedid_t ped{};     // online
    int handle = -1;   // offline: the ped itself
    int myth = -1;
    float hp = 0.0f, maxHp = 0.0f;
    unsigned int seen = 0;      // (GetTickCount) the server's last word about it
    bool dead = false;          // the shared life ran out
    bool toldDied = false;
    unsigned int lastKill = 0;
    int kills = 0;
    unsigned int lastMelee = 0;
    float pending = 0.0f;       // my damage, not sent yet
    bool pendingGenkidama = false;
};
std::map<uint64_t, Boss> s_bosses;  // online: by packed ped id
std::map<int, Boss> s_soloBosses;   // offline: by ped handle

const float GENKIDAMA_SHARE = 0.25f;  // (offline; the server has its own)

Boss* BossOf(CPed* ped)
{
    if (!ped || (s_bosses.empty() && s_soloBosses.empty()))
        return nullptr;
    if (!s_bosses.empty())
    {
        if (CNetworkPed* networkPed = CNetworkPedManager::GetPed(ped))
        {
            auto it = s_bosses.find(networkPed->m_pedId.packed());
            if (it != s_bosses.end())
                return &it->second;
        }
    }
    if (!s_soloBosses.empty())
    {
        auto it = s_soloBosses.find(CPools::GetPedRef(ped));
        if (it != s_soloBosses.end())
            return &it->second;
    }
    return nullptr;
}

// what a hit is worth against the shared life
float ShapeDamage(int weapon, float raw)
{
    if (!(raw > 0.0f))
        return 0.0f;
    if (weapon == 1 || (weapon == 8 && raw > 500.0f))  // the star (and the katana, same combo: 999)
        return 60.0f;
    if (weapon >= 0 && weapon <= 15)  // fists, bat, chainsaw...
        return std::min(std::max(raw * 1.5f, 10.0f), 80.0f);
    if ((weapon >= 22 && weapon <= 34) || weapon == 38)  // guns: half of what the bullet does
        return std::min(std::max(raw * 0.5f, 3.0f), 60.0f);
    if (weapon == 37 || weapon == 18)  // fire
        return std::min(raw, 60.0f);
    if (weapon == 16 || weapon == 35 || weapon == 36 || weapon == 39 || weapon == 51)  // explosions
        return std::min(raw, 500.0f);
    return std::min(raw, 400.0f);  // run over, and the rest
}

// my player did it (on foot, or driving the car that hit)
bool IsMine(CEntity* damager)
{
    CPlayerPed* me = FindPlayerPed(0);
    if (!damager || !me)
        return false;
    if (damager == me)
        return true;
    return damager->m_nType == ENTITY_TYPE_VEHICLE && ((CVehicle*)damager)->m_pDriver == me;
}

int CreateChar(Run& r, int pedType, int model, float x, float y, float z)
{
    if (!ModelExists(model) || !CPoolGuard::EnsureFreePedSlot())
        return -1;
    int handle = -1;
    Command<Commands::CREATE_CHAR>(pedType, model, x, y, z, &handle);
    if (!Ped(handle))
        return -1;
    r.peds.push_back(handle);
    int life = BossLife(model);
    Boss boss;
    boss.handle = handle;
    boss.myth = (int)(&r - s_runs);
    boss.hp = boss.maxHp = (float)life;
    boss.seen = GetTickCount();
    CNetworkPed* networkPed = CNetworkPedManager::GetPed(Ped(handle));
    if (networkPed && CNetwork::m_bConnected)
    {
        s_mythPeds.insert(networkPed->m_pedId.packed());
        if (life)
        {
            boss.ped = networkPed->m_pedId;
            s_bosses[networkPed->m_pedId.packed()] = boss;  // (until the server answers with the real life)
        }
        P p{};
        p.kind = P::PED;
        p.myth = (uint8_t)(&r - s_runs);
        p.ped = networkPed->m_pedId;
        p.amount = (float)life;
        GetPacketFactory().Send(p);
    }
    else
    {
        if (networkPed)
            s_mythPeds.insert(networkPed->m_pedId.packed());
        if (life)
            s_soloBosses[handle] = boss;
    }
    return handle;
}

int CreateCar(Run& r, int model, float x, float y, float z)
{
    if (!ModelExists(model) || !CPoolGuard::EnsureFreeVehicleSlot())
        return -1;
    int handle = -1;
    Command<Commands::CREATE_CAR>(model, x, y, z, &handle);
    if (!Car(handle))
        return -1;
    r.cars.push_back(handle);
    return handle;
}

// 0850 + 05E2 of the script ("follow_actor $3", "kill_actor $3"). $3 was CJ; here it is the player the
// monster is after, and UpdateHunters() keeps choosing the closest living one.
void SetTarget(Hunter& hunter, CPed* target)
{
    if (!Ped(hunter.ped) || !target)
        return;
    int ref = CPools::GetPedRef(target);
    Command<Commands::TASK_FOLLOW_FOOTSTEPS>(hunter.ped, ref);
    Command<Commands::TASK_KILL_CHAR_ON_FOOT>(hunter.ped, ref);
    hunter.target = ref;
}

void Hunt(Run& r, int ped)
{
    if (!Ped(ped))
        return;
    Hunter* hunter = nullptr;
    for (Hunter& h : r.hunters)
        if (h.ped == ped)
            hunter = &h;
    if (!hunter)
    {
        r.hunters.push_back({ped, 0});
        hunter = &r.hunters.back();
    }
    CPed* me = FindPlayerPed(0);
    CPed* target = (me && me->m_fHealth > 0.0f) ? me : NearestLivingPlayer(Ped(ped)->GetPosition(), 300.0f);
    if (target)
        SetTarget(*hunter, target);
}

void UpdateHunters(Run& r)
{
    for (auto it = r.hunters.begin(); it != r.hunters.end();)
    {
        CPed* monster = Ped(it->ped);
        if (!monster || monster->m_fHealth <= 0.0f)
        {
            it = r.hunters.erase(it);
            continue;
        }
        if (!ISync(monster))
        {
            it->target = 0;  // another PC drives it now (it took it over): it hunts from there
            ++it;
            continue;
        }
        CPed* current = Ped(it->target);
        if (current && current->m_fHealth <= 0.0f)
        {
            it->target = 0;  // he died: the kill task ended with him
            current = nullptr;
        }
        float bestD = 0.0f;
        CPed* best = NearestLivingPlayer(monster->GetPosition(), 300.0f, &bestD);
        if (best)
        {
            if (!current)
                SetTarget(*it, best);
            else if (best != current && bestD + 15.0f < (current->GetPosition() - monster->GetPosition()).Magnitude())
                SetTarget(*it, best);  // somebody else is clearly closer
        }
        ++it;
    }
}

int AddBlip(eBlipType type, eBlipDisplay display, int sprite, float x, float y, float z)
{
    int blip = CRadarSync::SetLocalCoordBlip(type, CVector(x, y, z), 0, display);
    if (blip != -1)
        CRadar::SetBlipSprite(blip, sprite);
    return blip;
}

void RemoveBlip(int& blip)
{
    if (blip != -1)
        CRadarSync::ClearLocalBlip(blip);
    blip = -1;
}

void SendPacket(uint8_t kind, int myth, int value = 0)
{
    if (!CNetwork::m_bConnected)
        return;
    P p{};
    p.kind = kind;
    p.myth = (uint8_t)myth;
    p.value = (uint16_t)value;
    GetPacketFactory().Send(p);
}

// the myth is over: what is left of it goes away and the server is told
void Finish(int myth, bool deleteEntities)
{
    Run& r = s_runs[myth];
    for (int ped : r.peds)
    {
        if (!Ped(ped) || !ISync(Ped(ped)))
            continue;  // (driven by another PC now: it looks after it)
        if (deleteEntities)
            Command<Commands::DELETE_CHAR>(ped);
        else
            Command<Commands::MARK_CHAR_AS_NO_LONGER_NEEDED>(ped);
    }
    for (int car : r.cars)
    {
        if (!Car(car))
            continue;
        Command<Commands::LOCK_CAR_DOORS>(car, 1);  // (the Epsilon truck locks its passenger in)
        if (deleteEntities && !PlayerInCar(Car(car)))
            Command<Commands::DELETE_CAR>(car);
        else
            Command<Commands::MARK_CAR_AS_NO_LONGER_NEEDED>(car);
    }
    if (Obj(r.object))
        Command<Commands::DELETE_OBJECT>(r.object);
    RemoveBlip(r.blip);
    if (myth == M_EPSILON && MyRef() > 0)
    {
        // the script leaves these on CJ for the rest of the game; here they end with the ride
        Command<Commands::SET_CHAR_CANT_BE_DRAGGED_OUT>(MyRef(), 0);
        Command<Commands::SET_CHAR_STAY_IN_CAR_WHEN_JACKED>(MyRef(), 0);
    }
    r = Run();

    if (CNetwork::m_bConnected)
        SendPacket(P::DONE, myth, TRIGGERS[myth].rearmSeconds);
    else
    {
        s_table[myth] = P::COOLDOWN;
        s_offlineIdleAt[myth] = Now() + TRIGGERS[myth].rearmSeconds * 1000;
    }
}

// ------------------------------------------------------------------------------------------ the scripts
//
// Each myth is the body of one thread of the original script, written as a resumable function: it runs
// until the next wait, remembers where it was in r.pc and comes back there on a later frame.

#define MX_BEGIN()                                                                                                     \
    switch (r.pc)                                                                                                      \
    {                                                                                                                  \
    case 0:

// Every resume point needs one number used twice (stored in r.pc, and as the `case` label). `id` is written
// ONCE in each macro body and kept in an enum constant, so both uses are the same number whatever the
// preprocessor does with __COUNTER__; + 1 keeps it away from `case 0`.
#define MX_LABEL_(id)                                                                                                  \
    {                                                                                                                  \
        enum { mxResume = (id) };                                                                                      \
        r.pc = mxResume;                                                                                               \
    case mxResume:;                                                                                                    \
    }
#define MX_LABEL() MX_LABEL_(__COUNTER__ + 1)

#define MX_WAIT_(ms, id)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        enum { mxResume = (id) };                                                                                      \
        r.wake = now + (ms);                                                                                           \
        r.pc = mxResume;                                                                                               \
        return;                                                                                                        \
    case mxResume:;                                                                                                    \
    } while (0)
#define MX_WAIT(ms) MX_WAIT_(ms, __COUNTER__ + 1)

#define MX_WAIT_UNTIL_(condition, id)                                                                                  \
    do                                                                                                                 \
    {                                                                                                                  \
        enum { mxResume = (id) };                                                                                      \
        r.pc = mxResume;                                                                                               \
    case mxResume:                                                                                                     \
        if (!(condition))                                                                                              \
            return;                                                                                                    \
    } while (0)
#define MX_WAIT_UNTIL(condition) MX_WAIT_UNTIL_(condition, __COUNTER__ + 1)

// load_model ... / wait until available (gives the myth up if they never arrive)
#define MX_LOAD_(id, ...)                                                                                              \
    do                                                                                                                 \
    {                                                                                                                  \
        enum { mxResume = (id) };                                                                                      \
        r.loadStart = now;                                                                                             \
        r.pc = mxResume;                                                                                               \
    case mxResume:                                                                                                     \
    {                                                                                                                  \
        static const int ids[] = {__VA_ARGS__};                                                                        \
        if (!ModelsReady(ids, (int)(sizeof(ids) / sizeof(ids[0]))))                                                    \
        {                                                                                                              \
            if (now - r.loadStart > 20000)                                                                             \
                r.bodyDone = true;                                                                                     \
            return;                                                                                                    \
        }                                                                                                              \
    }                                                                                                                  \
    } while (0)
#define MX_LOAD(...) MX_LOAD_(__COUNTER__ + 1, __VA_ARGS__)

#define MX_END()                                                                                                       \
    }                                                                                                                  \
    r.bodyDone = true;

// 62716 'PIG'
void RunPig(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(265, 341);
    r.h[2] = CreateChar(r, 9, 265, -2191.4409f, -1181.563f, 15.6719f);
    PedDo<Commands::GIVE_WEAPON_TO_CHAR>(r.h[2], 9, 1);
    PedDo<Commands::GIVE_WEAPON_TO_CHAR>(r.h[2], 9, 1);
    PedDo<Commands::SET_CHAR_PROOFS>(r.h[2], 1, 1, 0, 1, 1);
    PedDo<Commands::SET_CHAR_BULLETPROOF_VEST>(r.h[2], 1);  // 093B
    PedDo<Commands::SET_CHAR_HEALTH>(r.h[2], 10000);
    PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[2], 0);
    PedDo<Commands::SHUT_CHAR_UP>(r.h[2], 1);
    Hunt(r, r.h[2]);
    Release({265, 341});
    MX_END();  // (the script waits for him to die and lets him go: Care() does)
}

// 62965 'BIGF'
void RunBigfoot(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(266);
    r.h[5] = CreateChar(r, 4, 266, -746.4245f, -2174.1589f, 36.4592f);
    PedDo<Commands::SET_CHAR_PROOFS>(r.h[5], 0, 0, 1, 1, 1);
    PedDo<Commands::SET_CHAR_BULLETPROOF_VEST>(r.h[5], 1);
    PedDo<Commands::SET_CHAR_USES_UPPERBODY_DAMAGE_ANIMS_ONLY>(r.h[5], 1);  // 0946
    PedDo<Commands::SET_CHAR_HEALTH>(r.h[5], 5000);
    PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[5], 0);
    PedDo<Commands::SHUT_CHAR_UP>(r.h[5], 1);
    Command<Commands::SET_NEXT_DESIRED_MOVE_STATE>(6);
    Release({266});
    MX_WAIT(1800);
    if (MyRef() > 0)
        PedDo<Commands::TASK_HAND_GESTURE>(r.h[5], MyRef());  // 0A1D: turns to look at CJ
    MX_WAIT(1000);
    if (MyRef() > 0)
        PedDo<Commands::TASK_HAND_GESTURE>(r.h[5], MyRef());
    for (r.i = 0; r.i < 11; r.i++)  // 63174..63299
    {
        MX_WAIT(1000);
        PedDo<Commands::TASK_JUMP>(r.h[5], 1);
    }
    MX_WAIT(2000);
    PedDo<Commands::TASK_TOGGLE_DUCK>(r.h[5], 1);
    MX_WAIT(500);
    PedDo<Commands::TASK_WEAPON_ROLL>(r.h[5], 1);
    MX_WAIT(1000);
    PedDo<Commands::TASK_WEAPON_ROLL>(r.h[5], 1);
    MX_WAIT(1000);
    PedDo<Commands::TASK_TOGGLE_DUCK>(r.h[5], 0);
    MX_WAIT(1000);
    PedDo<Commands::TASK_SHAKE_FIST>(r.h[5]);
    MX_WAIT_UNTIL(!Ped(r.h[5]) || AnyPlayerNearPed(r.h[5], 30.0f));  // 63372
    PedDo<Commands::TASK_GO_STRAIGHT_TO_COORD>(r.h[5], -782.5711f, -2106.624f, 24.6489f, 7, -2);
    MX_WAIT(7000);
    PedDo<Commands::TASK_GO_STRAIGHT_TO_COORD>(r.h[5], -855.5757f, -1928.864f, 15.023f, 7, -2);
    MX_WAIT(15000);
    PedDo<Commands::TASK_GO_STRAIGHT_TO_COORD>(r.h[5], -944.2416f, -1963.871f, 48.211f, 7, -2);
    // 63486: while he sprints, 2.5 times faster, until somebody reaches the hill
    MX_LABEL();
    if (Ped(r.h[5]))
    {
        if (!Command<Commands::IS_CHAR_PLAYING_ANIM>(r.h[5], "SPRINT_PANIC"))
            return;
        Command<Commands::SET_CHAR_ANIM_SPEED>(r.h[5], "SPRINT_PANIC", 2.5f);
        if (!AnyPlayerInBox(-842.2995f, -2352.6631f, 47.4523f, 30.0f))
            return;
    }
    MX_END();
}

// 63594 'NESSIE' (who dies next to it: see LocalNessie(), on every PC)
void RunNessie(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(209);
    r.h[6] = CreateChar(r, 4, 209, 2007.941f, -132.3266f, 0.6068f);
    PedDo<Commands::SET_CHAR_PROOFS>(r.h[6], 1, 1, 1, 1, 1);
    PedDo<Commands::SET_CHAR_BULLETPROOF_VEST>(r.h[6], 1);
    PedDo<Commands::SET_CHAR_DROWNS_IN_WATER>(r.h[6], 0);
    PedDo<Commands::SET_CHAR_HEALTH>(r.h[6], 5000);
    PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[6], 0);
    PedDo<Commands::SHUT_CHAR_UP>(r.h[6], 1);
    Release({209});
    MX_END();
}

// 63821 'GHOST'
void RunGhost(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(212);
    r.h[8] = CreateChar(r, 4, 212, 2499.811f, -1708.193f, 1018.344f);
    // the script links her to interior 5, but the Johnson house is interior 3: a ped of another interior
    // is not drawn. Here she belongs to the interior the player is standing in, so she can be seen.
    PedDo<Commands::SET_CHAR_AREA_VISIBLE>(r.h[8], CGame::currArea);
    PedDo<Commands::SET_CHAR_PROOFS>(r.h[8], 1, 1, 1, 1, 1);
    PedDo<Commands::SET_CHAR_BULLETPROOF_VEST>(r.h[8], 1);
    PedDo<Commands::SET_CHAR_HEALTH>(r.h[8], 5000);
    PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[8], 0);
    PedDo<Commands::SHUT_CHAR_UP>(r.h[8], 1);
    PedDo<Commands::SET_CHAR_NEVER_TARGETTED>(r.h[8], 1);
    MX_WAIT(500);
    PedDo<Commands::TASK_GO_STRAIGHT_TO_COORD>(r.h[8], 2499.5349f, -1701.097f, 1015.547f, 4, -2);
    MX_WAIT(6000);
    PedDo<Commands::TASK_GO_STRAIGHT_TO_COORD>(r.h[8], 2490.5701f, -1700.295f, 1014.742f, 4, -2);
    MX_WAIT(6500);
    PedDo<Commands::REMOVE_CHAR_ELEGANTLY>(r.h[8]);
    r.peds.clear();  // gone with the fade
    Release({212});
    MX_END();
}

// 64072 'LEATHER'
void RunLeatherface(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(144, 341);
    r.h[10] = CreateChar(r, 9, 144, -529.9094f, -102.789f, 63.2969f);
    PedDo<Commands::GIVE_WEAPON_TO_CHAR>(r.h[10], 9, 1);
    PedDo<Commands::GIVE_WEAPON_TO_CHAR>(r.h[10], 9, 1);
    PedDo<Commands::SET_CHAR_PROOFS>(r.h[10], 1, 1, 0, 1, 1);
    PedDo<Commands::SET_CHAR_BULLETPROOF_VEST>(r.h[10], 1);
    PedDo<Commands::SET_CHAR_HEALTH>(r.h[10], 10000);
    PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[10], 0);
    Hunt(r, r.h[10]);
    Release({144, 341});
    MX_END();
}

// 64314 'JASON'
void RunJason(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(166, 335);
    r.h[11] = CreateChar(r, 9, 166, -1629.264f, -2232.229f, 31.4766f);
    PedDo<Commands::GIVE_WEAPON_TO_CHAR>(r.h[11], 4, 1);
    PedDo<Commands::GIVE_WEAPON_TO_CHAR>(r.h[11], 4, 1);
    PedDo<Commands::SET_CHAR_PROOFS>(r.h[11], 1, 1, 0, 1, 1);
    PedDo<Commands::SET_CHAR_BULLETPROOF_VEST>(r.h[11], 1);
    PedDo<Commands::SET_CHAR_HEALTH>(r.h[11], 10000);
    PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[11], 0);
    Hunt(r, r.h[11]);
    Release({166, 335});
    MX_END();
}

// 64556 'YETI'
void RunYeti(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(214);
    r.loadStart = now;
    MX_WAIT_UNTIL(AnimReady("CRACK") || now - r.loadStart > 20000);
    r.h[12] = CreateChar(r, 9, 214, -2582.4231f, -1543.739f, 434.9845f);
    PedDo<Commands::SET_CHAR_PROOFS>(r.h[12], 1, 0, 1, 1, 1);
    PedDo<Commands::SET_CHAR_HEALTH>(r.h[12], 200);
    PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[12], 0);
    PedDo<Commands::SHUT_CHAR_UP>(r.h[12], 1);
    Command<Commands::SET_NEXT_DESIRED_MOVE_STATE>(6);
    if (Command<Commands::HAS_ANIMATION_LOADED>("CRACK"))
        PedDo<Commands::TASK_PLAY_ANIM_NON_INTERRUPTABLE>(r.h[12], "CRCKIDLE4", "CRACK", 4.0f, 1, 0, 0, 0, -1);
    MX_WAIT_UNTIL(!Ped(r.h[12]) || AnyPlayerNearPed(r.h[12], 10.0f));  // 64784
    Hunt(r, r.h[12]);
    MX_WAIT(10000);
    Release({214});
    Command<Commands::REMOVE_ANIMATION>("CRACK");
    MX_END();
}

// 64853 'ALIEN'
void RunAliens(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(469, 145, 165, 146);
    r.h[13] = CreateCar(r, 469, 19.1923f, 2458.073f, 177.8753f);
    CarDo<Commands::SET_CAR_PROOFS>(r.h[13], 0, 1, 1, 1, 1);
    if (Car(r.h[13]) && CPoolGuard::EnsureFreePedSlot())
    {
        Command<Commands::CREATE_RANDOM_CHAR_AS_DRIVER>(r.h[13], &r.h[14]);
        if (Ped(r.h[14]))
            r.peds.push_back(r.h[14]);
    }
    if (MyRef() > 0)
        CarDo<Commands::HELI_KEEP_ENTITY_IN_VIEW>(r.h[13], MyRef(), -1, 150.0f, 200.0f);
    MX_WAIT(2000);
    CarDo<Commands::HELI_GOTO_COORDS>(r.h[13], 228.7055f, 2503.0061f, 190.4844f, 180.0f, 200.0f);
    MX_WAIT(30000);
    for (r.i = 0; r.i < 21; r.i++)  // 15@ .. 35@: one alien every 6 seconds, dropped from the ship
    {
        r.h[15] = CreateChar(r, 9, 146, 228.7055f, 2503.0061f, 189.4844f);
        PedDo<Commands::SET_CHAR_PROOFS>(r.h[15], 1, 0, 1, 1, 1);
        PedDo<Commands::SET_CHAR_HEALTH>(r.h[15], 200);
        PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[15], 0);
        PedDo<Commands::SHUT_CHAR_UP>(r.h[15], 1);
        Hunt(r, r.h[15]);
        if (r.i < 20)
        {
            MX_WAIT(6000);
        }
    }
    MX_WAIT(114000);
    CarDo<Commands::HELI_GOTO_COORDS>(r.h[13], 19.1923f, 2458.073f, 101.8753f, 100.0f, 120.0f);
    MX_WAIT(12000);
    CarDo<Commands::EXPLODE_CAR_IN_CUTSCENE>(r.h[13]);
    Release({469, 145, 165, 146});
    MX_END();
}

// 67014 'NEMESIS'
void RunNemesis(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(252, 360);
    r.h[36] = CreateChar(r, 9, 252, -1964.176f, 639.2203f, 46.5625f);
    PedDo<Commands::SET_CHAR_USES_UPPERBODY_DAMAGE_ANIMS_ONLY>(r.h[36], 1);
    PedDo<Commands::SET_CHAR_BULLETPROOF_VEST>(r.h[36], 1);
    PedDo<Commands::GIVE_WEAPON_TO_CHAR>(r.h[36], 36, 9999);
    PedDo<Commands::SET_CHAR_DROPS_WEAPONS_WHEN_DEAD>(r.h[36], 1);
    PedDo<Commands::SET_CHAR_PROOFS>(r.h[36], 0, 1, 1, 1, 1);
    PedDo<Commands::SET_CHAR_HEALTH>(r.h[36], 500);
    PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[36], 0);
    PedDo<Commands::SHUT_CHAR_UP>(r.h[36], 1);
    Command<Commands::SET_NEXT_DESIRED_MOVE_STATE>(6);
    PedDo<Commands::SET_CURRENT_CHAR_WEAPON>(r.h[36], 36);
    Hunt(r, r.h[36]);
    Release({252, 360});
    MX_END();
}

// 67244 'COWBOY'
void RunCowboy(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(33, 352);
    r.h[37] = CreateChar(r, 9, 33, -240.3415f, 2718.0249f, 62.6875f);
    PedDo<Commands::GIVE_WEAPON_TO_CHAR>(r.h[37], 28, 9999);
    PedDo<Commands::GIVE_WEAPON_TO_CHAR>(r.h[37], 28, 9999);
    PedDo<Commands::SET_CHAR_WEAPON_SKILL>(r.h[37], 2);
    PedDo<Commands::SET_CHAR_ACCURACY>(r.h[37], 100);
    PedDo<Commands::SET_CHAR_PROOFS>(r.h[37], 0, 0, 0, 0, 0);
    PedDo<Commands::SET_CHAR_USES_UPPERBODY_DAMAGE_ANIMS_ONLY>(r.h[37], 1);
    PedDo<Commands::SET_CHAR_BULLETPROOF_VEST>(r.h[37], 1);
    PedDo<Commands::SET_CHAR_HEALTH>(r.h[37], 800);
    PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[37], 0);
    PedDo<Commands::TASK_GO_STRAIGHT_TO_COORD>(r.h[37], -240.1638f, 2708.3391f, 62.6875f, 7, -2);
    MX_WAIT(2000);
    Hunt(r, r.h[37]);
    Release({33, 352});
    MX_END();
}

// 67550 'DEAMON'
void RunDemons(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(145);
    for (r.i = 0; r.i < 2; r.i++)
    {
        if (r.i == 0)
            r.h[38] = CreateChar(r, 9, 145, -440.9528f, 1443.49f, 21.2903f);
        else
            r.h[38] = CreateChar(r, 9, 145, -395.554f, 1279.561f, 8.4888f);
        PedDo<Commands::SET_CHAR_PROOFS>(r.h[38], 0, 1, 1, 1, 1);
        PedDo<Commands::SET_CHAR_USES_UPPERBODY_DAMAGE_ANIMS_ONLY>(r.h[38], 1);
        PedDo<Commands::SET_CHAR_BULLETPROOF_VEST>(r.h[38], 1);
        PedDo<Commands::SET_CHAR_HEALTH>(r.h[38], 600);
        PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[38], 0);
        PedDo<Commands::SHUT_CHAR_UP>(r.h[38], 1);
        Hunt(r, r.h[38]);
    }
    Release({145});
    MX_END();
}

// 67846 'LIZARD'
void RunLizard(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(165);
    r.h[1] = CreateChar(r, 9, 165, 1088.856f, 1072.5909f, 10.8359f);
    PedDo<Commands::SET_CHAR_PROOFS>(r.h[1], 1, 1, 1, 0, 0);
    PedDo<Commands::GIVE_MELEE_ATTACK_TO_CHAR>(r.h[1], 6, 6);
    PedDo<Commands::SET_CHAR_USES_UPPERBODY_DAMAGE_ANIMS_ONLY>(r.h[1], 1);
    PedDo<Commands::SET_CHAR_BULLETPROOF_VEST>(r.h[1], 1);
    PedDo<Commands::SET_CHAR_HEALTH>(r.h[1], 500);
    PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[1], 0);
    PedDo<Commands::SHUT_CHAR_UP>(r.h[1], 1);
    Hunt(r, r.h[1]);
    Release({165});
    MX_END();
}

// 68493 'CHUCKUP': the guards (the pickups and the gang zones are local, see LocalWorld())
void RunChuckup(Run& r, unsigned int now)
{
    static const struct
    {
        int model;
        float x, y, z;
    } GUARDS[10] = {
        {105, 1443.04f, 1120.5f, 26.9681f},   {106, 1491.842f, 1078.043f, 26.9681f},
        {107, 1492.179f, 978.4699f, 26.9681f}, {105, 1475.29f, 908.238f, 26.9681f},
        {106, 1381.266f, 928.5806f, 26.9681f}, {107, 1352.338f, 1019.277f, 26.9681f},
        {105, 1282.024f, 1108.423f, 26.7781f}, {106, 1443.08f, 1120.913f, 26.9681f},
        {107, 1309.991f, 1177.26f, 15.117f},   {105, 1307.569f, 1177.637f, 15.117f},
    };
    MX_BEGIN();
    MX_LOAD(105, 106, 107, 358, 353);
    for (r.i = 0; r.i < 10; r.i++)
        r.h[r.i] = CreateChar(r, 8, GUARDS[r.i].model, GUARDS[r.i].x, GUARDS[r.i].y, GUARDS[r.i].z);
    for (r.i = 0; r.i < 10; r.i++)
        PedDo<Commands::GIVE_WEAPON_TO_CHAR>(r.h[r.i], r.i < 8 ? 34 : 29, 9999);
    for (r.i = 0; r.i < 8; r.i++)
        PedDo<Commands::SET_CHAR_STAY_IN_SAME_PLACE>(r.h[r.i], 1);
    Release({105, 106, 107, 358, 353});
    MX_END();
}

// 69423 'KIFFLOM' (the parachute for whoever walks in is local, see LocalWorld())
void RunKifflom(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(68);
    r.h[0] = CreateChar(r, 4, 68, 2517.9871f, 1544.8199f, 2011.106f);
    PedDo<Commands::SET_CHAR_PROOFS>(r.h[0], 1, 1, 1, 1, 1);
    if (MyRef() > 0)
        PedDo<Commands::TASK_HAND_GESTURE>(r.h[0], MyRef());
    Release({68});
    MX_END();
}

// 69580 'EPSILON'
void RunEpsilon(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(422);
    r.h[0] = CreateCar(r, 422, 2546.6279f, 1595.193f, 10.8203f);
    if (MyRef() > 0)
    {
        Command<Commands::SET_CHAR_CANT_BE_DRAGGED_OUT>(MyRef(), 1);
        Command<Commands::SET_CHAR_STAY_IN_CAR_WHEN_JACKED>(MyRef(), 1);
    }
    CarDo<Commands::CHANGE_CAR_COLOUR>(r.h[0], 3, 3);
    CarDo<Commands::DAMAGE_CAR_PANEL>(r.h[0], 0);
    CarDo<Commands::DAMAGE_CAR_PANEL>(r.h[0], 7);
    CarDo<Commands::DAMAGE_CAR_DOOR>(r.h[0], 0);
    CarDo<Commands::DAMAGE_CAR_DOOR>(r.h[0], 7);
    Release({422});
    MX_WAIT_UNTIL(!Car(r.h[0]) || (FindPlayerPed(0) && FindPlayerPed(0)->m_nPedFlags.bInVehicle &&
                                      FindPlayerPed(0)->m_pVehicle == Car(r.h[0])));
    MX_WAIT(500);
    CarDo<Commands::LOCK_CAR_DOORS>(r.h[0], 4);
    CarDo<Commands::DAMAGE_CAR_PANEL>(r.h[0], 0);
    CarDo<Commands::DAMAGE_CAR_PANEL>(r.h[0], 7);
    CarDo<Commands::DAMAGE_CAR_DOOR>(r.h[0], 0);
    CarDo<Commands::DAMAGE_CAR_DOOR>(r.h[0], 7);
    r.blip = AddBlip(BLIP_CONTACTPOINT, BLIP_DISPLAY_BOTH, 37, 1427.556f, 1998.651f, 10.8203f);
    // 69884: in the truck, at the marker
    MX_WAIT_UNTIL(!Car(r.h[0]) || (FindPlayerPed(0) && FindPlayerPed(0)->m_nPedFlags.bInVehicle &&
                                      FindPlayerPed(0)->m_pVehicle == Car(r.h[0]) &&
                                      InBox(FindPlayerPed(0)->GetPosition(), 1427.556f, 1998.651f, 10.8203f, 3.0f)));
    if (Car(r.h[0]) && MyRef() > 0)
        Command<Commands::WARP_CHAR_FROM_CAR_TO_COORD>(MyRef(), 2511.281f, 1544.698f, 2011.631f);
    MX_WAIT(3000);
    CarDo<Commands::DELETE_CAR>(r.h[0]);
    r.cars.clear();
    RemoveBlip(r.blip);
    MX_END();
}

// 69965 'WORK' (the weapon pickups are local, see LocalWorld())
void RunWork(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(35, 44);
    r.loadStart = now;
    MX_WAIT_UNTIL(AnimReady("CRACK") || now - r.loadStart > 20000);
    r.h[0] = CreateChar(r, 4, 35, 1453.516f, 1021.646f, 1901.656f);
    r.h[1] = CreateChar(r, 4, 44, 1442.4919f, 1021.321f, 1901.656f);
    if (Command<Commands::HAS_ANIMATION_LOADED>("CRACK"))
    {
        PedDo<Commands::TASK_PLAY_ANIM_NON_INTERRUPTABLE>(r.h[0], "CRCKIDLE2", "CRACK", 4.0f, 1, 0, 0, 0, -1);
        PedDo<Commands::TASK_PLAY_ANIM_NON_INTERRUPTABLE>(r.h[1], "CRCKIDLE4", "CRACK", 4.0f, 1, 0, 0, 0, -1);
    }
    PedDo<Commands::SET_CHAR_HEADING>(r.h[0], 90.0f);
    PedDo<Commands::SET_CHAR_HEADING>(r.h[1], 90.0f);
    Release({35, 44});
    MX_END();
}

// 70702 'SAMARA'
void RunSamara(Run& r, unsigned int now)
{
    MX_BEGIN();
    MX_LOAD(179);
    r.h[0] = CreateChar(r, 9, 179, 1271.765f, 295.104f, 18.8828f);
    PedDo<Commands::SET_CHAR_PROOFS>(r.h[0], 1, 0, 1, 1, 1);
    PedDo<Commands::SET_CHAR_USES_UPPERBODY_DAMAGE_ANIMS_ONLY>(r.h[0], 1);
    PedDo<Commands::SET_CHAR_BULLETPROOF_VEST>(r.h[0], 1);
    PedDo<Commands::SET_CHAR_HEALTH>(r.h[0], 300);
    PedDo<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(r.h[0], 0);
    PedDo<Commands::TASK_GO_STRAIGHT_TO_COORD>(r.h[0], 1277.4871f, 292.5541f, 19.5625f, 4, -2);
    MX_WAIT(1000);
    PedDo<Commands::TASK_JUMP>(r.h[0], 1);
    MX_WAIT(5000);
    Hunt(r, r.h[0]);
    Release({179});
    MX_END();
}

// 70959 'GLOOP'
void RunGloop(Run& r, unsigned int now)
{
    MX_BEGIN();
    r.h[2] = ModelByName("green_gloop");
    if (r.h[2] < 0)
    {
        r.bodyDone = true;
        return;
    }
    r.loadStart = now;
    MX_WAIT_UNTIL(now - r.loadStart > 20000 || TwoModelsReady(470, r.h[2]));
    if (!Command<Commands::HAS_MODEL_LOADED>(470) || !Command<Commands::HAS_MODEL_LOADED>(r.h[2]))
    {
        r.bodyDone = true;
        return;
    }
    r.h[0] = CreateCar(r, 470, 1425.486f, 1017.826f, 10.8203f);
    if (Car(r.h[0]))
    {
        Command<Commands::CREATE_OBJECT_NO_OFFSET>(r.h[2], 1425.649f, 1015.799f, 12.2249f, &r.object);
        if (Obj(r.object))
            Command<Commands::ATTACH_OBJECT_TO_CAR>(r.object, r.h[0], 0.1f, 0.15f, 0.1f, 90.0f, 0.0f, 0.0f);
    }
    Release({470, r.h[2]});
    MX_WAIT_UNTIL(!Car(r.h[0]) || (FindPlayerPed(0) && FindPlayerPed(0)->m_nPedFlags.bInVehicle &&
                                      FindPlayerPed(0)->m_pVehicle == Car(r.h[0])));
    MX_WAIT(500);
    r.blip = AddBlip(BLIP_CONTACTPOINT, BLIP_DISPLAY_BOTH, 52, 10.3479f, 1371.032f, 9.1719f);
    MX_WAIT_UNTIL(!Car(r.h[0]) || Command<Commands::IS_CAR_DEAD>(r.h[0]));  // 71202
    MX_WAIT(500);
    RemoveBlip(r.blip);
    // 71232: the barrel has to end up at the drop point
    MX_WAIT_UNTIL(!Obj(r.object) || InBox(Obj(r.object)->GetPosition(), 10.3479f, 1371.032f, 9.1719f, 5.0f));
    MX_WAIT(500);
    if (Obj(r.object))
    {
        Command<Commands::DELETE_OBJECT>(r.object);
        Command<Commands::ADD_SCORE>(0, 50000);
    }
    r.object = -1;
    MX_END();
}

typedef void (*RunFn)(Run&, unsigned int);
const RunFn SCRIPTS[M_COUNT] = {
    RunPig,     RunBigfoot, RunNessie, RunGhost,   RunLeatherface, RunJason, RunYeti,   RunAliens, RunNemesis,
    RunCowboy,  RunDemons,  RunLizard, RunChuckup, RunKifflom,     RunEpsilon, RunWork, RunSamara, RunGloop,
};

// what a finished (or stuck) script left behind: dead monsters are let go, and when every player is
// far away for a while the rest is removed so the myth can happen again later
void Care(int myth, unsigned int now)
{
    Run& r = s_runs[myth];
    if (now - r.lastCare < 1000)
        return;
    r.lastCare = now;

    float nearest = 1e9f;
    bool othersDrive = false;  // a monster was taken over by another PC: that one decides when it goes
    for (auto it = r.peds.begin(); it != r.peds.end();)
    {
        CPed* ped = Ped(*it);
        if (!ped)
        {
            it = r.peds.erase(it);
            continue;
        }
        if (ped->m_fHealth <= 0.0f || Command<Commands::IS_CHAR_DEAD>(*it))
        {
            if (ISync(ped))
                Command<Commands::MARK_CHAR_AS_NO_LONGER_NEEDED>(*it);
            it = r.peds.erase(it);
            continue;
        }
        if (!ISync(ped))
            othersDrive = true;
        nearest = std::min(nearest, NearestPlayerDistance(ped->GetPosition()));
        ++it;
    }
    for (auto it = r.cars.begin(); it != r.cars.end();)
    {
        CVehicle* car = Car(*it);
        if (!car)
        {
            it = r.cars.erase(it);
            continue;
        }
        if (r.bodyDone && Command<Commands::IS_CAR_DEAD>(*it))
        {
            Command<Commands::MARK_CAR_AS_NO_LONGER_NEEDED>(*it);
            it = r.cars.erase(it);
            continue;
        }
        nearest = std::min(nearest, NearestPlayerDistance(car->GetPosition()));
        ++it;
    }

    bool hasEntities = !r.peds.empty() || !r.cars.empty();
    if (r.bodyDone && !hasEntities)
    {
        Finish(myth, false);
        return;
    }
    if (!r.bodyDone && now - r.startedAt > BODY_TIMEOUT_MS && !othersDrive)
    {
        Finish(myth, true);
        return;
    }
    // (only once the script is over: the Epsilon truck, for one, is created 2 km below its player)
    if (r.bodyDone && hasEntities && !othersDrive && nearest > std::max(FAR_DISTANCE, TRIGGERS[myth].r + 150.0f))
    {
        if (r.farSince == 0)
            r.farSince = now;
        else if (now - r.farSince > FAR_MS)
            Finish(myth, true);
    }
    else
        r.farSince = 0;
}

void SetDiscovered(uint32_t mask);  // (the guide, below)

void StartMyth(int myth)
{
    Run& r = s_runs[myth];
    if (r.active)
        return;
    r = Run();
    r.active = true;
    r.startedAt = Now();
    r.wake = Now();
    s_table[myth] = P::ACTIVE;
    if (!CNetwork::m_bConnected)
    {
        s_tableSeen = true;
        SetDiscovered(s_discovered | (1u << myth));
    }
    printf("[Misterix] despierta '%s'\n", TRIGGERS[myth].name);
}

// ------------------------------------------------------------------------------------------ local things
//
// What every PC does for its own player: pickups, gang zones, the radiation of Area 69, the monster of the
// lake killing whoever comes close... (nothing here creates synced peds or cars)

struct PickupDef
{
    int model, type, ammo;
    float x, y, z;
};

const PickupDef PICKUPS[] = {
    // mission 0 (INITIAL): the heavy weapons of the Chuckup armoury
    {362, 15, 1500, 1353.67f, 1155.1f, 10.8f},
    {359, 15, 1500, 1353.67f, 1156.6f, 10.8f},
    {360, 15, 1500, 1353.67f, 1158.1f, 10.8f},
    {361, 15, 1500, 1353.67f, 1159.6f, 10.8f},
    // 68608 'CHUCKUP'
    {366, 2, 800, 1478.749f, 937.2214f, 10.8203f},
    {339, 2, 1, 1365.701f, 1062.2939f, 10.8203f},
    {331, 2, 1, 1364.272f, 1062.1851f, 10.8203f},
    // 70080 'WORK'
    {356, 2, 400, 1432.7629f, 1096.373f, 1900.608f},
    {346, 2, 250, 1432.615f, 1094.698f, 1900.608f},
    {347, 2, 250, 1432.657f, 1092.679f, 1900.608f},
    {348, 2, 400, 1432.665f, 1090.613f, 1900.608f},
    {349, 2, 300, 1432.564f, 1087.625f, 1900.608f},
    {350, 2, 300, 1462.433f, 1096.762f, 1900.608f},
    {351, 2, 300, 1462.589f, 1095.028f, 1900.608f},
    {372, 2, 800, 1462.495f, 1093.272f, 1900.608f},
    {352, 2, 800, 1462.459f, 1090.761f, 1900.608f},
    {353, 2, 800, 1447.2271f, 1095.197f, 1900.608f},
    {355, 2, 800, 1443.11f, 1093.584f, 1900.608f},
    {357, 2, 800, 1449.787f, 1094.984f, 1900.608f},
    {358, 2, 800, 1452.241f, 1015.315f, 1900.608f},
    {343, 2, 800, 1450.3101f, 1015.214f, 1900.608f},
    {342, 2, 800, 1448.359f, 1015.147f, 1900.608f},
    {344, 2, 800, 1446.554f, 1015.175f, 1900.608f},
    {363, 2, 800, 1444.7581f, 1015.275f, 1900.608f},
};
const int PICKUP_COUNT = sizeof(PICKUPS) / sizeof(PICKUPS[0]);

struct ZoneDef
{
    const char* zone;
    int gang, density;
};

const ZoneDef ZONES[] = {
    // mission 0 (INITIAL): where the original gave these zones to the Ballas (gang 0), Misterix gives
    // them to Grove Street (gang 1) -> the Ballas lose them
    {"GLN1", 0, 0},   {"GLN1", 1, 40},   {"GLN2A", 0, 0},  {"GLN2A", 1, 40},  {"LIND1A", 0, 0}, {"LIND1A", 1, 20},
    {"LIND1B", 0, 0}, {"LIND1B", 1, 20}, {"LIND2A", 0, 0}, {"LIND2A", 1, 20}, {"LIND2B", 0, 0}, {"LIND2B", 1, 20},
    {"LIND3", 0, 0},  {"LIND3", 1, 20},  {"SMB1", 1, 20},  {"SMB2", 1, 20},   {"OVS", 1, 40},   {"RING", 1, 40},
    {"ROY", 1, 40},   {"CAM", 0, 40},    {"PIRA", 0, 40},  {"DRAG", 1, 40},   {"BIGE", 0, 40},  {"ELCA", 0, 40},
    // 69086 'CHUCKUP'
    {"LVA1", 1, 40},  {"LVA2", 1, 40},   {"LVA3", 1, 40},  {"LVA4", 1, 40},   {"LVA5", 1, 40},
};

struct GeneratorDef
{
    int model, colour1, colour2, forceSpawn, alarm, doorLock, minDelay, maxDelay;
    float x, y, z, angle;
};

// mission 0 (INITIAL): the vehicles parked in the Chuckup complex and around (plate "_MIB__")
const GeneratorDef GENERATORS[] = {
    {610, -1, 1, 1, 0, 0, 0, 10000, 1469.589f, 1017.811f, 10.8203f, 180.0f},
    {515, -1, 1, 3, 0, 0, 0, 10000, 1303.6801f, 1144.621f, 10.8203f, 180.0f},
    {591, -1, 1, 3, 0, 0, 0, 10000, 1303.6801f, 1159.621f, 10.8203f, 180.0f},
    {425, -1, 1, 1, 0, 0, 0, 10000, 1405.934f, 923.2549f, 10.813f, 90.0f},
    {548, -1, 1, 1, 0, 0, 0, 10000, 1388.441f, 1039.7469f, 10.8203f, 240.0f},
    {539, -1, 65, 65, 0, 0, 0, 10000, 1489.48f, 1017.82f, 10.8203f, 90.0f},
    {568, -1, 110, 73, 0, 0, 0, 10000, 1425.198f, 1055.41f, 10.8203f, 90.0f},
    {522, -1, 1, 1, 0, 0, 0, 10000, 1492.49f, 1026.5f, 10.8203f, 90.0f},
    {522, -1, 1, 1, 0, 0, 0, 10000, -229.0f, 1401.641f, 40.0f, 90.0f},
    {487, -1, 3, 1, 0, 0, 0, 10000, 2506.3491f, -1696.324f, 17.5975f, 90.0f},
    {514, -1, 3, 1, 0, 0, 0, 10000, 317.0f, 1830.0f, 17.65f, 180.0f},
    {584, -1, 3, 1, 0, 0, 0, 10000, 317.0f, 1845.0f, 17.65f, 180.0f},
};

int s_pickups[PICKUP_COUNT];
int s_cashPickup = -1;
int s_baseBlip = -1;
bool s_worldApplied = false;  // pickups, zones, car generators, blip: once per game session
bool s_nessieKilledMe = false;
bool s_gotParachute = false;
unsigned int s_lastHazard = 0;
unsigned int s_playableSince = 0;
unsigned int s_lastTime = 0;
bool s_wasAuthenticated = false;

// the vomit of the Epsilon temple (69175 'PISS'), once per session, on this player only
struct
{
    int pc = 0;
    unsigned int wake = 0;
    unsigned int loadStart = 0;
    bool done = false;
} s_puke;

// ------------------------------------------------------------------------------------------ the guide

int CountDiscovered()
{
    int n = 0;
    for (int i = 0; i < M_COUNT; i++)
        if (s_discovered & (1u << i))
            n++;
    return n;
}

void SetDiscovered(uint32_t mask)
{
    mask &= (1u << M_COUNT) - 1;
    uint32_t added = mask & ~s_discovered;
    s_discovered = mask;
    if (!s_tableSeen)
    {
        s_tableSeen = true;  // what the group had found before I came in: no announcement
        return;
    }
    for (int i = 0; i < M_COUNT; i++)
    {
        if (!(added & (1u << i)))
            continue;
        CChat::AddMessage("{c7a6ff}[Misterix] {d6dce8}Misterio descubierto: {ffffff}%s {d6dce8}(%d/%d)", GUIDES[i].name,
            CountDiscovered(), M_COUNT);
        char text[160];
        sprintf_s(text, "~y~Misterio descubierto~s~: %s (%d/%d)", GUIDES[i].name, CountDiscovered(), M_COUNT);
        CHud::SetHelpMessage(text, true, false, false);
    }
}

// the "?" of every myth that can be woken up now, and the hint for whoever gets close to one
void UpdateGuide(CPlayerPed* me, bool settled, unsigned int now)
{
    static unsigned int lastRun = 0, lastHint = 0;
    if (now - lastRun < 500)
        return;
    lastRun = now;

    CVector pos = me->GetPosition();
    for (int i = 0; i < M_COUNT; i++)
    {
        const Guide& g = GUIDES[i];
        // (created once the game has settled; dying or a cutscene does not take them away)
        bool show = g.marker && s_table[i] == P::IDLE && (settled || s_markers[i] != -1);
        if (show && s_markers[i] == -1)
        {
            s_markers[i] = AddBlip(BLIP_COORD, BLIP_DISPLAY_BLIP_ONLY, SPRITE_MYSTERY, g.x, g.y, g.z);
            // short range, like the shops: always on the big map, on the radar only when it is close
            int index = s_markers[i] != -1 ? CRadar::GetActualBlipArrayIndex(s_markers[i]) : -1;
            if (index != -1)
                CRadar::ms_RadarTrace[index].m_bShortRange = 1;
        }
        else if (!show && s_markers[i] != -1)
            RemoveBlip(s_markers[i]);

        if (!g.hint)
            continue;
        float d = (pos - CVector(g.x, g.y, g.z)).Magnitude();
        if (d > HINT_RESET)
            s_hinted[i] = false;
        else if (settled && !s_hinted[i] && d < HINT_DISTANCE && s_table[i] == P::IDLE && now - lastHint > 8000)
        {
            s_hinted[i] = true;
            lastHint = now;
            CHud::SetHelpMessage(g.hint, false, false, false);
        }
    }
}

void ClearGuide()
{
    // (a handle of a game that is gone does not match any blip anymore: removing it does nothing)
    for (int i = 0; i < M_COUNT; i++)
    {
        RemoveBlip(s_markers[i]);
        s_hinted[i] = false;
    }
}

// ------------------------------------------------------------------------------------------ adopted monsters
//
// A monster whose owner died or went far is handed to the closest player (the server does it, like for
// random peds). The PC that drives it now keeps it hunting, and removes it when everybody left it alone.

struct Adopted
{
    Hunter hunter;
    unsigned int farSince;
};
std::vector<Adopted> s_adopted;

// the music of the hunt
unsigned int s_music = 0;
float s_musicVolume = 0.0f;
unsigned int s_musicLastNear = 0;
const float MUSIC_VOLUME = 0.3f;       // in the background (times the game's sound effects volume)
const unsigned int MUSIC_GRACE = 2000; // no monster around for this long: fade out

bool InMyRuns(int handle)
{
    for (Run& r : s_runs)
        if (r.active)
            for (int ped : r.peds)
                if (ped == handle)
                    return true;
    return false;
}

void UpdateAdopted(unsigned int now)
{
    // monsters I drive that no script of mine created
    for (CNetworkPed* networkPed : CNetworkPedManager::m_pPeds)
    {
        CPed* ped = networkPed->m_pPed;
        if (!networkPed->m_bSyncing || !ped || ped->m_fHealth <= 0.0f || !s_mythPeds.count(networkPed->m_pedId.packed()))
            continue;
        int handle = CPools::GetPedRef(ped);
        if (InMyRuns(handle))
            continue;
        bool known = false;
        for (Adopted& a : s_adopted)
            known |= a.hunter.ped == handle;
        if (!known)
        {
            ped->SetCharCreatedBy(2);  // a mission char: the population must not take it away
            s_adopted.push_back({{handle, 0}, 0});
        }
    }
    for (auto it = s_adopted.begin(); it != s_adopted.end();)
    {
        CPed* monster = Ped(it->hunter.ped);
        if (!monster || monster->m_fHealth <= 0.0f || !ISync(monster))
        {
            if (monster && monster->m_fHealth <= 0.0f && ISync(monster))
                Command<Commands::MARK_CHAR_AS_NO_LONGER_NEEDED>(it->hunter.ped);
            it = s_adopted.erase(it);  // dead, gone, or handed on again
            continue;
        }
        if (NearestPlayerDistance(monster->GetPosition()) > FAR_DISTANCE)
        {
            if (it->farSince == 0)
                it->farSince = now;
            else if (now - it->farSince > FAR_MS)
            {
                Command<Commands::DELETE_CHAR>(it->hunter.ped);  // (synced: gone for everybody)
                it = s_adopted.erase(it);
                continue;
            }
        }
        else
            it->farSince = 0;

        CPed* current = Ped(it->hunter.target);
        if (current && current->m_fHealth <= 0.0f)
            current = nullptr;
        float bestD = 0.0f;
        CPed* best = NearestLivingPlayer(monster->GetPosition(), 300.0f, &bestD);
        if (best && (!current || (best != current &&
                                     bestD + 15.0f < (current->GetPosition() - monster->GetPosition()).Magnitude())))
            SetTarget(it->hunter, best);
        ++it;
    }
}

// the boss fights: my damage goes out, a dead boss is killed by the PC that drives its ped
void TendBoss(Boss& b, CPed* ped, bool iDrive, unsigned int tick)
{
    if (!ped || !iDrive)
        return;
    int ref = CPools::GetPedRef(ped);
    if (!b.dead)
    {
        if (ped->m_fHealth <= 0.0f)
        {
            // it died here some other way: over for everybody
            if (!b.toldDied)
            {
                b.toldDied = true;
                if (b.ped.valid() && CNetwork::m_bConnected)
                {
                    P p{};
                    p.kind = P::PED_HIT;
                    p.ped = b.ped;
                    p.value = P::DIED;
                    GetPacketFactory().Send(p);
                }
                else
                    b.dead = true;
            }
        }
        else if (ped->m_fHealth < 500.0f)
        {
            // (the ped sync carries at most 255 of health: a monster taken over arrives with that)
            ped->m_fMaxHealth = std::max(ped->m_fMaxHealth, 1000.0f);
            ped->m_fHealth = 1000.0f;
        }
        return;
    }
    if (ped->m_fHealth <= 0.0f || Command<Commands::IS_CHAR_DEAD>(ref) || tick - b.lastKill < 400)
        return;
    b.lastKill = tick;
    ped->m_nPhysicalFlags.bBulletProof = false;
    ped->m_nPhysicalFlags.bFireProof = false;
    ped->m_nPhysicalFlags.bExplosionProof = false;
    ped->m_nPhysicalFlags.bCollisionProof = false;
    ped->m_nPhysicalFlags.bMeleeProof = false;
    if (b.kills++ == 0)
        Command<Commands::SET_CHAR_HEALTH>(ref, 0);
    else
    {
        ped->m_fHealth = 0.0f;
        Command<Commands::TASK_DIE>(ref);
    }
}

void FlushBoss(Boss& b, bool online)
{
    if (b.dead)
    {
        b.pending = 0.0f;
        b.pendingGenkidama = false;
        return;
    }
    if (online)
    {
        if (b.pendingGenkidama)
        {
            P p{};
            p.kind = P::PED_HIT;
            p.ped = b.ped;
            p.value = P::GENKIDAMA;
            GetPacketFactory().Send(p);
        }
        if (b.pending > 0.0f)
        {
            P p{};
            p.kind = P::PED_HIT;
            p.ped = b.ped;
            p.amount = b.pending;
            GetPacketFactory().Send(p);
        }
    }
    else
    {
        if (b.pendingGenkidama)
            b.hp -= b.maxHp * GENKIDAMA_SHARE;
        b.hp -= b.pending;
        if (b.hp <= 0.0f)
        {
            b.hp = 0.0f;
            b.dead = true;
        }
    }
    b.pending = 0.0f;
    b.pendingGenkidama = false;
}

void UpdateBosses()
{
    static unsigned int lastRun = 0;
    unsigned int tick = GetTickCount();
    if (tick - lastRun < 100)
        return;
    bool hitch = lastRun != 0 && tick - lastRun > 1000;  // the game was paused: nobody is late
    lastRun = tick;

    for (auto it = s_bosses.begin(); it != s_bosses.end();)
    {
        Boss& b = it->second;
        if (hitch)
            b.seen = tick;
        if (!CNetwork::m_bConnected || tick - b.seen > 7000)
        {
            it = s_bosses.erase(it);  // the server forgot it (or we left)
            continue;
        }
        FlushBoss(b, true);
        CNetworkPed* networkPed = CNetworkPedManager::GetPed(b.ped);
        TendBoss(b, networkPed ? networkPed->m_pPed : nullptr, networkPed && networkPed->m_bSyncing, tick);
        ++it;
    }
    for (auto it = s_soloBosses.begin(); it != s_soloBosses.end();)
    {
        Boss& b = it->second;
        CPed* ped = Ped(it->first);
        if (!ped || (b.dead && ped->m_fHealth <= 0.0f))
        {
            it = s_soloBosses.erase(it);
            continue;
        }
        FlushBoss(b, false);
        TendBoss(b, ped, true, tick);
        ++it;
    }
}

// a boss is alive somewhere on the server
bool BossFight()
{
    for (auto& kv : s_bosses)
        if (!kv.second.dead && kv.second.hp > 0.0f)
            return true;
    for (auto& kv : s_soloBosses)
        if (!kv.second.dead)
            return true;
    return false;
}

// for the whole server: starts when a boss appears, fades in, fades out when it dies or goes away
void UpdateMusic(CPlayerPed* me, unsigned int now)
{
    static unsigned int lastCheck = 0, lastFrame = 0;
    float dt = lastFrame ? (now - lastFrame) / 1000.0f : 0.0f;
    lastFrame = now;
    if (now - lastCheck > 500)
    {
        lastCheck = now;
        if (BossFight())
            s_musicLastNear = now;
    }
    bool want = s_musicLastNear && now - s_musicLastNear < MUSIC_GRACE;
    if (want && !s_music)
    {
        s_music = CSoundFile::Play("misterio_musica.mp3", true);
        s_musicVolume = 0.0f;
    }
    if (!s_music)
        return;
    if (want)
        s_musicVolume = std::min(MUSIC_VOLUME, s_musicVolume + dt * MUSIC_VOLUME / 2.0f);  // 2 s in
    else
        s_musicVolume = std::max(0.0f, s_musicVolume - dt * MUSIC_VOLUME / 4.0f);          // 4 s out
    if (s_musicVolume <= 0.0f && !want)
    {
        CSoundFile::Stop(s_music);
        s_music = 0;
        return;
    }
    CSoundFile::SetVolume(s_music, s_musicVolume);
}

void ResetSession()
{
    // a new game: every handle of the old one is gone with it
    for (Run& r : s_runs)
        r = Run();
    for (int& p : s_pickups)
        p = -1;
    s_cashPickup = -1;
    RemoveBlip(s_baseBlip);  // (a reconnect keeps the same game: no second base icon)
    s_mythPeds.clear();
    s_bosses.clear();
    s_soloBosses.clear();
    s_adopted.clear();
    ClearGuide();
    s_tableSeen = false;
    s_worldApplied = false;
    s_nessieKilledMe = false;
    s_gotParachute = false;
    s_playableSince = 0;
    s_puke = {};
    for (int i = 0; i < M_COUNT; i++)
    {
        s_table[i] = P::IDLE;
        s_lastRequest[i] = 0;
        s_offlineIdleAt[i] = 0;
    }
}

void ApplyWorld()
{
    for (int i = 0; i < PICKUP_COUNT; i++)
    {
        const PickupDef& p = PICKUPS[i];
        if (!ModelExists(p.model))
            continue;
        s_pickups[i] = -1;
        Command<Commands::CREATE_PICKUP_WITH_AMMO>(p.model, p.type, p.ammo, p.x, p.y, p.z, &s_pickups[i]);
    }
    // 68465 'CASH': the money of the lab
    Command<Commands::CREATE_PROTECTION_PICKUP>(1361.944f, 1059.646f, 1894.287f, 10000, 10000, &s_cashPickup);

    for (const ZoneDef& z : ZONES)
        Command<Commands::SET_ZONE_GANG_STRENGTH>(z.zone, z.gang, z.density);
    Command<Commands::CLEAR_SPECIFIC_ZONES_TO_TRIGGER_GANG_WAR>();
    Command<Commands::SET_GANG_WEAPONS>(1, 24, 29, 31);

    // 60639: the Chuckup complex on the radar
    s_baseBlip = AddBlip(BLIP_COORD, BLIP_DISPLAY_BLIP_ONLY, 19, 1404.796f, 1059.088f, 10.8203f);
}

void CreateGenerators()
{
    for (const GeneratorDef& g : GENERATORS)
    {
        if (!ModelExists(g.model))
            continue;
        int handle = -1;
        Command<Commands::CREATE_CAR_GENERATOR_WITH_PLATE>(g.x, g.y, g.z, g.angle, g.model, g.colour1, g.colour2,
            g.forceSpawn, g.alarm, g.doorLock, g.minDelay, g.maxDelay, "_MIB__", &handle);
        if (handle != -1)
            Command<Commands::SWITCH_CAR_GENERATOR>(handle, 101);
    }
}

// 63594 'NESSIE': "if CJ is within 50 of it, CJ dies" - for every player, on his own PC
void LocalNessie(CPlayerPed* me, unsigned int now)
{
    static unsigned int lastCheck = 0;
    if (s_table[M_NESSIE] != P::ACTIVE)
    {
        s_nessieKilledMe = false;
        return;
    }
    if (s_nessieKilledMe || now - lastCheck < 150)
        return;
    lastCheck = now;
    const Trigger& t = TRIGGERS[M_NESSIE];
    CVector pos = me->GetPosition();
    if (!InBox(pos, t.x, t.y, t.z, 600.0f))
        return;
    for (int i = 0; i < CPools::ms_pPedPool->m_nSize; i++)
    {
        CPed* ped = CPools::ms_pPedPool->GetAt(i);
        if (!ped || ped == me || ped->m_nModelIndex != 209 || ped->IsPlayer() || ped->m_nCreatedBy != 2)
            continue;  // (2 = created by a script: the monster, not a pedestrian that shares its model)
        CVector n = ped->GetPosition();
        if (!InBox(n, t.x, t.y, t.z, 600.0f) || !InBox(pos, n.x, n.y, n.z, 50.0f))
            continue;
        s_nessieKilledMe = true;
        Command<Commands::TASK_DEAD>(CPools::GetPedRef(me));
        return;
    }
}

// 71303 'HAZARD': the radiation inside Area 69
void LocalHazard(CPlayerPed* me, unsigned int now)
{
    if (me->m_nPedFlags.bInVehicle || !InBox(me->GetPosition(), 117.1149f, 1728.053f, 17.9771f, 5.0f))
        return;
    if (now - s_lastHazard < 850)  // wait 250 + wait 600
        return;
    s_lastHazard = now;
    Command<Commands::DAMAGE_CHAR>(CPools::GetPedRef(me), 20, 1);
}

// 69522 'KIFFLOM': a parachute for whoever reaches the preacher (the way down is a long one)
void LocalParachute(CPlayerPed* me)
{
    const Trigger& t = TRIGGERS[M_KIFFLOM];
    bool inside = !me->m_nPedFlags.bInVehicle && InBox(me->GetPosition(), t.x, t.y, t.z, t.r);
    if (!inside)
    {
        s_gotParachute = false;
        return;
    }
    if (s_gotParachute)
        return;
    if (!Command<Commands::HAS_MODEL_LOADED>(371))
    {
        Command<Commands::REQUEST_MODEL>(371);
        return;
    }
    s_gotParachute = true;
    Command<Commands::GIVE_WEAPON_TO_CHAR>(CPools::GetPedRef(me), 46, 1);
    Command<Commands::MARK_MODEL_AS_NO_LONGER_NEEDED>(371);
}

// 69175 'PISS'
void LocalPuke(CPlayerPed* me, unsigned int now)
{
    if (s_puke.done || !Reached(now, s_puke.wake))
        return;
    int ref = CPools::GetPedRef(me);
    switch (s_puke.pc)
    {
    case 0:
        if (me->m_nPedFlags.bInVehicle || !InBox(me->GetPosition(), 2511.738f, 1544.9399f, 1999.03f, 1.0f))
        {
            s_puke.wake = now + 250;
            return;
        }
        s_puke.loadStart = now;
        s_puke.pc = 1;
        [[fallthrough]];
    case 1:
    {
        bool food = AnimReady("FOOD"), crack = AnimReady("CRACK");
        if (!food || !crack)
        {
            if (now - s_puke.loadStart > 20000)
                s_puke.done = true;
            return;
        }
        int fx = -1;
        Command<Commands::CREATE_FX_SYSTEM>("PUKE", 2511.738f, 1544.9399f, 1999.03f, 1, &fx);
        if (fx != -1)
            Command<Commands::PLAY_AND_KILL_FX_SYSTEM>(fx);  // (the script created it and never played it)
        Command<Commands::TASK_PLAY_ANIM_NON_INTERRUPTABLE>(ref, "EAT_VOMIT_P", "FOOD", 4.0f, 0, 0, 0, 0, -1);
        s_puke.wake = now + 6000;
        s_puke.pc = 2;
        return;
    }
    case 2:
        Command<Commands::TASK_PLAY_ANIM_NON_INTERRUPTABLE>(ref, "CRCKIDLE4", "CRACK", 4.0f, 0, 0, 0, 0, 5000);
        s_puke.wake = now + 5000;
        s_puke.pc = 3;
        return;
    default:
        Command<Commands::REMOVE_ANIMATION>("FOOD");
        Command<Commands::REMOVE_ANIMATION>("CRACK");
        s_puke.done = true;
        return;
    }
}

bool s_installed = false;
bool s_installChecked = false;
}  // namespace

bool CMisterix::IsInstalled()
{
    if (!s_installChecked)
    {
        // the mod adds two ped models (peds.ide): 265 "piggsy" and 266 "bigfoot"
        s_installChecked = true;
        s_installed = ModelByName("piggsy") == 265 && ModelByName("bigfoot") == 266;
        printf("[Misterix] %s\n",
            s_installed ? "instalado: mitos activos" : "no instalado (modloader\\Misterix Mod): mitos apagados");
    }
    return s_installed;
}

void CMisterix::Process()
{
    CPlayerPed* me = FindPlayerPed(0);
    unsigned int now = Now();

    // a new game session: the game clock starts again, or we just got into a server
    bool authenticated = CNetwork::m_bAuthenticated;
    if ((s_lastTime != 0 && now + 10000 < s_lastTime) || (authenticated && !s_wasAuthenticated))
        ResetSession();
    s_lastTime = now;
    s_wasAuthenticated = authenticated;

    if (!me || !IsInstalled())
        return;

    bool playable = authenticated && me->m_fHealth > 0.0f && !CCutsceneMgr::ms_running;
    if (!playable)
    {
        s_playableSince = 0;
    }
    else if (s_playableSince == 0)
        s_playableSince = now;
    bool settled = playable && now - s_playableSince > 5000;  // a new game / the intro settle first

    if (settled && !s_worldApplied)
    {
        s_worldApplied = true;
        ApplyWorld();
        // on every PC, like the car generators of the game's own script: each game parks them when its
        // player comes close, and the co-op does not park a second one where somebody's car already is
        CreateGenerators();
    }

    UpdateGuide(me, settled, now);
    UpdateBosses();
    UpdateMusic(me, now);

    if (settled)
    {
        LocalNessie(me, now);
        LocalHazard(me, now);
        LocalParachute(me);
        LocalPuke(me, now);
    }

    // offline (not connected to a server): I am my own table
    if (!CNetwork::m_bConnected)
    {
        for (int i = 0; i < M_COUNT; i++)
            if (s_table[i] == P::COOLDOWN && Reached(now, s_offlineIdleAt[i]))
                s_table[i] = P::IDLE;
    }

    // standing on a trigger of a sleeping myth: ask for it
    if (settled && !me->m_nPedFlags.bInVehicle)
    {
        CVector pos = me->GetPosition();
        for (int i = 0; i < M_COUNT; i++)
        {
            const Trigger& t = TRIGGERS[i];
            if (s_table[i] != P::IDLE || s_runs[i].active || !InBox(pos, t.x, t.y, t.z, t.r))
                continue;
            if (!CNetwork::m_bConnected)
            {
                StartMyth(i);
                continue;
            }
            if (s_lastRequest[i] != 0 && now - s_lastRequest[i] < 2500)
                continue;
            s_lastRequest[i] = now;
            SendPacket(P::REQUEST, i);
        }
    }

    for (int i = 0; i < M_COUNT; i++)
    {
        Run& r = s_runs[i];
        if (!r.active)
            continue;
        if (!r.bodyDone && Reached(now, r.wake))
            SCRIPTS[i](r, now);
        Care(i, now);
    }

    static unsigned int lastHunt = 0;
    if (now - lastHunt > 1500)
    {
        lastHunt = now;
        for (Run& r : s_runs)
            if (r.active)
                UpdateHunters(r);
        UpdateAdopted(now);
    }
}

void CMisterix::OnPacket(Packets::Misterix::Misterix* packet)
{
    switch (packet->kind)
    {
    case P::TABLE:
        for (int i = 0; i < M_COUNT; i++)
        {
            // a myth I am running stays mine whatever an older table says
            if (!s_runs[i].active)
                s_table[i] = packet->states[i];
        }
        SetDiscovered(packet->discovered);
        break;
    case P::START:
        if (packet->myth < M_COUNT)
        {
            if (FindPlayerPed(0) && IsInstalled())
                StartMyth(packet->myth);
            else
                SendPacket(P::DONE, packet->myth, 5);  // cannot do it: give it back
        }
        break;
    case P::PED:
        if (packet->ped.valid())
            s_mythPeds.insert(packet->ped.packed());
        break;
    case P::BOSS:
    {
        if (!packet->ped.valid())
            break;
        Boss& b = s_bosses[packet->ped.packed()];
        b.ped = packet->ped;
        b.myth = packet->myth;
        b.maxHp = (float)packet->target;
        b.hp = packet->amount;
        b.seen = GetTickCount();
        if (!(b.hp > 0.0f))
            b.dead = true;
        s_mythPeds.insert(packet->ped.packed());
        break;
    }
    case P::BOSS_GONE:
        if (packet->ped.valid())
            s_bosses.erase(packet->ped.packed());
        break;
    case P::PED_HIT:
    {
        // a player's melee hit on a ped I drive (not a boss: those have their life on the server)
        CNetworkPed* networkPed = packet->ped.valid() ? CNetworkPedManager::GetPed(packet->ped) : nullptr;
        CPed* ped = networkPed ? networkPed->m_pPed : nullptr;
        if (!networkPed || !networkPed->m_bSyncing || !CPoolGuard::IsPedAlive(ped) || ped->m_fHealth <= 0.0f)
            break;
        if (ped->m_nPhysicalFlags.bMeleeProof || !(packet->amount > 0.0f) || BossOf(ped))
            break;
        float damage = std::min(packet->amount, 5000.0f);
        Command<Commands::DAMAGE_CHAR>(CPools::GetPedRef(ped), std::max(1, (int)damage), 0);
        break;
    }
    case P::HIT:
    {
        if (packet->target != CNetworkPlayerManager::m_localPlayerId.value())
            break;
        CPlayerPed* me = FindPlayerPed(0);
        if (!me || me->m_fHealth <= 0.0f || !(packet->amount > 0.0f))
            break;
        int damage = (int)std::min(packet->amount, 1000.0f);
        if (damage < 1)
            damage = 1;
        Command<Commands::DAMAGE_CHAR>(CPools::GetPedRef(me), damage, 1);
        break;
    }
    default:
        break;
    }
}

void CMisterix::OnPedDamagedNetworkPlayer(CEntity* damager, CPed* victim, int weaponType, float damage)
{
    if (!damager || !victim || !(damage > 0.0f) || damager->m_nType != ENTITY_TYPE_PED || !CNetwork::m_bConnected)
        return;
    CPed* ped = (CPed*)damager;
    // bullets and rockets already reach the other PCs (shot sync) and hurt there: only melee is missing
    // (0 fist .. 15 cane; 9 is the chainsaw)
    if (weaponType < 0 || weaponType > 15)
        return;
    // one of the monsters this PC drives (created here, or taken over)
    bool mine = ISync(ped) && (IsMythPed(ped) || InMyRuns(CPools::GetPedRef(ped)));
    if (!mine)
        return;
    CNetworkPlayer* player = CNetworkPlayerManager::GetPlayer(victim);
    if (!player)
        return;
    P p{};
    p.kind = P::HIT;
    p.target = player->m_playerId.value();
    p.amount = damage;
    GetPacketFactory().Send(p);
}

int CMisterix::GuideCount()
{
    return M_COUNT;
}

int CMisterix::DiscoveredCount()
{
    return CountDiscovered();
}

std::string CMisterix::BestiaryLabel(int i)
{
    if (i < 0 || i >= M_COUNT)
        return "";
    bool found = (s_discovered & (1u << i)) != 0;
    return std::string(found ? GUIDES[i].name : "???") + " - " + GUIDES[i].zone;
}

std::string CMisterix::BestiaryState(int i)
{
    if (i < 0 || i >= M_COUNT || !IsInstalled())
        return "";
    switch (s_table[i])
    {
    case P::IDLE:
        return "~g~libre";
    case P::ACTIVE:
        return "~r~despierto";
    default:
        return "descansando";
    }
}

std::string CMisterix::BestiaryHint(int i)
{
    if (i < 0 || i >= M_COUNT)
        return "";
    if (!IsInstalled())
        return "Falta la carpeta modloader\\Misterix Mod";
    if (GUIDES[i].hint)
        return GUIDES[i].hint;
    return "Explora la base Chuckup de Las Venturas...";
}

bool CMisterix::IsBoss(CPed* ped)
{
    Boss* b = BossOf(ped);
    return b && !b->dead;
}

bool CMisterix::OnDamageEvent(CPed* victim, CEntity* damager, int weaponType, float damage)
{
    Boss* b = BossOf(victim);
    if (!b || b->dead)
        return false;
    if (IsMine(damager))
    {
        bool melee = weaponType >= 0 && weaponType <= 15;
        unsigned int tick = GetTickCount();
        // (one swing can report the same hit more than once)
        if (!melee || tick - b->lastMelee >= 150)
        {
            if (melee)
                b->lastMelee = tick;
            b->pending += ShapeDamage(weaponType, damage);
        }
    }
    return true;
}

bool CMisterix::OnDamageComputed(CPed* victim, CEntity* damager, int weaponType, float damage)
{
    Boss* b = BossOf(victim);
    if (!b || b->dead)
        return false;
    if (IsMine(damager))
        b->pending += ShapeDamage(weaponType, damage);
    return true;
}

void CMisterix::BlastDamage(const CVector& pos, float radius, float amount)
{
    auto each = [&](Boss& b, CPed* ped)
    {
        if (ped && !b.dead && (ped->GetPosition() - pos).Magnitude() <= radius)
            b.pending += amount;
    };
    for (auto& kv : s_bosses)
    {
        CNetworkPed* networkPed = CNetworkPedManager::GetPed(kv.second.ped);
        each(kv.second, networkPed ? networkPed->m_pPed : nullptr);
    }
    for (auto& kv : s_soloBosses)
        each(kv.second, Ped(kv.first));
}

bool CMisterix::OnGenkidama(CPed* ped, bool mine)
{
    Boss* b = BossOf(ped);
    if (!b)
        return false;
    if (mine && !b->dead)
        b->pendingGenkidama = true;
    return true;
}

// the shared life of the closest boss, for everybody: its name and a bar at the top of the screen
void CMisterix::Draw()
{
    CPlayerPed* me = FindPlayerPed(0);
    if (!me || !FrontEndMenuManager.m_bPrefsShowHud || (s_bosses.empty() && s_soloBosses.empty()))
        return;
    const Boss* best = nullptr;
    float bestD = 150.0f;
    CVector pos = me->GetPosition();
    auto each = [&](const Boss& b, CPed* ped)
    {
        if (!ped || b.dead || !(b.maxHp > 0.0f))
            return;
        float d = (ped->GetPosition() - pos).Magnitude();
        if (d < bestD)
        {
            bestD = d;
            best = &b;
        }
    };
    for (auto& kv : s_bosses)
    {
        CNetworkPed* networkPed = CNetworkPedManager::GetPed(kv.second.ped);
        each(kv.second, networkPed ? networkPed->m_pPed : nullptr);
    }
    for (auto& kv : s_soloBosses)
        each(kv.second, Ped(kv.first));
    if (!best)
        return;

    float w = 240.0f, h = 9.0f;
    float x = (CUtil::SCREEN_BASE_WIDTH - w) * 0.5f, y = 34.0f;
    float fill = std::min(1.0f, std::max(0.0f, best->hp / best->maxHp));
    CSprite2d::DrawRect(CRect(CUtil::HUD_X(x - 3.0f), CUtil::HUD_Y(y - 3.0f), CUtil::HUD_X(x + w + 3.0f), CUtil::HUD_Y(y + h + 3.0f)),
        CRGBA(0, 0, 0, 200));
    CSprite2d::DrawRect(CRect(CUtil::HUD_X(x), CUtil::HUD_Y(y), CUtil::HUD_X(x + w), CUtil::HUD_Y(y + h)), CRGBA(74, 12, 14, 255));
    CSprite2d::DrawRect(CRect(CUtil::HUD_X(x), CUtil::HUD_Y(y), CUtil::HUD_X(x + w * fill), CUtil::HUD_Y(y + h)),
        CRGBA(180, 25, 29, 255));
    char text[96];
    const char* name = (best->myth >= 0 && best->myth < M_COUNT) ? GUIDES[best->myth].name : "MISTERIO";
    sprintf_s(text, "%s", name);
    CFont::SetBackground(false, false);
    CFont::SetProportional(true);
    CFont::SetJustify(false);
    CFont::SetOrientation(eFontAlignment::ALIGN_CENTER);
    CFont::SetCentreSize(SCREEN_WIDTH);
    CFont::SetFontStyle(2);
    CFont::SetEdge(1);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetScale(CUtil::HUD_X(0.3f), CUtil::HUD_Y(0.7f));
    CFont::SetColor(CRGBA(225, 225, 225, 255));
    CFont::PrintString(CUtil::HUD_X(CUtil::SCREEN_BASE_WIDTH * 0.5f), CUtil::HUD_Y(y - 17.0f), text);
}

void CMisterix::RelayMeleeHit(CNetworkPed* networkPed, int weapon, float damage)
{
    if (!networkPed || !CNetwork::m_bConnected)
        return;
    static unsigned int lastSent = 0;
    unsigned int now = GetTickCount();
    if (now - lastSent < 120)
        return;  // (one swing can report the same hit more than once)
    lastSent = now;
    P p{};
    p.kind = P::PED_HIT;
    p.ped = networkPed->m_pedId;
    p.value = (uint16_t)weapon;
    p.amount = damage;
    GetPacketFactory().Send(p);
}
