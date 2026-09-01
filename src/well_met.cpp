#include "well_met.h"
#include "CellImpl.h"
#include "Config.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectDefines.h"
#include "Opcodes.h"
#include "Player.h"
#include "PlayerbotMgr.h"
#include "Random.h"
#include "RandomPlayerbotMgr.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    constexpr uint32 BOT_REPEAT_GAP = 10;

    std::mutex g_HelloMutex;
    std::unordered_map<uint64, std::unordered_map<uint64, time_t>> g_LastHelloAt;
    std::unordered_map<uint64, std::unordered_set<uint64>> g_InHelloRange;
    std::unordered_map<uint64, time_t> g_LastPlayerHelloAt;
    std::unordered_map<uint64, time_t> g_LastBotHelloAt;
    std::unordered_map<uint64, uint64> g_LastGreeter;

    struct PendingHello
    {
        uint64 botGuid = 0;
        uint64 targetGuid = 0;
        uint32 remainingMs = 0;
    };
    std::vector<PendingHello> g_Pending;
}

WellMet& WellMet::Instance()
{
    static WellMet instance;
    return instance;
}

void WellMet::LoadConfig()
{
    _enabled = sConfigMgr->GetOption<bool>("WellMet.Enable", true);
    _debug = sConfigMgr->GetOption<bool>("WellMet.Debug", false);
    _disableInCombat = sConfigMgr->GetOption<bool>("WellMet.DisableInCombat", true);
    _passByChance = sConfigMgr->GetOption<uint32>("WellMet.PassByChance", 20);
    _passByCooldown = sConfigMgr->GetOption<uint32>("WellMet.PassByCooldown", 180);
    _replyChance = sConfigMgr->GetOption<uint32>("WellMet.ReplyChance", 90);
    _elapsed = 0;

    if (_passByChance > 100)
        _passByChance = 100;
    if (_replyChance > 100)
        _replyChance = 100;
    if (_passByCooldown < 1)
        _passByCooldown = 1;
}

float WellMet::HelloDistance() const
{
    // Trade range is "standing next to them", not full ListenRange.Say (40).
    return TRADE_DISTANCE;
}

float WellMet::LeaveDistance() const
{
    // Hysteresis so a bot weaving the 11-yard line does not re-enter every tick.
    return HelloDistance() + 4.0f;
}

bool WellMet::IsBotPlayer(Player* player) const
{
    if (!player)
        return false;
    if (PlayerbotsMgr::instance().GetPlayerbotAI(player))
        return true;
    // True before AI is attached, which happens after the bot is already in-world.
    return sRandomPlayerbotMgr.IsRandomBot(player);
}

bool WellMet::IsHelloEmote(uint32 textEmote)
{
    return textEmote == TEXT_EMOTE_HELLO || textEmote == TEXT_EMOTE_WAVE ||
           textEmote == TEXT_EMOTE_GREET || textEmote == TEXT_EMOTE_HAIL ||
           textEmote == TEXT_EMOTE_WELCOME;
}

void WellMet::RememberHelloPair(uint64 botGuid, uint64 playerGuid, time_t when)
{
    std::lock_guard<std::mutex> lock(g_HelloMutex);
    g_LastHelloAt[botGuid][playerGuid] = when;
    g_LastPlayerHelloAt[playerGuid] = when;
    g_LastBotHelloAt[botGuid] = when;
    g_LastGreeter[playerGuid] = botGuid;
}

bool WellMet::TryClaimHello(uint64 botGuid, uint64 playerGuid, time_t now)
{
    std::lock_guard<std::mutex> lock(g_HelloMutex);
    auto botIt = g_LastHelloAt.find(botGuid);
    if (botIt != g_LastHelloAt.end())
    {
        auto playerIt = botIt->second.find(playerGuid);
        if (playerIt != botIt->second.end() &&
            difftime(now, playerIt->second) < _passByCooldown)
            return false;
    }
    auto burstIt = g_LastBotHelloAt.find(botGuid);
    if (burstIt != g_LastBotHelloAt.end() &&
        difftime(now, burstIt->second) < BOT_REPEAT_GAP)
        return false;

    g_LastHelloAt[botGuid][playerGuid] = now;
    g_LastPlayerHelloAt[playerGuid] = now;
    g_LastBotHelloAt[botGuid] = now;
    g_LastGreeter[playerGuid] = botGuid;
    return true;
}

bool WellMet::PairOnCooldown(uint64 botGuid, uint64 playerGuid, time_t now) const
{
    std::lock_guard<std::mutex> lock(g_HelloMutex);
    auto botIt = g_LastHelloAt.find(botGuid);
    if (botIt == g_LastHelloAt.end())
        return false;
    auto playerIt = botIt->second.find(playerGuid);
    if (playerIt == botIt->second.end())
        return false;
    return difftime(now, playerIt->second) < _passByCooldown;
}

bool WellMet::BotHelloRecently(uint64 botGuid, time_t now) const
{
    std::lock_guard<std::mutex> lock(g_HelloMutex);
    auto it = g_LastBotHelloAt.find(botGuid);
    if (it == g_LastBotHelloAt.end())
        return false;
    return difftime(now, it->second) < BOT_REPEAT_GAP;
}

bool WellMet::PlayerHelloRecently(uint64 playerGuid, time_t now, uint32 gapSeconds) const
{
    std::lock_guard<std::mutex> lock(g_HelloMutex);
    auto it = g_LastPlayerHelloAt.find(playerGuid);
    if (it == g_LastPlayerHelloAt.end())
        return false;
    return difftime(now, it->second) < gapSeconds;
}

bool WellMet::MarkEnteredRange(uint64 botGuid, uint64 playerGuid)
{
    std::lock_guard<std::mutex> lock(g_HelloMutex);
    auto& set = g_InHelloRange[botGuid];
    return set.insert(playerGuid).second;
}

void WellMet::MarkLeftRange(uint64 botGuid, uint64 playerGuid)
{
    std::lock_guard<std::mutex> lock(g_HelloMutex);
    auto it = g_InHelloRange.find(botGuid);
    if (it == g_InHelloRange.end())
        return;
    it->second.erase(playerGuid);
    if (it->second.empty())
        g_InHelloRange.erase(it);
}

bool WellMet::BotCanHello(Player* bot, Player* player) const
{
    if (!bot || !player || bot == player)
        return false;
    if (!bot->IsInWorld() || !bot->IsAlive() || bot->IsBeingTeleported())
        return false;
    if (bot->IsInFlight())
        return false;
    if (_disableInCombat && (bot->IsInCombat() || player->IsInCombat()))
        return false;
    if (bot->GetTeamId() != player->GetTeamId())
        return false;
    if (player->GetGroup() && bot->GetGroup() && player->GetGroup() == bot->GetGroup())
        return false;
    if (IsBotPlayer(player))
        return false;
    if (!PlayerbotsMgr::instance().GetPlayerbotAI(bot))
        return false;
    return true;
}

void WellMet::PlayHelloAt(Player* bot, Player* target)
{
    if (!bot || !target || !bot->GetSession())
        return;

    if (!bot->HasInArc(M_PI, target))
        bot->SetFacingToObject(target);

    WorldPacket data(CMSG_TEXT_EMOTE, 4 + 4 + 8);
    data << uint32(TEXT_EMOTE_HELLO);
    data << uint32(0);
    data << target->GetGUID();
    bot->GetSession()->HandleTextEmoteOpcode(data);
}

void WellMet::QueueHelloAt(Player* bot, Player* target)
{
    if (!bot || !target)
        return;

    PendingHello pending;
    pending.botGuid = bot->GetGUID().GetRawValue();
    pending.targetGuid = target->GetGUID().GetRawValue();
    pending.remainingMs = urand(350, 1100);

    std::lock_guard<std::mutex> lock(g_HelloMutex);
    g_Pending.push_back(pending);
}

void WellMet::ProcessPending(uint32 diff)
{
    std::vector<PendingHello> due;
    {
        std::lock_guard<std::mutex> lock(g_HelloMutex);
        for (auto it = g_Pending.begin(); it != g_Pending.end();)
        {
            if (it->remainingMs > diff)
            {
                it->remainingMs -= diff;
                ++it;
                continue;
            }
            due.push_back(*it);
            it = g_Pending.erase(it);
        }
    }

    for (PendingHello const& hello : due)
    {
        Player* botPtr = ObjectAccessor::FindPlayer(ObjectGuid(hello.botGuid));
        Player* targetPtr = ObjectAccessor::FindPlayer(ObjectGuid(hello.targetGuid));
        if (!botPtr || !targetPtr)
            continue;
        if (!BotCanHello(botPtr, targetPtr))
            continue;
        PlayHelloAt(botPtr, targetPtr);
    }
}

Player* WellMet::ClosestEligibleBot(Player* player) const
{
    if (!player)
        return nullptr;

    std::vector<Player*> nearby;
    float range = HelloDistance();
    Acore::AnyPlayerInObjectRangeCheck check(player, range);
    Acore::PlayerListSearcher<Acore::AnyPlayerInObjectRangeCheck> searcher(player, nearby, check);
    Cell::VisitObjects(player, searcher, range);

    Player* closest = nullptr;
    float best = 0.0f;
    for (Player* bot : nearby)
    {
        if (!BotCanHello(bot, player))
            continue;
        float dist = player->GetDistance(bot);
        if (!closest || dist < best)
        {
            closest = bot;
            best = dist;
        }
    }
    return closest;
}

void WellMet::Update(uint32 diff)
{
    ProcessPending(diff);

    if (!_enabled || _passByChance == 0)
        return;

    _elapsed += diff;
    if (_elapsed < 500)
        return;
    _elapsed = 0;

    time_t now = time(nullptr);
    auto const& allPlayers = ObjectAccessor::GetPlayers();
    for (auto const& itr : allPlayers)
    {
        Player* player = itr.second;
        if (!player || !player->IsInWorld() || !player->IsAlive())
            continue;
        if (IsBotPlayer(player))
            continue;
        if (_disableInCombat && player->IsInCombat())
            continue;

        std::vector<Player*> nearby;
        float leaveRange = LeaveDistance();
        Acore::AnyPlayerInObjectRangeCheck check(player, leaveRange);
        Acore::PlayerListSearcher<Acore::AnyPlayerInObjectRangeCheck> searcher(player, nearby, check);
        Cell::VisitObjects(player, searcher, leaveRange);

        std::unordered_set<uint64> stillNear;
        uint64 playerGuid = player->GetGUID().GetRawValue();
        uint32 playerGap = player->isMoving() ? 12 : 45;
        bool greetedThisPlayer = PlayerHelloRecently(playerGuid, now, playerGap);
        float enterRange = HelloDistance();

        for (Player* bot : nearby)
        {
            if (!BotCanHello(bot, player))
                continue;

            uint64 botGuid = bot->GetGUID().GetRawValue();
            stillNear.insert(botGuid);

            if (player->GetDistance(bot) > enterRange)
                continue;

            bool entered = MarkEnteredRange(botGuid, playerGuid);
            if (!entered)
                continue;
            if (!bot->isMoving() && !player->isMoving())
                continue;
            if (PairOnCooldown(botGuid, playerGuid, now) || BotHelloRecently(botGuid, now))
                continue;
            if (greetedThisPlayer)
                continue;
            if (urand(0, 99) >= _passByChance)
                continue;
            if (!TryClaimHello(botGuid, playerGuid, now))
                continue;

            if (_debug)
                LOG_INFO("module", "WellMet: {} /hi {} (pass-by)", bot->GetName(), player->GetName());

            QueueHelloAt(bot, player);
            greetedThisPlayer = true;
        }

        std::vector<uint64> stale;
        {
            std::lock_guard<std::mutex> lock(g_HelloMutex);
            for (auto const& pair : g_InHelloRange)
            {
                if (pair.second.find(playerGuid) != pair.second.end() &&
                    stillNear.find(pair.first) == stillNear.end())
                    stale.push_back(pair.first);
            }
        }
        for (uint64 botGuid : stale)
            MarkLeftRange(botGuid, playerGuid);
    }
}

void WellMet::HandleTextEmote(Player* player, uint32 textEmote, ObjectGuid targetGuid)
{
    if (!player || !_enabled || !IsHelloEmote(textEmote))
        return;

    if (IsBotPlayer(player))
    {
        if (Player* target = ObjectAccessor::FindConnectedPlayer(targetGuid))
            RememberHelloPair(player->GetGUID().GetRawValue(), target->GetGUID().GetRawValue(), time(nullptr));
        return;
    }

    if (_replyChance == 0 || urand(0, 99) >= _replyChance)
        return;

    Player* bot = nullptr;
    if (!targetGuid.IsEmpty())
    {
        bot = ObjectAccessor::FindPlayer(targetGuid);
        if (!BotCanHello(bot, player))
            return;
    }
    else
    {
        uint64 greeterGuid = 0;
        {
            std::lock_guard<std::mutex> lock(g_HelloMutex);
            auto it = g_LastGreeter.find(player->GetGUID().GetRawValue());
            if (it != g_LastGreeter.end())
                greeterGuid = it->second;
        }
        if (greeterGuid)
        {
            bot = ObjectAccessor::FindPlayer(ObjectGuid(greeterGuid));
            if (!BotCanHello(bot, player))
                bot = nullptr;
        }
        if (!bot)
            bot = ClosestEligibleBot(player);
    }

    if (!bot)
        return;

    time_t now = time(nullptr);
    uint64 botGuid = bot->GetGUID().GetRawValue();
    uint64 playerGuid = player->GetGUID().GetRawValue();
    if (!TryClaimHello(botGuid, playerGuid, now))
    {
        if (_debug)
            LOG_INFO("module", "WellMet: skip /hi-back {} -> {} (cooldown)", bot->GetName(), player->GetName());
        return;
    }

    if (_debug)
        LOG_INFO("module", "WellMet: {} /hi back to {}", bot->GetName(), player->GetName());

    QueueHelloAt(bot, player);
}

class WellMetWorldScript : public WorldScript
{
public:
    WellMetWorldScript() : WorldScript("WellMetWorldScript", {
        WORLDHOOK_ON_STARTUP,
        WORLDHOOK_ON_UPDATE,
        WORLDHOOK_ON_AFTER_CONFIG_LOAD
    }) { }

    void OnStartup() override
    {
        LOG_INFO("server.loading", "Initialize WellMet...");
        sWellMet.LoadConfig();
    }

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        sWellMet.LoadConfig();
    }

    void OnUpdate(uint32 diff) override
    {
        sWellMet.Update(diff);
    }
};

class WellMetPlayerScript : public PlayerScript
{
public:
    WellMetPlayerScript() : PlayerScript("WellMetPlayerScript", {
        PLAYERHOOK_ON_TEXT_EMOTE
    }) { }

    void OnPlayerTextEmote(Player* player, uint32 textEmote, uint32 /*emoteNum*/, ObjectGuid guid) override
    {
        sWellMet.HandleTextEmote(player, textEmote, guid);
    }
};

void AddSC_well_met()
{
    new WellMetWorldScript();
    new WellMetPlayerScript();
}
