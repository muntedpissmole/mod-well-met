#ifndef WELL_MET_H
#define WELL_MET_H

#include "Define.h"
#include "ObjectGuid.h"

class Player;

class WellMet
{
public:
    static WellMet& Instance();

    void LoadConfig();
    void Update(uint32 diff);
    void HandleTextEmote(Player* player, uint32 textEmote, ObjectGuid targetGuid);

    bool IsEnabled() const { return _enabled; }

private:
    WellMet() = default;

    bool IsBotPlayer(Player* player) const;
    bool BotCanHello(Player* bot, Player* player) const;
    void PlayHelloAt(Player* bot, Player* target);
    void QueueHelloAt(Player* bot, Player* target);
    void ProcessPending(uint32 diff);
    Player* ClosestEligibleBot(Player* player) const;
    void RememberHelloPair(uint64 botGuid, uint64 playerGuid, time_t when);
    bool TryClaimHello(uint64 botGuid, uint64 playerGuid, time_t now);
    bool PairOnCooldown(uint64 botGuid, uint64 playerGuid, time_t now) const;
    bool BotHelloRecently(uint64 botGuid, time_t now) const;
    bool PlayerHelloRecently(uint64 playerGuid, time_t now, uint32 gapSeconds) const;
    bool MarkEnteredRange(uint64 botGuid, uint64 playerGuid);
    void MarkLeftRange(uint64 botGuid, uint64 playerGuid);
    static bool IsHelloEmote(uint32 textEmote);
    float HelloDistance() const;
    float LeaveDistance() const;

    bool _enabled = true;
    bool _debug = false;
    bool _disableInCombat = true;
    uint32 _passByChance = 20;
    uint32 _passByCooldown = 180;
    uint32 _replyChance = 90;
    uint32 _elapsed = 0;
};

#define sWellMet WellMet::Instance()

#endif
