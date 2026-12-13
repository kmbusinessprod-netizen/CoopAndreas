#pragma once

#include "config.h"
#include "network/packet.h"
#include "network/packet_types.h"
#include "network/serializable_types.h"
#include "serialize.h"
#include "CVector.h"

// [private build] a player changed his skin (ped model). 0 = CJ (clothes)
namespace Packets::Skin
{
class PlayerSkin : public Packet
{
    DEFINE_PACKET_TYPE(PlayerSkin, ePacketType::PLAYER_SKIN, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    uint16_t modelId = 0;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint16(stream, modelId);
        return true;
    }
};

// a player bought a property (index into the script's property arrays). The others mark it bought too
class PropertyBought : public Packet
{
    DEFINE_PACKET_TYPE(PropertyBought, ePacketType::PROPERTY_BOUGHT, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    uint8_t index = 0;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint8(stream, index);
        return true;
    }
};
// what a player carries in his hands (burglary boxes, TVs...). modelId 0 = nothing
class PlayerHold : public Packet
{
    DEFINE_PACKET_TYPE(PlayerHold, ePacketType::PLAYER_HOLD, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    uint16_t modelId = 0;
    CVector offset{};
    uint8_t bone = 0;
    uint8_t boneFlags = 0;
    uint32_t animId = 0;
    uint32_t animGroup = 0;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint16(stream, modelId);
        serialize_float(stream, offset.x);
        serialize_float(stream, offset.y);
        serialize_float(stream, offset.z);
        serialize_uint8(stream, bone);
        serialize_uint8(stream, boneFlags);
        serialize_uint32(stream, animId);
        serialize_uint32(stream, animGroup);
        return true;
    }
};
// special powers (Kamehameha...): phase + aim, the others draw the same effect on that player
class PlayerPower : public Packet
{
    DEFINE_PACKET_TYPE(PlayerPower, ePacketType::PLAYER_POWER, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    uint8_t power = 0;  // 0 = kamehameha
    uint8_t phase = 0;  // 0 off, 1 charging, 2 firing
    float heading = 0.0f;
    float pitch = 0.0f;
    float level = 0.0f;  // kamehameha charge 0..1

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint8(stream, power);
        serialize_uint8(stream, phase);
        serialize_float(stream, heading);
        serialize_float(stream, pitch);
        serialize_float(stream, level);
        return true;
    }
};
// [private build] interaction wheel (hold J next to somebody): handshake, kiss, slap... with a player or
// any ped. Every PC plays both animations; the target player's own PC turns him and plays his part.
class PlayerInteract : public Packet
{
    DEFINE_PACKET_TYPE(PlayerInteract, ePacketType::PLAYER_INTERACT, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    uint8_t interaction = 0;
    uint8_t targetKind = 0;  // 0 a player, 1 a synced ped, 2 a ped only the sender has (nobody else plays it)
    playerid_t targetPlayer{};
    pedid_t targetPed{};
    float x = 0.0f, y = 0.0f, z = 0.0f;  // the sender, already placed in front of the target
    float heading = 0.0f;                // the sender's heading (radians)

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint8(stream, interaction);
        serialize_uint8(stream, targetKind);
        serialize_playerid(stream, targetPlayer);
        serialize_pedid(stream, targetPed);
        serialize_float(stream, x);
        serialize_float(stream, y);
        serialize_float(stream, z);
        serialize_float(stream, heading);
        return true;
    }
};
}  // namespace Packets::Skin
