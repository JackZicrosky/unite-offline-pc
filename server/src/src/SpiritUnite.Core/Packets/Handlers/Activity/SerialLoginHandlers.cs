using Microsoft.Extensions.Logging;
using SpiritUnite.Game.Activity;
using SpiritUnite.Game.Role;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Packets.Handlers.Activity;

public sealed class SerialLoginHandlers(RoleInfoStore roles, SerialLoginManager serialLogins, ActivityRewardNotices rewardNotices, ILogger<SerialLoginHandlers> logger)
{
    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidSerialLoginActivityStatusReq)]
    public async Task<GamePacket[]> OnStatusReq(GamePacket request)
    {
        var activityID = pbCSSerialLoginActivityStatusReq.Parser.ParseFrom(request.PkgData).ActivityID;
        return [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidSerialLoginActivityStatusRsp, new pbSCSerialLoginActivityStatusRsp
        {
            ResultInfo = new pbResultInfo(),
            ActivityInfo = await serialLogins.BuildInfoAsync(roles.Require(request.Uid).GameUlongUID, activityID),
            NextWeekTime = serialLogins.NextWeekTime,
        })];
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidSerialLoginActivityGetRewardReq)]
    public async Task<GamePacket[]> OnGetRewardReq(GamePacket request)
    {
        var claim = pbCSSerialLoginActivityGetRewardReq.Parser.ParseFrom(request.PkgData);
        var role = roles.Require(request.Uid);
        var (result, rewards) = await serialLogins.ClaimAsync(role, claim.ActivityID, claim.WeekNum);
        logger.LogInformation("Uid {Uid} claims weekly log-in bonus {WeekNum}: {Result}", request.Uid, claim.WeekNum, result);
        var reply = new ReplyList(request);
        if (rewards is not null)
        {
            reply.AddRange(await rewardNotices.BuildAsync(role, rewards));
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidResourcesAwardNotify, new pbSCResourcesAwardNotify
            {
                ResultInfo = new pbResultInfo(),
                AwardReason = (int)PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonSerialLoginActivityReward,
                ResourcesList = { rewards.Awards },
            });
        }

        reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidSerialLoginActivityGetRewardRsp, new pbSCSerialLoginActivityGetRewardRsp
        {
            ResultInfo = new pbResultInfo { ResultId = (int)result },
            ActivityInfo = await serialLogins.BuildInfoAsync(role.GameUlongUID, claim.ActivityID),
            NextWeekTime = serialLogins.NextWeekTime,
        });
        return reply.ToArray();
    }
}
