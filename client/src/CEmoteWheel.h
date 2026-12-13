#pragma once
// [private build] emote wheel: hold B, move the mouse towards an emote, release B. Moving cancels it.
// The others see it (PLAYER_POWER packet, power 1).
// Interaction wheel: hold J next to somebody (a player or any ped, the mods' ones too): handshake, kiss,
// slap... The same ring; everybody sees both parts (PLAYER_INTERACT packet). No camera change.
class CEmoteWheel
{
public:
    static bool IsOpen() { return ms_bOpen; }
    static void Process();  // gameProcessEvent
    static void Draw();     // drawingEvent
    static void OnPacket(Packets::Skin::PlayerPower* packet);
    static void OnInteractPacket(Packets::Skin::PlayerInteract* packet);
    static float ms_fMouseX, ms_fMouseY;

private:
    static bool ms_bOpen;
    static int ms_nMode;  // 0 emotes (B), 1 interactions (J)
    static CPed* ms_pTarget;
    static int ms_nSelected;
    static int ms_nPlaying;  // emote index + 1, 0 none
    static unsigned int ms_nStartedAt;
};
