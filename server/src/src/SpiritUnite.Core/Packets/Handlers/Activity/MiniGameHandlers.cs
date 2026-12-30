using Microsoft.Extensions.Logging;
using SpiritUnite.Databin;
using SpiritUnite.Game.Activity;
using SpiritUnite.Game.Role;
using SpiritUnite.Game.Wallet;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Packets.Handlers.Activity;

// The small mini-games of the old events: the holiday tree, the New Year wheel, the capsule dispenser, the log-in packs and the save data bonus.
// Rules, prizes and odds are the game's own tables and help texts. The dice boards are in DiceBoardHandlers, the mission games in ChallengeHandlers.
public sealed class MiniGameHandlers(
    MiniGames games,
    EventMissionRecorder missions,
    RoleInfoStore roles,
    GameData gameData,
    ILogger<MiniGameHandlers> logger)
{
    private const int NotReached = 0, CanClaim = 1, Claimed = 2;

    private static bool Failed(PB_ENUM_RES_ERROR_CODE result) => result != PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;

    // ---- Illumination Challenge: missions give festive lights (a coin), the tree gives prizes at 300, 600 … lights
    private const int FestiveLights = 1000000111;
    private const PB_ENUM_RES_ACTIVITY_TYPE Tree = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeChristmastree;

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidLightChirstmasTreeInfoReq)]
    public async Task<GamePacket[]> OnTreeInfoReq(GamePacket request)
    {
        var uid = roles.Require(request.Uid).GameUlongUID;
        var info = new pbCOMDT_LIGHT_CHIRSTMASTREE_INFO();
        if (games.Open(Tree) is { } activity)
        {
            var numbers = await games.LoadAsync(uid, activity.Row.ActivityID);
            var lights = await games.BalanceAsync(uid, FestiveLights);
            info.ContributionValue = lights;
            info.ProcessInfo.AddRange(gameData.LightChristmasTreeActivity.Rows.Select(step => new pbCOMDT_CHIRSTMASTREE_PROCESS_INFO
            {
                ProcessID = step.ProcessID,
                RewardState = numbers[step.ProcessID],              // 0 not claimed yet; the page compares the lights itself
            }));
        }

        return [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidLightChirstmasTreeInfoRsp, new pbSCLightChirstmasTreeInfoRsp { ResultInfo = MiniGames.Result(), ChirstmasTreeInfo = info })];
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidLightChirstmasTreeRewardReq)]
    public async Task<GamePacket[]> OnTreeRewardReq(GamePacket request)
    {
        var processID = pbCSLightChirstmasTreeRewardReq.Parser.ParseFrom(request.PkgData).ProcessID;
        var role = roles.Require(request.Uid);
        var reply = new ReplyList(request);
        await games.Gate.WaitAsync();
        try
        {
            var result = PB_ENUM_RES_ERROR_CODE.PbErrActivityNotExit;
            if (games.Open(Tree) is { } activity && gameData.LightChristmasTreeActivity.Find(processID) is { } step)
            {
                var numbers = await games.LoadAsync(role.GameUlongUID, activity.Row.ActivityID);
                result = numbers[processID] != 0 ? PB_ENUM_RES_ERROR_CODE.PbErrRewardAlreadyReceived
                    : await games.BalanceAsync(role.GameUlongUID, FestiveLights) < step.ProcessValue ? PB_ENUM_RES_ERROR_CODE.PbErrCommonFailed
                    : await games.TradeAsync(role, activity.Row.ActivityID, [step.SDropID], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonLightChristmasTree, reply);
                if (!Failed(result))
                {
                    numbers[processID] = 1;
                    await games.SaveAsync(role.GameUlongUID, activity.Row.ActivityID, numbers);
                }
            }

            logger.LogInformation("Uid {Uid} claims light {ProcessID} of the holiday tree: {Result}", request.Uid, processID, result);
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidLightChirstmasTreeRewardRsp, new pbSCLightChirstmasTreeRewardRsp { ResultInfo = MiniGames.Result(result) });
            return reply.ToArray();
        }
        finally
        {
            games.Gate.Release();
        }
    }

    // ---- New Year Lucky Wheel: spins are collected until New Year (one more every day) and used from then on
    private const PB_ENUM_RES_ACTIVITY_TYPE Wheel = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeSnowTurntable;
    private const int WheelLoginDay = 1, WheelBattleDay = 2, WheelClaimDay = 3, WheelWon = 10;
    private const int GatherStage = 1, SpinStage = 2, ManySpins = 10;

    // The day the spins can be used from, 20250101, is the event's first setting.
    private int WheelStage(ScheduledActivity activity) =>
        games.Now.UtcDateTime is var now && (now.Year * 100 + now.Month) * 100 + now.Day >= activity.Row.Parme.FirstOrDefault() ? SpinStage : GatherStage;

    private pbSnowLoginReward? WheelDay(ScheduledActivity activity) =>
        gameData.SnowLoginReward.Rows.FirstOrDefault(day => day.ActivityID == activity.Row.ActivityID && day.SeqID == games.DayOf(activity));

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidSnowTurntableStatusReq)]
    public async Task<GamePacket[]> OnWheelStatusReq(GamePacket request) =>
        [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidSnowTurntableStatusRsp, await BuildWheelAsync(roles.Require(request.Uid)))];

    private async Task<pbSCSnowTurntableStatusRsp> BuildWheelAsync(LMNRoleInfo role)
    {
        if (games.Open(Wheel) is not { } activity)
        {
            return new pbSCSnowTurntableStatusRsp { ResultInfo = MiniGames.Result(PB_ENUM_RES_ERROR_CODE.PbErrSnowTurnTableActivityNotExit) };
        }

        var numbers = await games.LoadAsync(role.GameUlongUID, activity.Row.ActivityID);
        var hasDay = WheelStage(activity) == GatherStage && WheelDay(activity) is not null;
        return new pbSCSnowTurntableStatusRsp
        {
            ResultInfo = MiniGames.Result(),
            DrawNum = await games.BalanceAsync(role.GameUlongUID, activity.Row.SpecialResID),
            Stage = WheelStage(activity),
            LoginRewardStatus = !hasDay ? NotReached : numbers[WheelLoginDay] == MiniGames.Today ? Claimed : CanClaim,
            BattleRewardStatus = !hasDay ? NotReached : numbers[WheelClaimDay] == MiniGames.Today ? Claimed : numbers[WheelBattleDay] == MiniGames.Today ? CanClaim : NotReached,
            SpecialAwardGetList = { gameData.SnowDrop.Rows.Where(prize => prize.ActivityID == activity.Row.ActivityID && prize.IsRepeat == 0 && numbers[WheelWon + prize.SeqID] != 0).Select(prize => prize.SeqID) },
            OpenNum = games.DayOf(activity) - 1,                      // full days since the start: the page looks up today's spins with it
        };
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidSnowTurntableGetTimesReq)]
    public async Task<GamePacket[]> OnWheelGetTimesReq(GamePacket request)
    {
        var role = roles.Require(request.Uid);
        var reply = new ReplyList(request);
        await games.Gate.WaitAsync();
        try
        {
            var result = PB_ENUM_RES_ERROR_CODE.PbErrSnowTurnTableActivityNotExit;
            if (games.Open(Wheel) is { } activity)
            {
                result = PB_ENUM_RES_ERROR_CODE.PbErrSnowTurnTableNotStageAcc;
                if (WheelStage(activity) == GatherStage && WheelDay(activity) is { } day)
                {
                    var numbers = await games.LoadAsync(role.GameUlongUID, activity.Row.ActivityID);
                    var spins = numbers.FirstToday(WheelLoginDay) ? day.LoginGetNum : 0;
                    spins += numbers[WheelBattleDay] == MiniGames.Today && numbers.FirstToday(WheelClaimDay) ? day.BattleGetNum : 0;
                    result = spins == 0 ? PB_ENUM_RES_ERROR_CODE.PbErrSnowTurnTableGetTimesFail
                        : await games.TradeAsync(role, activity.Row.ActivityID, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonSnowDraw, reply, extra: [(activity.Row.SpecialResID, spins)]);
                    if (!Failed(result))
                    {
                        await games.SaveAsync(role.GameUlongUID, activity.Row.ActivityID, numbers);
                    }
                }
            }

            logger.LogInformation("Uid {Uid} collects spins for the wheel: {Result}", request.Uid, result);
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidSnowTurntableGetTimesRsp, new pbSCSnowTurntableGetTimesRsp { ResultInfo = MiniGames.Result(result) });
            return reply.ToArray();
        }
        finally
        {
            games.Gate.Release();
        }
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidSnowTurntableBatchDrawReq)]
    public async Task<GamePacket[]> OnWheelDrawReq(GamePacket request)
    {
        var times = pbCSSnowTurntableBatchDrawReq.Parser.ParseFrom(request.PkgData).DrawType != 0 ? ManySpins : 1;
        var role = roles.Require(request.Uid);
        var reply = new ReplyList(request);
        var won = new List<pbSnowDrop>();
        await games.Gate.WaitAsync();
        try
        {
            var result = PB_ENUM_RES_ERROR_CODE.PbErrSnowTurnTableActivityNotExit;
            if (games.Open(Wheel) is { } activity)
            {
                var spins = await games.BalanceAsync(role.GameUlongUID, activity.Row.SpecialResID);
                times = Math.Min(times, spins);
                result = WheelStage(activity) != SpinStage ? PB_ENUM_RES_ERROR_CODE.PbErrSnowTurnTableNotStageDraw
                    : times < 1 ? PB_ENUM_RES_ERROR_CODE.PbErrSnowTurnTableDrawNumNotEnough : PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
                if (!Failed(result))
                {
                    var numbers = await games.LoadAsync(role.GameUlongUID, activity.Row.ActivityID);
                    for (var i = 0; i < times; i++)
                    {
                        // the big prizes come once each; what is left keeps its share
                        var prize = Roll([.. gameData.SnowDrop.Rows.Where(row => row.ActivityID == activity.Row.ActivityID && (row.IsRepeat != 0 || numbers[WheelWon + row.SeqID] == 0))], row => row.RewardProbability);
                        numbers[WheelWon + prize.SeqID]++;
                        won.Add(prize);
                    }

                    result = await games.TradeAsync(role, activity.Row.ActivityID, won.Select(prize => prize.SDropID), PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonSnowDraw, reply, activity.Row.SpecialResID, times);
                    if (!Failed(result))
                    {
                        await games.SaveAsync(role.GameUlongUID, activity.Row.ActivityID, numbers);
                    }
                }
            }

            logger.LogInformation("Uid {Uid} spins the wheel {Times} times: {Result}, prizes [{Prizes}]", request.Uid, times, result, string.Join(", ", won.Select(prize => prize.SeqID)));
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidSnowTurntableBatchDrawRsp, new pbSCSnowTurntableBatchDrawRsp { ResultInfo = MiniGames.Result(result), DrawList = { Failed(result) ? [] : won.Select(prize => prize.SeqID) } });
            return reply.ToArray();
        }
        finally
        {
            games.Gate.Release();
        }
    }

    /// <summary>A finished battle: today's battle spins can be collected.</summary>
    public static async Task CountBattleAsync(MiniGames games, ulong uid)
    {
        if (games.Open(Wheel) is { } activity)
        {
            var numbers = await games.LoadAsync(uid, activity.Row.ActivityID);
            if (numbers.FirstToday(WheelBattleDay))
            {
                await games.SaveAsync(uid, activity.Row.ActivityID, numbers);
            }
        }
    }

    private static T Roll<T>(T[] choices, Func<T, int> weight)
    {
        var pick = Random.Shared.Next(choices.Sum(weight));
        return choices.First(choice => (pick -= weight(choice)) < 0);
    }

    // ---- Capsule Dispenser: a limited number of every prize, and a big one after enough capsules
    private const PB_ENUM_RES_ACTIVITY_TYPE Capsules = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeSkyCityShop;
    private const int CapsuleCount = 1, CapsuleMain = 2, CapsuleKeys = 100;

    private pbSkyCityDraw[] CapsulePrizes(int activityID) => [.. gameData.SkyCityDraw.Rows.Where(row => row.ActivityID == activityID)];

    private pbCOMDT_SKY_CITY_SHOP_INFO BuildCapsules(int activityID, MiniGameNumbers numbers)
    {
        var main = CapsulePrizes(activityID).FirstOrDefault(row => row.Main != 0);
        return new pbCOMDT_SKY_CITY_SHOP_INFO
        {
            ActivityId = activityID,
            MainRewardId = main?.ID ?? 0,
            MainRewardStatus = main is null || numbers[CapsuleCount] < main.MainRewardDrawNum ? NotReached : numbers[CapsuleMain] == 0 ? CanClaim : Claimed,
            DrawNum = numbers[CapsuleCount],
            ReWardItemList = { CapsulePrizes(activityID).Where(row => row.Main == 0).Select(row => new pbCOMDT_SKY_CITY_SHOP_DETAIL { ItemID = row.ID, GetNum = numbers[CapsuleKeys + row.ID] }) },
        };
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidSkyCityShopStatusReq)]
    public async Task<GamePacket[]> OnCapsuleStatusReq(GamePacket request)
    {
        var uid = roles.Require(request.Uid).GameUlongUID;
        var response = new pbSCSkyCityShopStatusRsp { ResultInfo = MiniGames.Result() };
        foreach (var activity in games.AllOpen(Capsules))
        {
            response.CoinNum = await games.BalanceAsync(uid, activity.Row.SpecialResID);
            response.ActivityList.Add(BuildCapsules(activity.Row.ActivityID, await games.LoadAsync(uid, activity.Row.ActivityID)));
        }

        return [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidSkyCityShopStatusRsp, response)];
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidSkyCityShopDrawReq)]
    public async Task<GamePacket[]> OnCapsuleDrawReq(GamePacket request)
    {
        var activityID = pbCSSkyCityShopDrawReq.Parser.ParseFrom(request.PkgData).ActivityID;
        var role = roles.Require(request.Uid);
        var reply = new ReplyList(request);
        await games.Gate.WaitAsync();
        try
        {
            var result = PB_ENUM_RES_ERROR_CODE.PbErrSkyCityShopActivityNotExist;
            pbSkyCityDraw? prize = null;
            if (games.Open(Capsules, activityID) is { } activity)
            {
                var numbers = await games.LoadAsync(role.GameUlongUID, activityID);
                pbSkyCityDraw[] left = [.. CapsulePrizes(activityID).Where(row => row.Main == 0 && numbers[CapsuleKeys + row.ID] < row.DrawNum)];
                result = BuildCapsules(activityID, numbers).MainRewardStatus == CanClaim ? PB_ENUM_RES_ERROR_CODE.PbErrSkyCityShopMustGetMainReward
                    : left.Length == 0 ? PB_ENUM_RES_ERROR_CODE.PbErrSkyCityShopDrawTimeNotEnough : PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
                if (!Failed(result))
                {
                    prize = Roll(left, row => row.DrawNum - numbers[CapsuleKeys + row.ID]);
                    result = await games.TradeAsync(role, activityID, [prize.SDropID], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonSkyCityShopDraw, reply, activity.Row.SpecialResID, activity.Row.SpecialResNum);
                    if (!Failed(result))
                    {
                        numbers[CapsuleKeys + prize.ID]++;
                        numbers[CapsuleCount]++;
                        await games.SaveAsync(role.GameUlongUID, activityID, numbers);
                        reply.AddRange(await missions.RecordAsync(role, PB_ENUM_RES_CONDITION_ID.PbResConditionIdSkyCityShopDraw));
                    }
                }
            }

            logger.LogInformation("Uid {Uid} opens a capsule of event {ActivityID}: {Result}, prize {PrizeID}", request.Uid, activityID, result, prize?.ID);
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidSkyCityShopDrawRsp, new pbSCSkyCityShopDrawRsp { ResultInfo = MiniGames.Result(result), ItemID = Failed(result) ? 0 : prize!.ID, ActivityID = activityID });
            return reply.ToArray();
        }
        finally
        {
            games.Gate.Release();
        }
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidSkyCityShopGetMainRewardReq)]
    public async Task<GamePacket[]> OnCapsuleMainRewardReq(GamePacket request)
    {
        var activityID = pbCSSkyCityShopGetMainRewardReq.Parser.ParseFrom(request.PkgData).ActivityID;
        var role = roles.Require(request.Uid);
        var reply = new ReplyList(request);
        await games.Gate.WaitAsync();
        try
        {
            var result = PB_ENUM_RES_ERROR_CODE.PbErrSkyCityShopActivityNotExist;
            if (games.Open(Capsules, activityID) is not null)
            {
                var numbers = await games.LoadAsync(role.GameUlongUID, activityID);
                result = BuildCapsules(activityID, numbers).MainRewardStatus != CanClaim ? PB_ENUM_RES_ERROR_CODE.PbErrSkyCityShopCouldNotGetMainReward
                    : await games.TradeAsync(role, activityID, CapsulePrizes(activityID).Where(row => row.Main != 0).Select(row => row.SDropID), PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonSkyCityShopMainReward, reply);
                if (!Failed(result))
                {
                    numbers[CapsuleMain] = 1;
                    await games.SaveAsync(role.GameUlongUID, activityID, numbers);
                }
            }

            logger.LogInformation("Uid {Uid} claims the big prize of capsule event {ActivityID}: {Result}", request.Uid, activityID, result);
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidSkyCityShopGetMainRewardRsp, new pbSCSkyCityShopGetMainRewardRsp { ResultInfo = MiniGames.Result(result), ActivityID = activityID });
            return reply.ToArray();
        }
        finally
        {
            games.Gate.Release();
        }
    }

    // ---- Save Data Bonus: the console looked for a save of the newest main game; here everyone gets it
    private const PB_ENUM_RES_ACTIVITY_TYPE SaveData = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeScarletviolet;
    private const int SaveDataClaimed = 1;

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidScarletVioletStatusReq)]
    public async Task<GamePacket[]> OnSaveDataStatusReq(GamePacket request)
    {
        var status = games.Open(SaveData) is not { } activity ? NotReached
            : (await games.LoadAsync(roles.Require(request.Uid).GameUlongUID, activity.Row.ActivityID))[SaveDataClaimed] != 0 ? Claimed : CanClaim;
        return [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidScarletVioletStatusRsp, new pbSCScarletVioletStatusRsp { ResultInfo = MiniGames.Result(), Status = status })];
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidScarletVioletArchiveReportReq)]
    public GamePacket[] OnSaveDataReportReq(GamePacket request) =>
        [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidScarletVioletArchiveReportRsp, new pbSCScarletVioletArchiveReportRsp { ResultInfo = MiniGames.Result() })];

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidScarletVioletAwardReq)]
    public async Task<GamePacket[]> OnSaveDataAwardReq(GamePacket request)
    {
        var reply = new ReplyList(request);
        var result = games.Open(SaveData) is { } activity
            ? await ClaimOnceAsync(roles.Require(request.Uid), activity.Row.ActivityID, SaveDataClaimed, gameData.SpecialActivity.Find(activity.Row.ActivityID)?.SDropID ?? 0,
                PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonScarletviolet, reply)
            : PB_ENUM_RES_ERROR_CODE.PbErrScarletVioletNotExit;
        logger.LogInformation("Uid {Uid} claims the save data bonus: {Result}", request.Uid, result);
        reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidScarletVioletAwardRsp, new pbSCScarletVioletAwardRsp { ResultInfo = MiniGames.Result(result) });
        return reply.ToArray();
    }

    private async Task<PB_ENUM_RES_ERROR_CODE> ClaimOnceAsync(LMNRoleInfo role, int activityID, int slot, int dropID, PB_ENUM_ENM_RESOURCE_CHG_REASON reason, ReplyList reply)
    {
        await games.Gate.WaitAsync();
        try
        {
            var numbers = await games.LoadAsync(role.GameUlongUID, activityID);
            if (numbers[slot] != 0)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrRewardAlreadyReceived;
            }

            var result = await games.TradeAsync(role, activityID, [dropID], reason, reply);
            if (!Failed(result))
            {
                numbers[slot] = 1;
                await games.SaveAsync(role.GameUlongUID, activityID, numbers);
            }

            return result;
        }
        finally
        {
            games.Gate.Release();
        }
    }

    // ---- 7-Day Log-In Bonus Pack: bought for gems once, then a prize for every day with a log-in
    private const PB_ENUM_RES_ACTIVITY_TYPE WeekPack = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypePayForWeekLogin;
    private const int WeekStart = 1, WeekDays = 2, WeekLastDay = 3, WeekClaimed = 10, WeekLength = 7;

    private async Task<(ScheduledActivity Activity, MiniGameNumbers Numbers)?> LoadWeekAsync(ulong uid)
    {
        if (games.Open(WeekPack) is not { } activity)
        {
            return null;
        }

        var numbers = await games.LoadAsync(uid, activity.Row.ActivityID);
        if (numbers[WeekStart] != 0 && numbers[WeekDays] < WeekLength && numbers.FirstToday(WeekLastDay))
        {
            numbers[WeekDays]++;
            await games.SaveAsync(uid, activity.Row.ActivityID, numbers);
        }

        return (activity, numbers);
    }

    private static IEnumerable<pbCSDT_PAY_FOR_WEEK_AWARD_DETAIL> BuildWeek(MiniGameNumbers numbers) =>
        Enumerable.Range(1, WeekLength).Select(day => new pbCSDT_PAY_FOR_WEEK_AWARD_DETAIL
        {
            Day = day,
            IsAward = numbers[WeekClaimed + day] != 0 ? Claimed : day <= numbers[WeekDays] ? CanClaim : NotReached,
        });

    private static pbSCPayForWeekGetAwardNtf BuildWeekNotice(ScheduledActivity activity, MiniGameNumbers numbers) => new()
    {
        ResultInfo = MiniGames.Result(),
        Status = numbers[WeekStart] != 0 ? 1 : 0,
        StartTime = numbers[WeekStart],
        AwardInfoList = { BuildWeek(numbers) },
        ActivityID = activity.Row.ActivityID,
    };

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPayForWeekStatusReq)]
    public async Task<GamePacket[]> OnWeekStatusReq(GamePacket request)
    {
        var response = new pbSCPayForWeekStatusRsp { ResultInfo = MiniGames.Result() };
        if (await LoadWeekAsync(roles.Require(request.Uid).GameUlongUID) is var (activity, numbers))
        {
            var notice = BuildWeekNotice(activity, numbers);
            response = new pbSCPayForWeekStatusRsp { ResultInfo = MiniGames.Result(), Status = notice.Status, StartTime = notice.StartTime, AwardInfoList = { notice.AwardInfoList }, ActivityID = notice.ActivityID };
        }

        return [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidPayForWeekStatusRsp, response)];
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPayForWeekActivateReq)]
    public async Task<GamePacket[]> OnWeekActivateReq(GamePacket request)
    {
        var role = roles.Require(request.Uid);
        var reply = new ReplyList(request);
        await games.Gate.WaitAsync();
        try
        {
            var result = PB_ENUM_RES_ERROR_CODE.PbErrPayForWeekActivityNotExit;
            if (await LoadWeekAsync(role.GameUlongUID) is var (activity, numbers))
            {
                result = numbers[WeekStart] != 0 ? PB_ENUM_RES_ERROR_CODE.PbErrPayForWeekRepeatActivate
                    : await games.TradeAsync(role, activity.Row.ActivityID, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonActivatePayForWeek, reply, CoinID.Coupons, activity.Row.SpecialResNum);
                if (!Failed(result))
                {
                    numbers[WeekStart] = (int)games.Now.ToUnixTimeSeconds();
                    numbers[WeekLastDay] = MiniGames.Today;
                    numbers[WeekDays] = 1;
                    await games.SaveAsync(role.GameUlongUID, activity.Row.ActivityID, numbers);
                    reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPayForWeekGetAwardNtf, BuildWeekNotice(activity, numbers));
                }
            }

            logger.LogInformation("Uid {Uid} buys the 7-day log-in pack: {Result}", request.Uid, result);
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPayForWeekActivateRsp, new pbSCPayForWeekActivateRsp { ResultInfo = MiniGames.Result(result) });
            return reply.ToArray();
        }
        finally
        {
            games.Gate.Release();
        }
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPayForWeekAwardInfoReq)]
    public async Task<GamePacket[]> OnWeekAwardReq(GamePacket request)
    {
        var day = pbCSPayForWeekAwardInfoReq.Parser.ParseFrom(request.PkgData).Day;
        var role = roles.Require(request.Uid);
        var reply = new ReplyList(request);
        await games.Gate.WaitAsync();
        try
        {
            var result = PB_ENUM_RES_ERROR_CODE.PbErrPayForWeekActivityNotExit;
            if (await LoadWeekAsync(role.GameUlongUID) is var (activity, numbers))
            {
                result = numbers[WeekStart] == 0 ? PB_ENUM_RES_ERROR_CODE.PbErrPayForWeekNotActivatedIllegal
                    : day < 1 || day > numbers[WeekDays] ? PB_ENUM_RES_ERROR_CODE.PbErrPayForWeekDayNumIllegal
                    : numbers[WeekClaimed + day] != 0 ? PB_ENUM_RES_ERROR_CODE.PbErrRewardAlreadyReceived
                    : await games.TradeAsync(role, activity.Row.ActivityID, [gameData.ActivityLoginReward.Find(activity.Row.ActivityID)?.DropIdList.ElementAtOrDefault(day - 1) ?? 0],
                        PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonActivatePayForWeek, reply);
                if (!Failed(result))
                {
                    numbers[WeekClaimed + day] = 1;
                    await games.SaveAsync(role.GameUlongUID, activity.Row.ActivityID, numbers);
                    reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPayForWeekGetAwardNtf, BuildWeekNotice(activity, numbers));
                }
            }

            logger.LogInformation("Uid {Uid} claims day {Day} of the 7-day log-in pack: {Result}", request.Uid, day, result);
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPayForWeekAwardInfoRsp, new pbSCPayForWeekAwardInfoRsp { ResultInfo = MiniGames.Result(result) });
            return reply.ToArray();
        }
        finally
        {
            games.Gate.Release();
        }
    }

    // ---- Flash Sale Pack: only ever sold for real money, so it stays closed
    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidNoneRechargeActivityStatusReq)]
    public GamePacket[] OnFlashSaleStatusReq(GamePacket request) =>
        [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidNoneRechargeActivityStatusRsp, new pbSCNoneRechargeActivityStatusRsp { ResultInfo = MiniGames.Result(), NoneRechargeInfo = new pbCOMDT_NONE_RECHARGE_ACTIVITY_VIEW_INFO() })];

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidNoneRechargeActivityReportChargeReq)]
    public GamePacket[] OnFlashSaleReportReq(GamePacket request) =>
        [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidNoneRechargeActivityReportChargeRsp, new pbSCNoneRechargeActivityReportChargeRsp { ResultInfo = MiniGames.Result() })];
}
