using Microsoft.Extensions.Logging;
using SpiritUnite.Database.Repositories;
using SpiritUnite.Databin;
using SpiritUnite.Game.Role;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Packets.Handlers.Activity;

// Lucky Ice Pops (the game's "scratch card" activity, type 128). The official server kept the prize lists; the 1.17.2 data has only the
// tasks that hand out ice pops. Here eating counts toward the event's milestones and the milestones can be claimed; every item is
// open on this server anyway, so no random prize is drawn and no ice pop is taken away.
// Saved in RoleActivityExchange under negative ids that no real exchange uses: -(activity) holds the number eaten,
// -(ClaimBase + activity % 1000 * 1000 + reward % 1000) marks a claimed milestone (its reward id in Notify).
public sealed class ScratchCardHandlers(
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

    private static bool IsClaimKeyOf(int key, int activityID) =>
        key <= -(ClaimBase + activityID % 1000 * 1000) && key >= -(ClaimBase + activityID % 1000 * 1000 + 999);

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidScratchCardGetInfoReq)]
    public async Task<GamePacket[]> OnGetInfoReq(GamePacket request)
    {
        var role = roles.Require(request.Uid);
        var states = await repository.LoadStatesAsync(role.GameUlongUID);
        var response = new pbSCScratchCardGetInfoRsp { ResultInfo = new pbResultInfo { ResultId = (int)PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc } };
        foreach (var activityID in ScratchActivities())
        {
            var info = new pbCOMDT_SCRATCH_CARD_INFO { UsedTimesAll = states.TryGetValue(EatenKey(activityID), out var eaten) ? eaten.DoneCount : 0 };
            info.RewardStatusList.AddRange(states.Where(state => IsClaimKeyOf(state.Key, activityID)).Select(state => state.Value.Notify));
            response.SratchCardInfoList.Add(new pbCSDT_SCRATCH_CARD_INFO { ActivityID = activityID, SratchCardInfo = info });
        }

        return [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidScratchCardGetInfoRsp, response)];
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidScratchCardUseReq)]
    public async Task<GamePacket[]> OnUseReq(GamePacket request)
    {
        var use = pbCSScratchCardUseReq.Parser.ParseFrom(request.PkgData);
        var role = roles.Require(request.Uid);
        var known = ScratchActivities().Contains(use.ActivityID);
        var times = Math.Clamp(use.UseTimes, 1, MaxUseTimes);
        var result = known ? PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc : PB_ENUM_RES_ERROR_CODE.PbErrScratchCardNotExit;
        var eaten = known ? await repository.AddDoneCountAsync(role.GameUlongUID, EatenKey(use.ActivityID), times) : 0;
        logger.LogInformation("Uid {Uid} eats {Times} lucky ice pops in activity {ActivityId}: {Result}, {Eaten} eaten", request.Uid, times, use.ActivityID, result, eaten);
        var reply = new ReplyList(request);
        GamePacket? awardPacket = null;
        if (known)
        {
            // the reveal shows an award with the ice pop reason; one small Aeos coin prize a pop (shown only: the wallet is full anyway)
            var award = new pbSCResourcesAwardNotify
            {
                ResultInfo = new pbResultInfo(),
                AwardReason = (int)PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonScratchcardAward,
            };
            for (var i = 0; i < times; i++)
            {
                award.ResourcesList.Add(new pbCOMDT_ONE_RESOURCE_AWARD_REPLACE_INFO
                {
                    FinallyAwardInfo = new pbCOMDT_ONE_RESOURCE_AWARD_INFO { ResID = PrizeCoin, ResCnt = PrizeCount, ResType = (int)PB_ENUM_RES_RESOURCES_TYPE.PbResResourcesCoin },
                    OriginAwardInfo = new pbCOMDT_ONE_RESOURCE_AWARD_INFO(),
                });
            }

            awardPacket = GamePacket.Create(PB_ENUM_CS_MSGID_DEF.PbScidResourcesAwardNotify, award);
            reply.Add(awardPacket);
        }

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
        if (!ScratchActivities().Contains(claim.ActivityID))
        {
            result = PB_ENUM_RES_ERROR_CODE.PbErrScratchCardNotExit;
        }
        else
        {
            var states = await repository.LoadStatesAsync(role.GameUlongUID);
            if (states.ContainsKey(ClaimKey(claim.ActivityID, claim.RewardID)))
            {
                result = PB_ENUM_RES_ERROR_CODE.PbErrScratchCardAlreadyGetCard;
            }
            else
            {
                await repository.AddDoneCountAsync(role.GameUlongUID, ClaimKey(claim.ActivityID, claim.RewardID), 1);
                await repository.SaveNotifyAsync(role.GameUlongUID, ClaimKey(claim.ActivityID, claim.RewardID), claim.RewardID);
            }
        }

        logger.LogInformation("Uid {Uid} claims lucky ice pop milestone {RewardId} in activity {ActivityId}: {Result}", request.Uid, claim.RewardID, claim.ActivityID, result);
        return [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidScratchCardGetRewardRsp, new pbSCScratchCardGetRewardRsp { ResultInfo = new pbResultInfo { ResultId = (int)result } })];
    }
}
