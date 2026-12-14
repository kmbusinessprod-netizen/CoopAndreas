#pragma once

#include "config.h"
#include "network/packet.h"
#include "network/packet_types.h"
#include "network/serializable_types.h"
#include "serialize.h"

// [private build] Misterix Mod (myths of San Andreas) shared between the players.
//
// Every myth (Piggsy, Bigfoot, the UFO...) exists once for the whole server. The server keeps the table:
//   IDLE      nobody woke it up yet
//   ACTIVE    one player (the owner) woke it up: his game creates the monster and runs its script; the
//             monster reaches everybody else through the normal ped/vehicle sync
//   COOLDOWN  it is over, it can be woken up again in a while
//
//   REQUEST  player -> server             "I am standing on the trigger of myth N"
//   START    server -> that player        "it is yours: create it"
//   TABLE    server -> everyone           the state of every myth (on every change and every few seconds)
//                                         and `discovered`: which ones the group has found (bit per myth),
//                                         one progress for the whole server, kept in misterix.txt
//   DONE     owner  -> server             "myth N is over" (value = seconds until it can happen again)
//   HIT      owner  -> server -> everyone a monster of the owner hit player `target` in melee (the ped sync
//                                         does not carry melee): `amount` of damage for that player
//   PED      owner  -> server -> everyone `ped` is a monster of myth N. The server may then hand it to the
//                                         closest player (like a random ped) when its syncer dies or goes far,
//                                         and whoever syncs it keeps it hunting. `amount` > 0: it is a boss
//                                         with that much shared life (the server scales it with the players)
//   PED_HIT  player -> server             my player dealt `amount` of damage to `ped`.
//                                         A boss: the server takes it from the shared life (`value` 0xFFFF =
//                                         a genkidama: a share of the whole life) and tells everybody (BOSS).
//                                         Any other ped: relayed to everyone, its syncer applies it (melee
//                                         is not synced otherwise)
//   BOSS     server -> everyone           the shared life of boss `ped`: `amount` left of `target` (0 = dead:
//                                         whoever syncs it kills it). Sent on every change and every 2 s:
//                                         a boss is the same for all - nobody's game decides its life, no
//                                         weapon proof applies, the music plays for the whole server
//   BOSS_GONE server -> everyone          boss `ped` is over (dead a while ago, or removed)
namespace Packets::Misterix
{
class Misterix : public Packet
{
    DEFINE_PACKET_TYPE(Misterix, ePacketType::MISTERIX, ePacketChannel::SYSTEM);

public:
    static constexpr int MAX_MYTHS = 24;
    static constexpr int MYTH_COUNT = 18;
    static constexpr uint16_t GENKIDAMA = 0xFFFF;  // PED_HIT value: a genkidama hit the boss
    static constexpr uint16_t DIED = 0xFFFE;       // PED_HIT value: its ped died on the PC that drives it
    // the order of the client's myths; the names are what misterix.txt stores
    static constexpr const char* NAMES[MYTH_COUNT] = {"PIG", "BIGF", "NESSIE", "GHOST", "LEATHER", "JASON",
        "YETI", "ALIEN", "NEMESIS", "COWBOY", "DEAMON", "LIZARD", "CHUCKUP", "KIFFLOM", "EPSILON", "WORK",
        "SAMARA", "GLOOP"};

    enum eKind : uint8_t
    {
        REQUEST = 0,
        START = 1,
        TABLE = 2,
        DONE = 3,
        HIT = 4,
        PED = 5,
        PED_HIT = 6,
        BOSS = 7,
        BOSS_GONE = 8,
    };

    enum eState : uint8_t
    {
        IDLE = 0,
        ACTIVE = 1,
        COOLDOWN = 2,
    };

    SenderPlayerId senderPlayerid{};
    uint8_t kind = REQUEST;
    uint8_t myth = 0;
    uint16_t value = 0;
    uint32_t target = 0;  // HIT: playerid_t::value() of the player that was hit; BOSS: the whole life
    float amount = 0.0f;  // HIT, PED_HIT: damage; PED: a boss's life; BOSS: life left
    uint8_t states[MAX_MYTHS] = {};  // TABLE
    uint32_t discovered = 0;         // TABLE: bit N = myth N found by the group
    pedid_t ped{};                   // PED

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint8(stream, kind);
        serialize_uint8(stream, myth);
        serialize_uint16(stream, value);
        serialize_uint32(stream, target);
        serialize_float(stream, amount);
        for (int i = 0; i < MAX_MYTHS; i++)
        {
            serialize_uint8(stream, states[i]);
        }
        serialize_uint32(stream, discovered);
        serialize_pedid(stream, ped);
        return true;
    }
};
}  // namespace Packets::Misterix
