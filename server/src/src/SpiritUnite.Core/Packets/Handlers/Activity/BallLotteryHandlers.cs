using Microsoft.Extensions.Logging;
using SpiritUnite.Database.Repositories;
using SpiritUnite.Databin;
using SpiritUnite.Game.Activity;
using SpiritUnite.Game.Bag;
using SpiritUnite.Game.Recharge;
using SpiritUnite.Game.Role;
using SpiritUnite.Game.Wallet;
using SpiritUnite.Packets.Messages;
using SpiritUnite.Tools;

namespace SpiritUnite.Packets.Handlers.Activity;

// The Prize Machine (the game calls it "ball lottery"). A pool shows six prizes a day; the player picks one and delivers balls to it. Each
// ball adds a weighted random number of points to that prize's gauge and then has to cool down (Aeos gems cool it at once); a full gauge
// gives the prize. The gauges start again when the prizes change at midnight.
// Saved in RoleActivityExchange under negative ids no real exchange uses (see ScratchCardHandlers for the others):
//   -(BallKeys + ball)    Notify = when the ball can be used again
//   -(GemKey), -(CoolKey) DoneCount = gems spent on cooling / balls cooled, Notify = the day they count for
//   -(PrizeKeys + prize)  DoneCount = points in the gauge, Notify = the day they count for
//   -(WonKeys + prize)    DoneCount = times won, Notify = the day it was last won
//   -(GiftKey)            DoneCount = free balls collected in this run of the event, Notify = the day of the last ones
//   -(FreeKey)            DoneCount = free balls thrown
// Free balls (ten a day while a pool has such an event, one hundred at most) are a special coin; they need no cooling and, unlike on
// the official server, do not vanish at midnight.
// Days are real days, not the looping server calendar's, or a gauge from four weeks ago would come back.
public sealed class BallLotteryHandlers(
    RoleInfoStore roles,
    GameData gameData,
    ActivityExchangeRepository repository,
    ActivityManager activities,
    ActivityRewardNotices rewardNotices,
    TimeProvider clock,
    ILogger<BallLotteryHandlers> logger)
{
    private const int BallCount = 2;
    private const int AnyPool = 0;                  // the game leaves the choice to the server
    private const int PrizeWon = 1;
    private const int TimedBall = 0, FreeBall = 1;
    private const int GiftBalls = 10, GiftLimit = 100;
    private const int GiftOpen = 0, GiftTaken = 1;
    private const int GiftActivityType = 101;
    private const PB_ENUM_CS_MSGID_DEF GiftReq = (PB_ENUM_CS_MSGID_DEF)126680, GiftRsp = (PB_ENUM_CS_MSGID_DEF)126681, GiftNtf = (PB_ENUM_CS_MSGID_DEF)126682,
        GiftStatusReq = (PB_ENUM_CS_MSGID_DEF)126683, GiftStatusRsp = (PB_ENUM_CS_MSGID_DEF)126684;
    private const int BallKeys = 2_000_000_000, GemKey = 2_000_001_000, CoolKey = 2_000_001_001, GiftKey = 2_000_001_002, FreeKey = 2_000_001_003, PrizeKeys = 2_010_000_000, WonKeys = 2_050_000_000;
    private const int PrizeKeyRange = 40_000_000;
    private const int GemSystemType = (int)PB_ENUM_ENM_COUPONS_RELATE_SYSTEM_TYPE.PbEnmCouponsRelateSystemBallLottery;
    private static readonly ActivityTaskGrant NoGrant = new([], [], new BagChange(), [], new Dictionary<int, int>());
    private readonly SemaphoreSlim gate = new(1, 1);

    private sealed record Pool(int PoolID, int RefreshIndex, int[] Prizes);

    private static int Today => (int)(DateTimeOffset.UtcNow.ToUnixTimeSeconds() / 86400);

    private long Now => clock.GetUtcNow().ToUnixTimeSeconds();

    private int Setting(PB_ENUM_RES_RESGLOBAL id) => gameData.GetGlobalIntData(id);

    private int Cooldown => Setting(PB_ENUM_RES_RESGLOBAL.PbResglobalBallLotteryBallCd);

    private int GemLimit => Setting(PB_ENUM_RES_RESGLOBAL.PbResglobalBallLotteryCouponsCostLimit);

    private static int PrizeKey(int awardID) => -(PrizeKeys + awardID % PrizeKeyRange);

    private static int WonKey(int awardID) => -(WonKeys + awardID % PrizeKeyRange);

    private static int CountToday(IReadOnlyDictionary<int, ActivityExchangeState> states, int key) =>
        states.TryGetValue(key, out var state) && state.Notify == Today ? state.DoneCount : 0;

    private int CoolingsLeft(IReadOnlyDictionary<int, ActivityExchangeState> states) =>
        Math.Max(0, Setting(PB_ENUM_RES_RESGLOBAL.PbResglobalBallLotteryCouponsAccelerateCnt) - CountToday(states, -CoolKey));

    // A calendar that went round leaves times far ahead: such a ball is ready.
    private long ReadyTime(IReadOnlyDictionary<int, ActivityExchangeState> states, int ball) =>
        states.TryGetValue(-(BallKeys + ball), out var state) && state.Notify > Now && state.Notify <= Now + Cooldown ? state.Notify : 0;

    private Pool? FindPool(int poolID)
    {
        var now = clock.GetUtcNow();
        var cfgTime = UTCTimeUtil.ServerTime2CfgTime(now);
        if (gameData.BallLotteryPoolOpen.Rows
            .Where(row => (poolID == AnyPool || row.AwardPoolID == poolID) && UTCTimeUtil.IsInTime(row.PeriodStartTime, row.PeriodEndTime, cfgTime))
            .MaxBy(row => row.AwardPoolID) is not { } open)
        {
            return null;
        }

        poolID = open.AwardPoolID;
        var index = (int)(now.ToUnixTimeSeconds() / 86400 - UTCTimeUtil.CfgTime2ServerUnixTime(open.PeriodStartTime) / 86400) + 1;
        return gameData.BallLotteryPoolAward.Find(pbBallLotteryPoolAward.Key(poolID, index)) is { } row ? new Pool(poolID, index, row.AwardID) : null;
    }

    private static pbCOMDT_BALL_LOTTERY_ONE_AWARD_INFO BuildPrize(IReadOnlyDictionary<int, ActivityExchangeState> states, int awardID) => new()
    {
        AwardId = awardID,
        AwardProgress = CountToday(states, PrizeKey(awardID)),
        AwardState = states.TryGetValue(WonKey(awardID), out var won) && won.Notify == Today ? PrizeWon : 0,
    };

    private static pbCOMDT_BALL_LOTTERY_ONE_BALL_INFO BuildBall(long readyTime) => new() { NextCanUseTime = readyTime };

    private pbCSDT_BALL_LOTTERY_BALL_INFO BuildBalls(IReadOnlyDictionary<int, ActivityExchangeState> states) => new()
    {
        BallList = { Enumerable.Range(1, BallCount).Select(ball => BuildBall(ReadyTime(states, ball))) },
        CouponsAccelerateCnt = CoolingsLeft(states),
        TotalCouponsCostNum = CountToday(states, -GemKey),
        TotalCouponsCostLimit = GemLimit,
    };

    private static pbResultInfo Result(PB_ENUM_RES_ERROR_CODE code) => new() { ResultId = (int)code };

    // Puts a counter that belongs to an earlier day back to zero, so that adding to it counts for today.
    private async Task StartTodayAsync(ulong uid, IReadOnlyDictionary<int, ActivityExchangeState> states, int key)
    {
        if (states.TryGetValue(key, out var state) && state.Notify == Today)
        {
            return;
        }

        await repository.AddDoneCountAsync(uid, key, -(state?.DoneCount ?? 0));
        await repository.SaveNotifyAsync(uid, key, Today);
    }

    private int RollPoints(pbBallLotteryProgressScheme scheme)
    {
        var steps = scheme.AwardProgress.Where(step => step.Weight > 0).ToArray();
        var roll = Random.Shared.Next(steps.Sum(step => step.Weight));
        return steps.First(step => (roll -= step.Weight) < 0).Progress;
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidGetBallLotteryInfoReq)]
    public async Task<GamePacket[]> OnGetInfoReq(GamePacket request)
    {
        var poolID = pbCSGetBallLotteryInfoReq.Parser.ParseFrom(request.PkgData).AwardPoolId;
        var role = roles.Require(request.Uid);
        if (FindPool(poolID) is not { } pool)
        {
            logger.LogInformation("Uid {Uid} opens the prize machine: pool {PoolId} is not open", request.Uid, poolID);
            return [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidGetBallLotteryInfoRsp, new pbSCGetBallLotteryInfoRsp { ResultInfo = Result(PB_ENUM_RES_ERROR_CODE.PbErrBallLotteryPoolNotOpen) })];
        }

        var states = await repository.LoadStatesAsync(role.GameUlongUID);
        logger.LogInformation("Uid {Uid} opens the prize machine: pool {PoolId}, day {RefreshIndex}", request.Uid, pool.PoolID, pool.RefreshIndex);
        return [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidGetBallLotteryInfoRsp, new pbSCGetBallLotteryInfoRsp
        {
            ResultInfo = new pbResultInfo(),
            AwardPoolInfo = new pbCOMDT_BALL_LOTTERY_ONE_AWARD_POOL_INFO
            {
                AwardPoolId = pool.PoolID,
                AwardList = { pool.Prizes.Select(prize => BuildPrize(states, prize)) },
                RefreshIndex = pool.RefreshIndex,
                RefreshTime = (Now / 86400 + 1) * 86400,
            },
            TotalBallInfo = BuildBalls(states),
        })];
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidGetBallLotteryBallInfoReq)]
    public async Task<GamePacket[]> OnGetBallInfoReq(GamePacket request) =>
        [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidGetBallLotteryBallInfoRsp, new pbSCGetBallLotteryBallInfoRsp
        {
            ResultInfo = new pbResultInfo(),
            TotalBallInfo = BuildBalls(await repository.LoadStatesAsync(roles.Require(request.Uid).GameUlongUID)),
        })];

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidBallLotteryReq)]
    public async Task<GamePacket[]> OnBallLotteryReq(GamePacket request)
    {
        var draw = pbCSBallLotteryReq.Parser.ParseFrom(request.PkgData);
        var role = roles.Require(request.Uid);
        var uid = role.GameUlongUID;
        await gate.WaitAsync();
        try
        {
            var states = await repository.LoadStatesAsync(uid);
            var pool = FindPool(draw.AwardPoolId);
            var prize = gameData.BallLotteryAward.Find(draw.AwardId);
            var scheme = prize is null ? null : gameData.BallLotteryProgressScheme.Find(prize.AwardProgressScheme);
            var refusal = pool is null ? PB_ENUM_RES_ERROR_CODE.PbErrBallLotteryPoolNotOpen
                : !pool.Prizes.Contains(draw.AwardId) ? PB_ENUM_RES_ERROR_CODE.PbErrBallLotteryPoolRefresh
                : prize is null || scheme is null ? PB_ENUM_RES_ERROR_CODE.PbErrBallLotteryGetConfFail
                : BuildPrize(states, draw.AwardId).AwardState == PrizeWon ? PB_ENUM_RES_ERROR_CODE.PbErrBallLotteryAwardHasReceived
                : draw.BallType == FreeBall ? FindGift() is null ? PB_ENUM_RES_ERROR_CODE.PbErrBallLotteryBallCanNotUse : PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc
                : draw.BallType != TimedBall || draw.BallIndex is < 1 or > BallCount || ReadyTime(states, draw.BallIndex) > 0 ? PB_ENUM_RES_ERROR_CODE.PbErrBallLotteryBallCanNotUse
                : PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
            var reply = new ReplyList(request);
            if (refusal == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc)
            {
                var before = CountToday(states, PrizeKey(draw.AwardId));
                var added = RollPoints(scheme!);
                var points = Math.Min(before + added, scheme!.NeedProgress);
                var ballCoin = draw.BallType == FreeBall ? FindGift()!.SpecialResID : 0;
                if (points >= scheme.NeedProgress)
                {
                    refusal = await GiveAsync(role, prize!, ballCoin, reply);         // first: if this fails, no ball is used
                }
                else if (ballCoin != 0)
                {
                    refusal = await PayAsync(role, ballCoin, reply);
                }

                if (refusal == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc)
                {
                    await StartTodayAsync(uid, states, PrizeKey(draw.AwardId));
                    await repository.AddDoneCountAsync(uid, PrizeKey(draw.AwardId), points - before);
                    var ready = ballCoin != 0 ? 0 : Now + Cooldown;
                    if (ballCoin == 0)
                    {
                        await repository.SaveNotifyAsync(uid, -(BallKeys + draw.BallIndex), (int)ready);
                    }

                    logger.LogInformation("Uid {Uid} delivers ball {Ball} to prize {AwardId}: +{Added}, {Points}/{Need}", request.Uid, draw.BallIndex, draw.AwardId, added, points, scheme.NeedProgress);
                    reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidBallLotteryRsp, new pbSCBallLotteryRsp
                    {
                        ResultInfo = new pbResultInfo(),
                        AwardPoolId = draw.AwardPoolId,
                        BallIndex = draw.BallIndex,
                        BallInfo = BuildBall(ready),
                        AwardId = draw.AwardId,
                        AddAwardProgress = added,
                        AwardInfo = new pbCOMDT_BALL_LOTTERY_ONE_AWARD_INFO { AwardId = draw.AwardId, AwardProgress = points, AwardState = points >= scheme.NeedProgress ? PrizeWon : 0 },
                        BallType = draw.BallType,
                    });
                    return reply.ToArray();
                }
            }

            logger.LogInformation("Uid {Uid} delivers ball {Ball} to prize {AwardId}: {Result}", request.Uid, draw.BallIndex, draw.AwardId, refusal);
            return [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidBallLotteryRsp, new pbSCBallLotteryRsp { ResultInfo = Result(refusal), AwardPoolId = draw.AwardPoolId, BallIndex = draw.BallIndex, AwardId = draw.AwardId })];
        }
        finally
        {
            gate.Release();
        }
    }

    private pbActivity_Base? FindGift()
    {
        var cfgTime = UTCTimeUtil.ServerTime2CfgTime(clock.GetUtcNow());
        return gameData.ActivityBase.Rows.FirstOrDefault(row => row.ActivityType == GiftActivityType && UTCTimeUtil.IsInTime(row.ValidStartTime, row.ValidEndTime, cfgTime));
    }

    // Counts from earlier runs of the event (the calendar goes round) are over.
    private int GiftCount(pbActivity_Base gift, IReadOnlyDictionary<int, ActivityExchangeState> states)
    {
        var daysIn = (int)(Now / 86400 - UTCTimeUtil.CfgTime2ServerUnixTime(gift.ValidStartTime) / 86400);
        return states.TryGetValue(-GiftKey, out var state) && state.Notify >= Today - daysIn ? state.DoneCount : 0;
    }

    private static int GiftStatus(int count, IReadOnlyDictionary<int, ActivityExchangeState> states) =>
        count >= GiftLimit || (states.TryGetValue(-GiftKey, out var state) && state.Notify == Today) ? GiftTaken : GiftOpen;

    [PacketHandler(eNetEventServerType.LobbyServer, GiftStatusReq)]
    public async Task<GamePacket[]> OnGiftStatusReq(GamePacket request)
    {
        if (FindGift() is not { } gift)
        {
            return [request.Reply(GiftStatusRsp, new pbSCSecondAnniversaryGiftStatusRsp { ResultInfo = new pbResultInfo() })];
        }

        var states = await repository.LoadStatesAsync(roles.Require(request.Uid).GameUlongUID);
        var count = GiftCount(gift, states);
        return
        [
            request.Reply(GiftNtf, new pbCSNewSecondAnniversaryGiftNtf { ActivityID = gift.ActivityID, Status = GiftStatus(count, states) }),
            request.Reply(GiftStatusRsp, new pbSCSecondAnniversaryGiftStatusRsp { ResultInfo = new pbResultInfo(), CurrNum = count }),
        ];
    }

    [PacketHandler(eNetEventServerType.LobbyServer, GiftReq)]
    public async Task<GamePacket[]> OnGiftReq(GamePacket request)
    {
        var role = roles.Require(request.Uid);
        var uid = role.GameUlongUID;
        await gate.WaitAsync();
        try
        {
            var states = await repository.LoadStatesAsync(uid);
            var gift = FindGift();
            var count = gift is null ? 0 : GiftCount(gift, states);
            var result = gift is null ? PB_ENUM_RES_ERROR_CODE.PbErrActivityNotExit
                : GiftStatus(count, states) == GiftTaken ? PB_ENUM_RES_ERROR_CODE.PbErrRewardAlreadyReceived
                : PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
            var reply = new ReplyList(request);
            if (result == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc && activities.PlanResourceGrant(role, gift!.SpecialResID, GiftBalls, Now) is { } grant)
            {
                await repository.AddDoneCountAsync(uid, -GiftKey, count - (states.GetValueOrDefault(-GiftKey)?.DoneCount ?? 0));
                var commit = await repository.CommitAsync(uid, new ActivityExchangeTrade(-GiftKey, GiftBalls, GiftLimit, grant.Change, grant, null, null, Now));
                result = commit.Result;
                if (commit.Wallet is not null)
                {
                    await repository.SaveNotifyAsync(uid, -GiftKey, Today);
                    count = commit.DoneCount;
                    await AddNoticesAsync(role, grant, grant.Change, commit, PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonActivityexchange, reply);
                }
            }

            logger.LogInformation("Uid {Uid} collects free prize machine balls: {Result}, {Count} so far", request.Uid, result, count);
            reply.Add(GiftRsp, new pbSCGetSecondAnniversaryGiftRsp { ResultInfo = Result(result), Status = GiftTaken, CurrNum = count });
            return reply.ToArray();
        }
        finally
        {
            gate.Release();
        }
    }

    private async Task AddNoticesAsync(LMNRoleInfo role, ActivityTaskGrant grant, BagChange change, ActivityExchangeCommit commit, PB_ENUM_ENM_RESOURCE_CHG_REASON reason, ReplyList reply)
    {
        reply.AddRange(await rewardNotices.BuildAsync(role, new ActivityRewardGroup(
            commit.Wallet!,
            [.. change.CoinGrants.Keys.Concat(change.CoinCosts.Keys).Distinct()],
            commit.BeforeCoinNums.Where(coin => CoinID.IsSpecialCoin(coin.Key)).ToDictionary(),
            commit.ChangedItems,
            grant.PokemonIds,
            grant.Awards) { Items = grant.Items }));
        if (grant.Awards.Count > 0)
        {
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidResourcesAwardNotify, new pbSCResourcesAwardNotify { ResultInfo = new pbResultInfo(), AwardReason = (int)reason, ResourcesList = { grant.Awards } });
        }
    }

    private async Task<PB_ENUM_RES_ERROR_CODE> PayAsync(LMNRoleInfo role, int ballCoin, ReplyList reply)
    {
        var change = new BagChange { CoinCosts = new Dictionary<int, long> { [ballCoin] = 1 } };
        var commit = await repository.CommitAsync(role.GameUlongUID, new ActivityExchangeTrade(-FreeKey, 1, int.MaxValue, change, NoGrant, null, null, Now));
        if (commit.Wallet is null)
        {
            return PB_ENUM_RES_ERROR_CODE.PbErrBallLotteryBallCanNotUse;
        }

        await AddNoticesAsync(role, NoGrant, change, commit, PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonBallLotteryLimitBall, reply);
        return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
    }

    private async Task<PB_ENUM_RES_ERROR_CODE> GiveAsync(LMNRoleInfo role, pbBallLotteryAward prize, int ballCoin, ReplyList reply)
    {
        var reason = ballCoin == 0 ? PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonBallLottery : PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonBallLotteryLimitBall;
        if (activities.PlanResourceGrant(role, prize.AwardResID, prize.AwardResNum, Now) is not { } grant)
        {
            logger.LogWarning("Prize {AwardId} of the prize machine cannot be given: resource {ResId} has no grant path", prize.AwardID, prize.AwardResID);
            return PB_ENUM_RES_ERROR_CODE.PbErrBallLotteryGetConfFail;
        }

        var change = ballCoin == 0 ? grant.Change : grant.Change with { CoinCosts = new Dictionary<int, long> { [ballCoin] = 1 } };
        var commit = await repository.CommitAsync(role.GameUlongUID, new ActivityExchangeTrade(WonKey(prize.AwardID), 1, int.MaxValue, change, grant, null, null, Now));
        if (commit.Wallet is null)
        {
            return commit.Result;
        }

        await repository.SaveNotifyAsync(role.GameUlongUID, WonKey(prize.AwardID), Today);
        ActivityManager.GrantToRole(role, grant, Now, reason);
        await AddNoticesAsync(role, grant, change, commit, reason, reply);
        return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidBallLotteryCouponsAccelerateReq)]
    public async Task<GamePacket[]> OnCouponsAccelerateReq(GamePacket request)
    {
        var ball = pbCSBallLotteryCouponsAccelerateReq.Parser.ParseFrom(request.PkgData).BallIndex;
        var role = roles.Require(request.Uid);
        var uid = role.GameUlongUID;
        await gate.WaitAsync();
        try
        {
            var states = await repository.LoadStatesAsync(uid);
            var left = ball is < 1 or > BallCount ? 0 : ReadyTime(states, ball) - Now;
            var perGem = Setting(PB_ENUM_RES_RESGLOBAL.PbResglobalBallLotteryCostCouponsBallCd) * 60;      // minutes of cooling one gem buys
            var cost = (int)((left + perGem - 1) / perGem);
            var result = left <= 0 ? PB_ENUM_RES_ERROR_CODE.PbErrBallLotteryNotNeedAccelerate
                : CoolingsLeft(states) == 0 || CountToday(states, -GemKey) + cost > GemLimit
                    ? PB_ENUM_RES_ERROR_CODE.PbErrBallLotteryCouponsAccelerateLimit
                    : PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
            var reply = new ReplyList(request);
            if (result == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc)
            {
                await StartTodayAsync(uid, states, -GemKey);
                await StartTodayAsync(uid, states, -CoolKey);
                var flow = CouponsFlow.Spend(cost, clock.GetUtcNow(), GemSystemType, new pbCOMDT_COUPONS_FLOW_EXTRA_INFO_UNION());
                var commit = await repository.CommitAsync(uid, new ActivityExchangeTrade(
                    -GemKey, cost, GemLimit, new BagChange { CoinCosts = new Dictionary<int, long> { [CoinID.Coupons] = cost } }, NoGrant, null, flow, Now));
                if (commit.Wallet is { } wallet)
                {
                    await repository.AddDoneCountAsync(uid, -CoolKey, 1);
                    await repository.SaveNotifyAsync(uid, -(BallKeys + ball), 0);
                    states = await repository.LoadStatesAsync(uid);
                    foreach (var push in wallet.BuildCoinValPushes([CoinID.Coupons]))
                    {
                        reply.AddRange([push]);
                    }
                }
                else
                {
                    result = PB_ENUM_RES_ERROR_CODE.PbErrBallLotteryCouponsNotEnough;
                }
            }

            logger.LogInformation("Uid {Uid} cools ball {Ball} for {Cost} gems: {Result}", request.Uid, ball, cost, result);
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidBallLotteryCouponsAccelerateRsp, new pbSCBallLotteryCouponsAccelerateRsp
            {
                ResultInfo = Result(result),
                BallIndex = ball,
                BallInfo = BuildBall(ball is < 1 or > BallCount ? 0 : ReadyTime(states, ball)),
                CouponsAccelerateCnt = CoolingsLeft(states),
                CostCoupons = result == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc ? cost : 0,
                TotalCouponsCostNum = CountToday(states, -GemKey),
                TotalCouponsCostLimit = GemLimit,
            });
            return reply.ToArray();
        }
        finally
        {
            gate.Release();
        }
    }
}
