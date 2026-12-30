using Microsoft.Extensions.Logging;
using SpiritUnite.Database.Repositories;
using SpiritUnite.Databin;
using SpiritUnite.Game.Activity;
using SpiritUnite.Game.Role;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Packets.Handlers.Activity;

// Lucky Ice Pops (the game's "scratch card" activity, type 128). The list of random prizes was only on the official server: here every
// ice pop holds 20 Aeos coins. The milestones give the prizes of the game's own data.
// Saved in RoleActivityExchange under negative ids that no real exchange uses: -(activity) holds the number eaten,
// -(ClaimBase + activity % 1000 * 1000 + reward % 1000) marks a claimed milestone (its reward id in Notify).
public sealed class ScratchCardHandlers(
    MiniGames games,
    RoleInfoStore roles,
    GameData gameData,
    ActivityExchangeRepository repository,
    ILogger<ScratchCardHandlers> logger)
{
    private const int ClaimBase = 1_000_000;
    private const int MaxUseTimes = 100;
    private const int PrizeCoin = SpiritUnite.Game.Wallet.CoinID.Cookies;
    private const int PrizeCount = 20;

    private int[] ScratchActivities() =>
        [.. gameData.ActivityBase.Rows.Where(row => row.ActivityType == (int)PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeScratchCard).Select(row => row.ActivityID)];

    private static int EatenKey(int activityID) => -activityID;

    private static int ClaimKey(int activityID, int rewardID) => -(ClaimBase + activityID % 1000 * 1000 + rewardID % 1000);

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidScratchCardGetInfoReq)]
    public async Task<GamePacket[]> OnGetInfoReq(GamePacket request)
    {
        var role = roles.Require(request.Uid);
        var states = await repository.LoadStatesAsync(role.GameUlongUID);
        var response = new pbSCScratchCardGetInfoRsp { ResultInfo = new pbResultInfo { ResultId = (int)PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc } };
        // the page only ever looks at the first entry: that has to be the event that is open now
        foreach (var activityID in ScratchActivities().OrderBy(id => games.Open(PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeScratchCard, id) is null))
        {
            // one status per milestone, in their order: 0 not reached, 1 can be claimed, 2 claimed
            var list = gameData.ActivityBase.Rows.First(row => row.ActivityID == activityID).Parme[2];
            var eaten = states.TryGetValue(EatenKey(activityID), out var state) ? state.DoneCount : 0;
            var info = new pbCOMDT_SCRATCH_CARD_INFO { UsedTimesAll = eaten };
            info.RewardStatusList.AddRange(gameData.ScratchCardUseReward.Rows.Where(row => row.ID == list).OrderBy(row => row.RewardID)
                .Select(row => states.ContainsKey(ClaimKey(activityID, row.RewardID)) ? 2 : eaten >= row.NeedTimes ? 1 : 0));
            response.SratchCardInfoList.Add(new pbCSDT_SCRATCH_CARD_INFO { ActivityID = activityID, SratchCardInfo = info });
        }

        return [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidScratchCardGetInfoRsp, response)];
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidScratchCardUseReq)]
    public async Task<GamePacket[]> OnUseReq(GamePacket request)
    {
        var use = pbCSScratchCardUseReq.Parser.ParseFrom(request.PkgData);
        var role = roles.Require(request.Uid);
        var times = Math.Clamp(use.UseTimes, 1, MaxUseTimes);
        var reply = new ReplyList(request);
        var result = PB_ENUM_RES_ERROR_CODE.PbErrScratchCardNotExit;
        var eaten = 0;
        await games.Gate.WaitAsync();
        try
        {
            if (games.Open(PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeScratchCard, use.ActivityID) is { } activity)
            {
                var pop = activity.Row.SpecialResID;
                result = await games.BalanceAsync(role.GameUlongUID, pop) < times ? PB_ENUM_RES_ERROR_CODE.PbErrScratchCardNotEnough
                    : await games.TradeAsync(role, use.ActivityID, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonScratchCardUse, reply, pop, times,
                        Enumerable.Repeat((PrizeCoin, PrizeCount), times));
                if (result == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc)
                {
                    eaten = await repository.AddDoneCountAsync(role.GameUlongUID, EatenKey(use.ActivityID), times);
                }
            }
        }
        finally
        {
            games.Gate.Release();
        }

        var known = result == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
        logger.LogInformation("Uid {Uid} eats {Times} lucky ice pops in activity {ActivityId}: {Result}, {Eaten} eaten", request.Uid, times, use.ActivityID, result, eaten);
        reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidScratchCardUseRsp, new pbSCScratchCardUseRsp
        {
            ResultInfo = new pbResultInfo { ResultId = (int)result },
            UseTimes = known ? times : 0,
            ActivityID = use.ActivityID,
        });
        return reply.ToArray();
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidScratchCardGetRewardReq)]
    public async Task<GamePacket[]> OnGetRewardReq(GamePacket request)
    {
        var claim = pbCSScratchCardGetRewardReq.Parser.ParseFrom(request.PkgData);
        var role = roles.Require(request.Uid);
        var result = PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
        var reply = new ReplyList(request);
        await games.Gate.WaitAsync();
        try
        {
            var list = games.Open(PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeScratchCard, claim.ActivityID)?.Row.Parme[2];
            var prize = list is null ? null : gameData.ScratchCardUseReward.Rows.FirstOrDefault(row => row.ID == list && row.RewardID == claim.RewardID);
            var states = await repository.LoadStatesAsync(role.GameUlongUID);
            var key = ClaimKey(claim.ActivityID, claim.RewardID);
            result = prize is null ? PB_ENUM_RES_ERROR_CODE.PbErrScratchCardNotExit
                : states.ContainsKey(key) ? PB_ENUM_RES_ERROR_CODE.PbErrScratchCardAlreadyGetCard
                : (states.TryGetValue(EatenKey(claim.ActivityID), out var eaten) ? eaten.DoneCount : 0) < prize.NeedTimes ? PB_ENUM_RES_ERROR_CODE.PbErrScratchCardCanNotGetCard
                : await games.TradeAsync(role, claim.ActivityID, [prize.DropID], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonActivityexchange, reply);
            if (result == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc)
            {
                await repository.AddDoneCountAsync(role.GameUlongUID, key, 1);
            }
        }
        finally
        {
            games.Gate.Release();
        }

        logger.LogInformation("Uid {Uid} claims lucky ice pop milestone {RewardId} in activity {ActivityId}: {Result}", request.Uid, claim.RewardID, claim.ActivityID, result);
        reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidScratchCardGetRewardRsp, new pbSCScratchCardGetRewardRsp { ResultInfo = MiniGames.Result(result) });
        return reply.ToArray();
    }
}
