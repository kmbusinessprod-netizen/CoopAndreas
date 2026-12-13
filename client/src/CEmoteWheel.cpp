#include "stdafx.h"
#include "CEmoteWheel.h"
#include "UI/CModMenu.h"
#include "CKamehameha.h"
#include "CGenkidama.h"
#include "CFlight.h"
#include "FxManager_c.h"

bool CEmoteWheel::ms_bOpen = false;
int CEmoteWheel::ms_nMode = 0;
CPed* CEmoteWheel::ms_pTarget = nullptr;
int CEmoteWheel::ms_nSelected = -1;
int CEmoteWheel::ms_nPlaying = 0;
unsigned int CEmoteWheel::ms_nStartedAt = 0;
float CEmoteWheel::ms_fMouseX = 0.0f;
float CEmoteWheel::ms_fMouseY = 0.0f;

enum Prop
{
    NONE,
    CIGGY,   // 1485 CJ_CIGGY + smoke
    BOTTLE,  // 1484 CJ_BEAR_BOTTLE
    PISS     // stream effect
};
struct Emote
{
    const char* label;
    const char* block;  // IFP
    const char* anim;
    bool loop;
    Prop prop = NONE;
};
static const Emote s_emotes[] = {
    {"G-Funk", "GFUNK", "*", true},
    {"Running Man", "RUNNINGMAN", "*", true},
    {"Wop", "WOP", "*", true},
    {"Disco", "DANCING", "dnce_M_d", true},
    {"Sensual", "STRIP", "STR_Loop_A", true},
    {"Rapear", "RAPPING", "RAP_B_Loop", true},
    {"Fumar", "SMOKING", "M_smk_drag", true, CIGGY},
    {"Beber", "BAR", "dnk_stndM_loop", true, BOTTLE},
    {"Mear", "PAULNMAC", "Piss_loop", true, PISS},
    {"Saludar", "ON_LOOKERS", "wave_loop", true},
    {"Reir", "RAPPING", "Laugh_01", true},
    {"Brazos cruzados", "COP_AMBIENT", "Coplook_loop", true},
    {"Sentarse", "BEACH", "ParkSit_M_loop", true},
    {"Grosero", "PED", "fucku", false},
};
static constexpr int COUNT = sizeof(s_emotes) / sizeof(s_emotes[0]);

static bool LoadBlock(const char* block)
{
    if (strcmp(block, "PED") == 0)
        return true;
    if (Command<Commands::HAS_ANIMATION_LOADED>(block))
        return true;
    Command<Commands::REQUEST_ANIMATION>(block);
    return false;
}

// props of the emote currently played by each ped
struct PropState
{
    CPed* ped;
    int object;
    FxSystem_c* fx;
    Prop prop;
    RwMatrix* parent;  // follows the ped (the fx reads it every frame)
};

static void ToRw(const CMatrix& m, RwMatrix* out)
{
    out->right = {m.right.x, m.right.y, m.right.z};
    out->up = {m.up.x, m.up.y, m.up.z};
    out->at = {m.at.x, m.at.y, m.at.z};
    out->pos = {m.pos.x, m.pos.y, m.pos.z};
    out->flags = 0;
}
static std::vector<PropState> s_props;

static void RemoveProp(CPed* ped)
{
    for (auto it = s_props.begin(); it != s_props.end(); ++it)
    {
        if (it->ped != ped)
            continue;
        if (it->fx)
            it->fx->Kill();
        delete it->parent;
        if (it->object >= 0 && CPools::GetObject(it->object))
        {
            if (CPoolGuard::IsPedAlive(ped) && ped->GetHoldingTask())
                ped->DropEntityThatThisPedIsHolding(1);
            Command<Commands::DELETE_OBJECT>(it->object);
        }
        s_props.erase(it);
        return;
    }
}

static void AddProp(CPed* ped, Prop prop)
{
    RemoveProp(ped);
    if (prop == NONE)
        return;
    PropState st{ped, -1, nullptr, prop, new RwMatrix{}};
    int model = prop == CIGGY ? 1485 : prop == BOTTLE ? 1484 : 0;
    if (model)
    {
        if (CStreaming::ms_aInfoForModel[model].m_nLoadState != LOADSTATE_LOADED)
        {
            CStreaming::RequestModel(model, GAME_REQUIRED);
            CStreaming::LoadAllRequestedModels(false);
        }
        CVector p = ped->GetPosition();
        Command<Commands::CREATE_OBJECT>(model, p.x, p.y, p.z + 1.0f, &st.object);
        if (st.object >= 0)
        {
            Command<Commands::SET_OBJECT_COLLISION>(st.object, false);
            // in the right hand, no animation of its own (the emote animation moves the hand)
            Command<Commands::TASK_PICK_UP_OBJECT>(CPools::GetPedRef(ped), st.object, 0.0f, 0.0f, 0.0f, 6, 16, "NULL", "NULL", -1);
        }
    }
    s_props.push_back(st);
}

// particles follow the ped every frame: smoke at the cigarette, the stream forward from the hips
static void UpdateProps()
{
    for (auto it = s_props.begin(); it != s_props.end();)
    {
        if (!CPoolGuard::IsPedAlive(it->ped))
        {
            if (it->fx)
                it->fx->Kill();
            delete it->parent;
            it = s_props.erase(it);
            continue;
        }
        const char* fxName = nullptr;
        RwV3d offset{0.0f, 0.0f, 0.0f};
        if (it->prop == CIGGY)
        {
            CObject* o = CPools::GetObject(it->object);
            CMatrix m = *it->ped->GetMatrix();
            if (o)
                m.pos = o->GetPosition();
            ToRw(m, it->parent);
            offset = {0.0f, 0.0f, 0.04f};
            fxName = "cigarette_smoke";
        }
        else if (it->prop == PISS)
        {
            ToRw(*it->ped->GetMatrix(), it->parent);  // the effect shoots along its +Y = the ped's forward
            offset = {0.05f, 0.22f, -0.12f};
            fxName = "petrolcan";
        }
        if (fxName && !it->fx)
        {
            it->fx = g_fxMan.CreateFxSystem((char*)fxName, &offset, it->parent, true);
            if (it->fx)
                it->fx->Play();
        }
        ++it;
    }
}

// club dances (GFUNK/RUNNINGMAN/WOP): their "dance_loop" is the same in the three files; the style is in
// the 16 moves Dance_B1..B16, so those play one after another
struct DanceSeq
{
    CPed* ped;
    const char* block;
    int move;
};
static std::vector<DanceSeq> s_dances;
static char s_moveName[16];

static void PlayMove(DanceSeq& d)
{
    sprintf_s(s_moveName, "Dance_B%d", d.move + 1);
    Command<Commands::TASK_PLAY_ANIM>(CPools::GetPedRef(d.ped), s_moveName, d.block, 4.0f, 0, 0, 0, 0, -1);
}

static void StopDance(CPed* ped)
{
    for (auto it = s_dances.begin(); it != s_dances.end(); ++it)
        if (it->ped == ped)
        {
            s_dances.erase(it);
            return;
        }
}

static void UpdateDances()
{
    for (auto it = s_dances.begin(); it != s_dances.end();)
    {
        if (!CPoolGuard::IsPedAlive(it->ped))
        {
            it = s_dances.erase(it);
            continue;
        }
        sprintf_s(s_moveName, "Dance_B%d", it->move + 1);
        if (!Command<Commands::IS_CHAR_PLAYING_ANIM>(CPools::GetPedRef(it->ped), s_moveName))
        {
            it->move = (it->move + 1) % 16;
            PlayMove(*it);
        }
        ++it;
    }
}

static void PlayOn(CPed* ped, int index)
{
    if (!ped || index < 0 || index >= COUNT)
        return;
    const Emote& e = s_emotes[index];
    StopDance(ped);
    AddProp(ped, e.prop);
    if (e.anim[0] == '*')
    {
        s_dances.push_back({ped, e.block, 0});
        PlayMove(s_dances.back());
        return;
    }
    Command<Commands::TASK_PLAY_ANIM>(CPools::GetPedRef(ped), e.anim, e.block, 4.0f, e.loop, 0, 0, !e.loop, -1);
}

static void StopOn(CPed* ped)
{
    StopDance(ped);
    RemoveProp(ped);
    if (ped && CPoolGuard::IsPedAlive(ped))
        Command<Commands::CLEAR_CHAR_TASKS>(CPools::GetPedRef(ped));
}

static void Send(int playing)
{
    Packets::Skin::PlayerPower p{};
    p.power = 1;
    p.phase = (uint8_t)playing;
    GetPacketFactory().Send(p);
}

// remote emotes waiting for their animation block
struct PendingRemote
{
    CPed* ped;
    int index;
    unsigned int since;
};
static std::vector<PendingRemote> s_pendingRemote;
static int s_pendingLocal = -1;
static unsigned int s_pendingLocalSince = 0;

// ------------------------------------------------------------------------------------------ interactions
//
// Two-person animations of the game. The one who starts it walks up to the target (placed `distance` in
// front of it, facing it); the target turns to him (or its back to him, for the slap on the bottom).

struct Interaction
{
    const char* label;
    const char* myBlock;
    const char* myAnim;
    const char* targetBlock;
    const char* targetAnim;
    float distance;
    bool targetBackToMe;
    unsigned int targetDelay;  // ms: the target reacts when the hit lands
    bool annoys;               // a ped of the city may answer it (run away or fight)
};
static const Interaction s_interactions[] = {
    {"Darse la mano", "GANGS", "hndshkfa", "GANGS", "hndshkfa", 1.0f, false, 0, false},
    {"Saludo de pandilla", "GANGS", "hndshkca", "GANGS", "hndshkcb", 1.0f, false, 0, false},
    {"Abrazo", "SWEET", "plyr_hndshldr_01", "SWEET", "sweet_hndshldr_01", 1.0f, false, 0, false},
    {"Besar", "KISSING", "Playa_Kiss_02", "KISSING", "Grlfrd_Kiss_02", 0.9f, false, 0, false},
    {"Regalo", "KISSING", "gift_give", "KISSING", "gift_get", 1.0f, false, 0, false},
    {"Hacer un trato", "DEALER", "DRUGS_BUY", "DEALER", "DEALER_DEAL", 1.0f, false, 0, false},
    {"Cachetada", "MISC", "bitchslap", "PED", "HIT_L", 0.8f, false, 350, true},
    {"Nalgada", "SWEET", "sweet_ass_slap", "SWEET", "ho_ass_slapped", 0.7f, true, 0, true},
};
static constexpr int INTERACT_COUNT = sizeof(s_interactions) / sizeof(s_interactions[0]);
static const float INTERACT_RANGE = 2.5f;

// an animation waiting for its block / its moment
struct PendingAnim
{
    CPed* ped;
    const char* block;
    const char* anim;
    unsigned int startAt;
    unsigned int since;
};
static std::vector<PendingAnim> s_pendingAnims;

// a ped of the city that was slapped: it answers once the animation is over
struct PendingReaction
{
    CPed* ped;
    CPed* by;
    unsigned int at;
};
static std::vector<PendingReaction> s_reactions;
static unsigned int s_lastInteract = 0;

static void Turn(CPed* ped, float heading)
{
    if (!CPoolGuard::IsPedAlive(ped))
        return;
    ped->m_fCurrentRotation = ped->m_fAimingRotation = heading;
    ped->SetHeading(heading);
}

static void QueueAnim(CPed* ped, const char* block, const char* anim, unsigned int delay)
{
    if (!CPoolGuard::IsPedAlive(ped))
        return;
    for (auto it = s_pendingAnims.begin(); it != s_pendingAnims.end();)
        it = it->ped == ped ? s_pendingAnims.erase(it) : it + 1;
    s_pendingAnims.push_back({ped, block, anim, GetTickCount() + delay, GetTickCount()});
}

static void UpdatePendingAnims()
{
    unsigned int now = GetTickCount();
    for (auto it = s_pendingAnims.begin(); it != s_pendingAnims.end();)
    {
        if (!CPoolGuard::IsPedAlive(it->ped) || it->ped->m_nPedFlags.bInVehicle || now - it->since > 4000)
        {
            it = s_pendingAnims.erase(it);
            continue;
        }
        if (LoadBlock(it->block) && (int)(now - it->startAt) >= 0)
        {
            Command<Commands::TASK_PLAY_ANIM_NON_INTERRUPTABLE>(CPools::GetPedRef(it->ped), it->anim, it->block, 4.0f, 0, 0, 0, 0, -1);
            it = s_pendingAnims.erase(it);
            continue;
        }
        ++it;
    }
}

// the ped of the city is mine to drive: not synced, or synced by this PC
static bool PedIsMine(CPed* ped)
{
    if (ped->IsPlayer() || CNetworkPlayerManager::GetPlayer(ped))
        return false;
    CNetworkPed* networkPed = CNetworkPedManager::GetPed(ped);
    return !networkPed || networkPed->m_bSyncing;
}

static void UpdateReactions()
{
    unsigned int now = GetTickCount();
    for (auto it = s_reactions.begin(); it != s_reactions.end();)
    {
        if (!CPoolGuard::IsPedAlive(it->ped) || !CPoolGuard::IsPedAlive(it->by))
        {
            it = s_reactions.erase(it);
            continue;
        }
        if ((int)(now - it->at) < 0)
        {
            ++it;
            continue;
        }
        if (PedIsMine(it->ped) && !it->ped->m_nPedFlags.bInVehicle)
        {
            int ref = CPools::GetPedRef(it->ped), by = CPools::GetPedRef(it->by);
            if (rand() % 2)
                Command<Commands::TASK_KILL_CHAR_ON_FOOT>(ref, by);  // that was one too many
            else
                Command<Commands::TASK_SMART_FLEE_CHAR>(ref, by, 60.0f, 8000);
        }
        it = s_reactions.erase(it);
    }
}

// what every PC does for one interaction: `me` stands already in front of `target`
static void PlayInteraction(int index, CPed* me, CPed* target, float myHeading)
{
    if (index < 0 || index >= INTERACT_COUNT)
        return;
    const Interaction& in = s_interactions[index];
    if (CPoolGuard::IsPedAlive(me))
    {
        Turn(me, myHeading);
        QueueAnim(me, in.myBlock, in.myAnim, 0);
    }
    if (CPoolGuard::IsPedAlive(target) && !target->m_nPedFlags.bInVehicle)
    {
        float h = in.targetBackToMe ? myHeading : myHeading + 3.14159265f;
        if (h > 3.14159265f)
            h -= 6.2831853f;
        Turn(target, h);
        QueueAnim(target, in.targetBlock, in.targetAnim, in.targetDelay);
        if (in.annoys && !target->IsPlayer() && !CNetworkPlayerManager::GetPlayer(target))
            s_reactions.push_back({target, me, GetTickCount() + in.targetDelay + 1500});
    }
}

// the closest ped on foot within reach
static CPed* FindTarget(CPlayerPed* me)
{
    CPed* best = nullptr;
    float bestD = INTERACT_RANGE;
    CVector pos = me->GetPosition();
    for (int i = 0; i < CPools::ms_pPedPool->m_nSize; i++)
    {
        CPed* ped = CPools::ms_pPedPool->GetAt(i);
        if (!ped || ped == me || ped->m_fHealth <= 0.0f || ped->m_nPedFlags.bInVehicle || !ped->m_pRwObject)
            continue;
        float d = (ped->GetPosition() - pos).Magnitude();
        if (d < bestD)
        {
            bestD = d;
            best = ped;
        }
    }
    return best;
}

static std::string TargetName(CPed* ped)
{
    if (CNetworkPlayer* player = CNetworkPlayerManager::GetPlayer(ped))
        return player->GetName();
    return "Peaton";
}

static void StartInteraction(CPlayerPed* me, CPed* target, int index)
{
    if (!CPoolGuard::IsPedAlive(target) || target->m_nPedFlags.bInVehicle || index < 0 || index >= INTERACT_COUNT)
        return;
    CVector t = target->GetPosition(), p = me->GetPosition();
    if ((t - p).Magnitude() > INTERACT_RANGE + 1.5f)
        return;  // it walked away while the wheel was open
    const Interaction& in = s_interactions[index];

    // stand `distance` in front of it, on my side of it, facing it
    CVector dir = p - t;
    dir.z = 0.0f;
    if (dir.Magnitude() < 0.1f)
        dir = CVector(-sinf(target->m_fCurrentRotation), cosf(target->m_fCurrentRotation), 0.0f);
    dir.Normalise();
    if (in.targetBackToMe)
    {
        // behind it: the slap on the bottom needs its back
        dir = CVector(sinf(target->m_fCurrentRotation), -cosf(target->m_fCurrentRotation), 0.0f);
    }
    CVector place(t.x + dir.x * in.distance, t.y + dir.y * in.distance, p.z);
    CVector look = t - place;
    float heading = atan2f(-look.x, look.y);
    me->SetPosn(place);
    me->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
    PlayInteraction(index, me, target, heading);
    s_lastInteract = GetTickCount();

    if (!CNetwork::m_bConnected)
        return;
    Packets::Skin::PlayerInteract packet{};
    packet.interaction = (uint8_t)index;
    packet.x = place.x;
    packet.y = place.y;
    packet.z = place.z;
    packet.heading = heading;
    if (CNetworkPlayer* player = CNetworkPlayerManager::GetPlayer(target))
    {
        packet.targetKind = 0;
        packet.targetPlayer = player->m_playerId;
    }
    else if (CNetworkPed* networkPed = CNetworkPedManager::GetPed(target))
    {
        packet.targetKind = 1;
        packet.targetPed = networkPed->m_pedId;
    }
    else
        packet.targetKind = 2;
    GetPacketFactory().Send(packet);
}

void CEmoteWheel::OnInteractPacket(Packets::Skin::PlayerInteract* packet)
{
    CNetworkPlayer* sender = CNetworkPlayerManager::GetPlayer(packet->senderPlayerid);
    if (!sender || !sender->m_pPed || packet->interaction >= INTERACT_COUNT)
        return;
    CPed* target = nullptr;
    if (packet->targetKind == 0)
    {
        if (packet->targetPlayer == CNetworkPlayerManager::m_localPlayerId)
        {
            // it is me: only if I am free to (on foot, alive, not in the middle of a power)
            CPlayerPed* me = FindPlayerPed(0);
            if (me && me->m_fHealth > 0.0f && !me->m_nPedFlags.bInVehicle && !CKamehameha::IsLocalActive() &&
                !CGenkidama::IsLocalActive() && !CFlight::IsFlying())
            {
                if (ms_nPlaying)
                {
                    StopOn(me);
                    ms_nPlaying = 0;
                    Send(0);
                }
                target = me;
            }
        }
        else if (CNetworkPlayer* player = CNetworkPlayerManager::GetPlayer(packet->targetPlayer))
            target = player->m_pPed;
    }
    else if (packet->targetKind == 1)
    {
        if (CNetworkPed* networkPed = CNetworkPedManager::GetPed(packet->targetPed))
            target = networkPed->m_pPed;
    }
    PlayInteraction(packet->interaction, sender->m_pPed, target, packet->heading);
}

void CEmoteWheel::Process()
{
    CPlayerPed* me = FindPlayerPed(0);
    if (!me)
        return;

    bool bKey = CPad::NewKeyState.standardKeys['B'] != 0 || CPad::NewKeyState.standardKeys['b'] != 0;
    bool jKey = CPad::NewKeyState.standardKeys['J'] != 0 || CPad::NewKeyState.standardKeys['j'] != 0;
    static bool jWas = false;
    bool jPressed = jKey && !jWas;
    jWas = jKey;
    bool canUse = !me->m_nPedFlags.bInVehicle && me->m_fHealth > 0.0f && !CChat::m_bInputActive &&
                  !FrontEndMenuManager.m_bMenuActive && !CModMenu::IsOpen() && !CKamehameha::IsLocalActive() &&
                  !CGenkidama::IsLocalActive();
    bool held = ms_nMode == 1 ? jKey : bKey;

    if (!ms_bOpen && bKey && canUse)
    {
        ms_bOpen = true;
        ms_nMode = 0;
        ms_nSelected = -1;
        ms_fMouseX = ms_fMouseY = 0.0f;
    }
    else if (!ms_bOpen && jPressed && canUse && !CFlight::IsFlying())
    {
        ms_pTarget = FindTarget(me);
        if (!ms_pTarget)
            CHud::SetHelpMessage("No hay nadie cerca para interactuar", true, false, false);
        else if (GetTickCount() - s_lastInteract < 1500)
            ms_pTarget = nullptr;
        else
        {
            ms_bOpen = true;
            ms_nMode = 1;
            ms_nSelected = -1;
            ms_fMouseX = ms_fMouseY = 0.0f;
        }
    }
    else if (ms_bOpen && (!held || !canUse))
    {
        ms_bOpen = false;
        if (canUse && ms_nSelected >= 0)
        {
            if (ms_nMode == 0)
            {
                s_pendingLocal = ms_nSelected;
                s_pendingLocalSince = GetTickCount();
            }
            else
            {
                if (ms_nPlaying)
                {
                    StopOn(me);
                    ms_nPlaying = 0;
                    Send(0);
                }
                StartInteraction(me, ms_pTarget, ms_nSelected);
            }
        }
        ms_pTarget = nullptr;
    }
    if (ms_bOpen && ms_nMode == 1 && (!CPoolGuard::IsPedAlive(ms_pTarget) || ms_pTarget->m_nPedFlags.bInVehicle))
    {
        ms_bOpen = false;  // the target is gone
        ms_pTarget = nullptr;
    }
    int count = ms_nMode == 1 ? INTERACT_COUNT : COUNT;

    if (ms_bOpen)
    {
        // pick by the direction of the accumulated mouse movement (no click needed)
        float len = sqrtf(ms_fMouseX * ms_fMouseX + ms_fMouseY * ms_fMouseY);
        if (len > 25.0f)
        {
            float angle = atan2f(ms_fMouseX, ms_fMouseY);  // 0 = up (mouse y grows upwards), clockwise
            if (angle < 0)
                angle += 6.2831853f;
            ms_nSelected = (int)((angle + 3.14159265f / count) / (6.2831853f / count)) % count;
            if (len > 120.0f)  // keep the "stick" inside a ring
            {
                ms_fMouseX *= 120.0f / len;
                ms_fMouseY *= 120.0f / len;
            }
        }
    }

    // start the chosen emote once its animations are in memory
    if (s_pendingLocal >= 0)
    {
        if (LoadBlock(s_emotes[s_pendingLocal].block))
        {
            PlayOn(me, s_pendingLocal);
            ms_nPlaying = s_pendingLocal + 1;
            ms_nStartedAt = GetTickCount();
            Send(ms_nPlaying);
            s_pendingLocal = -1;
        }
        else if (GetTickCount() - s_pendingLocalSince > 5000)
            s_pendingLocal = -1;
    }

    // moving, jumping, aiming or getting hurt cancels it
    if (ms_nPlaying)
    {
        CPad* pad = CPad::GetPad(0);
        bool moving = pad && (abs(pad->NewState.LeftStickX) > 20 || abs(pad->NewState.LeftStickY) > 20 ||
                                 pad->NewState.ButtonSquare || pad->NewState.RightShoulder1 || pad->NewState.ButtonCircle ||
                                 pad->NewState.ButtonCross || pad->NewState.ButtonTriangle);
        if (GetTickCount() - ms_nStartedAt > 300 && (moving || me->m_nPedFlags.bInVehicle || me->m_fHealth <= 0.0f))
        {
            StopOn(me);
            ms_nPlaying = 0;
            Send(0);
        }
    }

    UpdateProps();
    UpdateDances();
    UpdatePendingAnims();
    UpdateReactions();

    for (auto it = s_pendingRemote.begin(); it != s_pendingRemote.end();)
    {
        if (!CPoolGuard::IsPedAlive(it->ped) || GetTickCount() - it->since > 5000)
        {
            it = s_pendingRemote.erase(it);
            continue;
        }
        if (LoadBlock(s_emotes[it->index].block))
        {
            PlayOn(it->ped, it->index);
            it = s_pendingRemote.erase(it);
            continue;
        }
        ++it;
    }
}

void CEmoteWheel::OnPacket(Packets::Skin::PlayerPower* packet)
{
    CNetworkPlayer* player = CNetworkPlayerManager::GetPlayer(packet->senderPlayerid);
    if (!player || !player->m_pPed)
        return;
    for (auto it = s_pendingRemote.begin(); it != s_pendingRemote.end();)
        it = it->ped == player->m_pPed ? s_pendingRemote.erase(it) : it + 1;
    if (packet->phase == 0 || packet->phase > COUNT)
    {
        StopOn(player->m_pPed);
        return;
    }
    s_pendingRemote.push_back({player->m_pPed, packet->phase - 1, GetTickCount()});
}

// ---- drawing: a ring of dark segments in the middle of the screen, San Andreas colours/font
void CEmoteWheel::Draw()
{
    if (!ms_bOpen || !FrontEndMenuManager.m_bPrefsShowHud)
        return;

    const int COUNT = ms_nMode == 1 ? INTERACT_COUNT : ::COUNT;
    auto label = [](int i) { return ms_nMode == 1 ? s_interactions[i].label : s_emotes[i].label; };
    float cx = SCREEN_WIDTH * 0.5f, cy = SCREEN_HEIGHT * 0.5f;
    float rOut = CUtil::HUD_Y(150.0f), rIn = CUtil::HUD_Y(55.0f);
    const float step = 6.2831853f / COUNT;
    const int sub = 6;

    for (int i = 0; i < COUNT; i++)
    {
        float a0 = i * step - step * 0.5f + 0.012f, a1 = a0 + step - 0.024f;
        bool sel = i == ms_nSelected;
        CRGBA col = sel ? CRGBA(54, 104, 44, 230) : CRGBA(0, 0, 0, 170);
        float ro = sel ? rOut + CUtil::HUD_Y(8.0f) : rOut;
        for (int k = 0; k < sub; k++)
        {
            float b0 = a0 + (a1 - a0) * k / sub, b1 = a0 + (a1 - a0) * (k + 1) / sub;
            // angle 0 = up, clockwise
            float x1 = cx + sinf(b0) * rIn, y1 = cy - cosf(b0) * rIn;
            float x2 = cx + sinf(b1) * rIn, y2 = cy - cosf(b1) * rIn;
            float x3 = cx + sinf(b0) * ro, y3 = cy - cosf(b0) * ro;
            float x4 = cx + sinf(b1) * ro, y4 = cy - cosf(b1) * ro;
            CSprite2d::Draw2DPolygon(x1, y1, x2, y2, x3, y3, x4, y4, col);
        }
    }

    CFont::SetBackground(false, false);
    CFont::SetProportional(true);
    CFont::SetJustify(false);
    CFont::SetOrientation(eFontAlignment::ALIGN_CENTER);
    CFont::SetCentreSize(SCREEN_WIDTH);
    CFont::SetFontStyle(1);
    CFont::SetDropShadowPosition(1);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetEdge(0);
    for (int i = 0; i < COUNT; i++)
    {
        float a = i * step, r = (rIn + rOut) * 0.5f;
        bool sel = i == ms_nSelected;
        CFont::SetScale(CUtil::HUD_X(sel ? 0.36f : 0.3f), CUtil::HUD_Y(sel ? 0.8f : 0.68f));
        CFont::SetColor(sel ? CRGBA(255, 255, 255, 255) : CRGBA(200, 200, 200, 255));
        CFont::PrintString(cx + sinf(a) * r, cy - cosf(a) * r - CUtil::HUD_Y(6.0f), label(i));
    }

    // centre: title and pointer
    CFont::SetFontStyle(2);
    CFont::SetScale(CUtil::HUD_X(0.32f), CUtil::HUD_Y(0.75f));
    CFont::SetColor(CRGBA(255, 255, 255, 255));
    std::string title = ms_nMode == 1 ? TargetName(ms_pTarget) : "EMOTES";
    CFont::PrintString(cx, cy - CUtil::HUD_Y(9.0f), ms_nSelected >= 0 ? label(ms_nSelected) : title.c_str());
    float px = cx + ms_fMouseX / 120.0f * rIn * 0.8f, py = cy - ms_fMouseY / 120.0f * rIn * 0.8f;
    float d = CUtil::HUD_Y(3.0f);
    CSprite2d::DrawRect(CRect(px - d, py - d, px + d, py + d), CRGBA(255, 220, 90, 255));
}
