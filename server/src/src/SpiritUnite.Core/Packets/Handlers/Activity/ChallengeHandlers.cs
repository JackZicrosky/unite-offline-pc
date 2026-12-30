using Microsoft.Extensions.Logging;
using SpiritUnite.Databin;
using SpiritUnite.Game.Activity;
using SpiritUnite.Game.Role;
using SpiritUnite.Game.Wallet;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Packets.Handlers.Activity;

// Old events around missions: Solo Challenge (100 prizes for points), Dragon Dustup (two Pokemon a week), the petal
// puzzle, Team Up & Rank Up, Lechonk's daily visit, the daily gift box, prize boxes and the lucky tickets.
public sealed class ChallengeHandlers(
    MiniGames games,
    MiniGameTasks extraTasks,
    ActivityManager activities,
    RoleInfoStore roles,
    GameData gameData,
    ILogger<ChallengeHandlers> logger)
{
    private const int NotReached = 0, CanClaim = 1, Claimed = 2;

    private static bool Failed(PB_ENUM_RES_ERROR_CODE result) => result != PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;

    private delegate Task<PB_ENUM_RES_ERROR_CODE> Change(LMNRoleInfo role, ScheduledActivity activity, MiniGameNumbers numbers, ReplyList reply);

    private async Task<GamePacket[]> ChangeAsync(GamePacket request, PB_ENUM_RES_ACTIVITY_TYPE type, int activityID, string what, Change change, Func<ReplyList, LMNRoleInfo, ScheduledActivity?, pbResultInfo, Task> answer)
    {
        var role = roles.Require(request.Uid);
        var reply = new ReplyList(request);
        await games.Gate.WaitAsync();
        try
        {
            var activity = games.Open(type, activityID);
            var result = PB_ENUM_RES_ERROR_CODE.PbErrActivityNotExit;
            if (activity is not null)
            {
                var numbers = await games.LoadAsync(role.GameUlongUID, activity.Row.ActivityID);
                result = await change(role, activity, numbers, reply);
                if (!Failed(result))
                {
                    await games.SaveAsync(role.GameUlongUID, activity.Row.ActivityID, numbers);
                }
            }

            logger.LogInformation("Uid {Uid}, event {ActivityID}: {What}: {Result}", request.Uid, activity?.Row.ActivityID ?? activityID, what, result);
            await answer(reply, role, activity, MiniGames.Result(result));
            return reply.ToArray();
        }
        finally
        {
            games.Gate.Release();
        }
    }

    private pbTask_Base[] Group(int groupID) => [.. gameData.TaskBase.Rows.Where(task => task.GroupID == groupID)];

    // ---- Solo Challenge
    private const PB_ENUM_RES_ACTIVITY_TYPE Solo = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeFallingSkyTrainer;
    private const int SoloDone = MiniGameTasks.ChallengeDoneSlot, SoloPrize = 100;

    private pbHeavenTrainActivityReward[] SoloPrizes(int activityID) => [.. gameData.HeavenTrainActivityReward.Rows.Where(row => row.ActivityID == activityID).OrderBy(row => row.Seq)];

    private async Task<pbCOMDT_HEAVEN_TRAINER_ACTIVITY_INFO> BuildSoloAsync(LMNRoleInfo role, ScheduledActivity activity, ReplyList reply)
    {
        var id = activity.Row.ActivityID;
        var numbers = await games.LoadAsync(role.GameUlongUID, id);
        int[] challenge = [.. Group(activity.Row.ActivityParam).Select(task => task.TaskID)];
        var done = (await activities.BuildTaskInfoListAsync(role, challenge)).Count(task => task.Status == (int)PB_ENUM_ENM_TASKSTATUS.PbEnmTaskstatusRewarded);
        var points = await games.BalanceAsync(role.GameUlongUID, activity.Row.SpecialResID);
        var info = new pbCOMDT_HEAVEN_TRAINER_ACTIVITY_INFO
        {
            ChallengeTask = new pbCOMDT_HEAVEN_TRAINER_ACTIVITY_TASK { TaskList = { challenge } },
            ChallengeTaskCompleteNum = done,
            DailyRandomTask = new pbCOMDT_HEAVEN_TRAINER_ACTIVITY_TASK(),
            RewardInfo = new pbCOMDT_HEAVEN_TRAINER_ACTIVITY_REWARD_LIST
            {
                RewardList =
                {
                    SoloPrizes(id).Where(prize => prize.ScoreNum <= points)
                        .Select(prize => new pbCOMDT_HEAVEN_TRAINER_ACTIVITY_REWARD_INFO { RewardSeq = prize.Seq, RewardStatus = numbers[SoloPrize + prize.Seq] }),
                },
            },
        };
        if (done < challenge.Length)
        {
            return info;
        }

        if (numbers[SoloDone] == 0)
        {
            numbers[SoloDone] = (int)games.Now.ToUnixTimeSeconds();
            await games.SaveAsync(role.GameUlongUID, id, numbers);
        }

        info.ChallengeTaskCompleteTime = numbers[SoloDone];
        if (extraTasks.FindDailyRandom(role.GameUlongUID, id, games.Now) is { } random)
        {
            info.DailyRandomTask.TaskList.Add(random.TaskID);
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidUpdateTaskInfoNtf, new pbSCUpdateTaskInfoNtf { TaskInfoList = { await activities.BuildTaskInfoListAsync(role, [random.TaskID]) } });
        }

        return info;
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidHeavenTrainerActivityInfoReq)]
    public Task<GamePacket[]> OnSoloInfoReq(GamePacket request) =>
        ChangeAsync(request, Solo, pbCSHeavenTrainerActivityInfoReq.Parser.ParseFrom(request.PkgData).ActivityID, "looks at the Solo Challenge", Nothing, async (reply, role, activity, result) =>
        {
            var info = activity is null ? new pbCOMDT_HEAVEN_TRAINER_ACTIVITY_INFO() : await BuildSoloAsync(role, activity, reply);
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidHeavenTrainerActivityInfoRsp, new pbSCHeavenTrainerActivityInfoRsp
            {
                ResultInfo = result,
                HeavenTrainActivityInfo = info,
                ChallengeTaskTotalNum = info.ChallengeTask?.TaskList.Count ?? 0,
            });
        });

    private static Task<PB_ENUM_RES_ERROR_CODE> Nothing(LMNRoleInfo role, ScheduledActivity activity, MiniGameNumbers numbers, ReplyList reply) => Task.FromResult(PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc);

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidHeavenTrainerActivityGetRewardReq)]
    public Task<GamePacket[]> OnSoloRewardReq(GamePacket request)
    {
        var message = pbCSHeavenTrainerActivityGetRewardReq.Parser.ParseFrom(request.PkgData);
        return ChangeAsync(request, Solo, message.ActivityID, message.ReceiveRewardType == 0 ? $"claims Solo Challenge prize {message.RewardSeq}" : "claims all Solo Challenge prizes", async (role, activity, numbers, reply) =>
        {
            var points = await games.BalanceAsync(role.GameUlongUID, activity.Row.SpecialResID);
            pbHeavenTrainActivityReward[] wanted = [.. SoloPrizes(activity.Row.ActivityID).Where(prize => message.ReceiveRewardType != 0 || prize.Seq == message.RewardSeq)];
            pbHeavenTrainActivityReward[] due = [.. wanted.Where(prize => prize.ScoreNum <= points && numbers[SoloPrize + prize.Seq] == 0)];
            if (due.Length == 0)
            {
                return wanted.Any(prize => prize.ScoreNum <= points) ? PB_ENUM_RES_ERROR_CODE.PbErrHeavenTrainActivityRewardAlreadyReceived : PB_ENUM_RES_ERROR_CODE.PbErrHeavenTrainActivityRewardScoreNotEnough;
            }

            var result = await games.TradeAsync(role, activity.Row.ActivityID, due.Select(prize => prize.RewardDropID), PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonHeavenTrainerActivityReward, reply);
            foreach (var prize in Failed(result) ? [] : due)
            {
                numbers[SoloPrize + prize.Seq] = 1;
            }

            return result;
        }, async (reply, role, activity, result) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidHeavenTrainerActivityGetRewardRsp, new pbSCHeavenTrainerActivityGetRewardRsp
        {
            ResultInfo = result,
            HeavenTrainActivityInfo = activity is null ? new pbCOMDT_HEAVEN_TRAINER_ACTIVITY_INFO() : await BuildSoloAsync(role, activity, reply),
        }));
    }

    // ---- Dragon Dustup: two Pokemon for every week, each with its own missions
    private const PB_ENUM_RES_ACTIVITY_TYPE Dustup = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypePeriodChallenge;
    private const int DustupPick = 10;                                      // + 10 * period + place

    private async Task<pbCOMDT_PERIOD_CHALLENGE_ACTIVITY_INFO> BuildDustupAsync(LMNRoleInfo role, ScheduledActivity? activity)
    {
        var info = new pbCOMDT_PERIOD_CHALLENGE_ACTIVITY_INFO { PokemonList = new pbCOMDT_PERIOD_CHALLENGE_ACTIVITY_PKM_LIST() };
        if (activity is null || gameData.PeriodChallengeOption.Find(activity.Row.ActivityID) is not { } option)
        {
            return info;
        }

        var numbers = await games.LoadAsync(role.GameUlongUID, activity.Row.ActivityID);
        info.CurrPeriodID = Math.Clamp((games.DayOf(activity) - 1) / option.PeriodDay + 1, 1, option.MaxPeriod);
        for (var period = 1; period <= info.CurrPeriodID; period++)
        {
            for (var place = 0; place < option.PeriodPokemonNum; place++)
            {
                if (numbers[DustupPick + 10 * period + place] is not 0 and var pokemon)
                {
                    info.PokemonList.HeroList.Add(new pbCOMDT_PERIOD_CHALLENGE_ACTIVITY_PKM_INFO { PokemonID = pokemon, PeriodID = period });
                }
            }

            if (info.UnSelectPeriodID == 0 && numbers[DustupPick + 10 * period] == 0)
            {
                info.UnSelectPeriodID = period;
            }
        }

        return info;
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPeriodChallengeActivityStatusReq)]
    public Task<GamePacket[]> OnDustupStatusReq(GamePacket request) =>
        ChangeAsync(request, Dustup, pbCSPeriodChallengeActivityStatusReq.Parser.ParseFrom(request.PkgData).ActivityID, "looks at the Dragon Dustup", Nothing, async (reply, role, activity, result) =>
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPeriodChallengeActivityStatusRsp, new pbSCPeriodChallengeActivityStatusRsp { ResultInfo = result, ActivityInfo = await BuildDustupAsync(role, activity) }));

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPeriodChallengeActivitySelectReq)]
    public Task<GamePacket[]> OnDustupSelectReq(GamePacket request)
    {
        var message = pbCSPeriodChallengeActivitySelectReq.Parser.ParseFrom(request.PkgData);
        int[] picks = [.. (message.PokemonList?.PokemonList ?? []).Where(pokemon => pokemon != 0).Distinct()];
        return ChangeAsync(request, Dustup, message.ActivityID, $"picks [{string.Join(", ", picks)}] for week {message.PeriodID}", async (role, activity, numbers, _) =>
        {
            var info = await BuildDustupAsync(role, activity);
            var option = gameData.PeriodChallengeOption.Find(activity.Row.ActivityID)!;
            var period = message.PeriodID == 0 ? info.UnSelectPeriodID : message.PeriodID;
            pbPeriodChallengeHero[] heroes = [.. gameData.PeriodChallengeHero.Rows.Where(row => row.ActivityID == activity.Row.ActivityID)];
            var left = heroes.Length - info.PokemonList.HeroList.Count;     // five Pokemon for three weeks: the last week has one
            if (period < 1 || period > info.CurrPeriodID)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrPeriodChallengeActivityDateEarly;
            }

            if (picks.Length != Math.Min(option.PeriodPokemonNum, left) || picks.Any(pick => heroes.All(hero => hero.PokemonID != pick)))
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrPeriodChallengeActivityInvalidSelectNum;
            }

            if (numbers[DustupPick + 10 * period] != 0 || info.PokemonList.HeroList.Any(hero => picks.Contains(hero.PokemonID)))
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrPeriodChallengeActivityPkmAlreadySelected;
            }

            for (var place = 0; place < picks.Length; place++)
            {
                numbers[DustupPick + 10 * period + place] = picks[place];
            }

            return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
        }, async (reply, role, activity, result) =>
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPeriodChallengeActivitySelectRsp, new pbSCPeriodChallengeActivitySelectRsp { ResultInfo = result, ActivityInfo = await BuildDustupAsync(role, activity) }));
    }

    // ---- The petal puzzle: a hundred petals of each of the four colours restore the Aeos petal, for a Unite license
    private const PB_ENUM_RES_ACTIVITY_TYPE Petal = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypePetal;
    private const int PetalDone = 1, PetalSeen = 10, PetalFirstItem = 1002010070, PetalColours = 4, PetalsNeeded = 100, PetalPrice = 3, PetalPrize = 130025;

    private async Task<pbCOMDT_ACTIVITY_PETAL_VIEW_INFO> BuildPetalsAsync(LMNRoleInfo role, ScheduledActivity activity)
    {
        var numbers = await games.LoadAsync(role.GameUlongUID, activity.Row.ActivityID);
        pbActivityMultiStage[] stages = [.. gameData.ActivityMultiStage.Rows.Where(row => row.ActivityID == activity.Row.ActivityID).OrderBy(row => row.StageID)];
        var tasks = (await activities.BuildTaskInfoListAsync(role, [.. stages.SelectMany(row => Group(row.GroupID)).Select(task => task.TaskID)])).ToDictionary(task => task.TaskId);
        var stage = 1;                                                      // the next one opens on its day, once enough missions of the one before are done
        while (stage < stages.Length && ActivitySchedule.ParseConfigTime(stages[stage].ValidStartTime) <= games.Now
            && Group(stages[stage - 1].GroupID).Count(task => tasks.GetValueOrDefault(task.TaskID)?.Status >= (int)PB_ENUM_ENM_TASKSTATUS.PbEnmTaskstatusComplete) >= stages[stage].NextStageCond)
        {
            stage++;
        }

        var info = new pbCOMDT_ACTIVITY_PETAL_VIEW_INFO { RewardStatus = numbers[PetalDone], StageID = stage, PetalList = new pbCOMDT_ACTIVITY_PETAL_ITEM_LIST() };
        foreach (var item in Enumerable.Range(PetalFirstItem, PetalColours))
        {
            info.PetalList.PetalList.Add(new pbCOMDT_ACTIVITY_PETAL_ITEM_INFO
            {
                ItemID = item,
                StageID = stage,
                TaskList = new pbCOMDT_ACTIVITY_PETAL_TASK_LIST
                {
                    TaskList = { stages.Take(stage).SelectMany(row => Group(row.GroupID)).Where(task => gameData.DropStatic.Rows.Any(drop => drop.SDropID == task.SDropID && drop.ResID == item)).Select(task => task.TaskID) },
                },
                NewTag = numbers[PetalSeen + item - PetalFirstItem] < stage ? 1 : 0,
            });
        }

        return info;
    }

    // All four full: the prize, once.
    private async Task CheckPetalsAsync(LMNRoleInfo role, ScheduledActivity activity, MiniGameNumbers numbers, ReplyList reply)
    {
        if (numbers[PetalDone] != 0)
        {
            return;
        }

        foreach (var item in Enumerable.Range(PetalFirstItem, PetalColours))
        {
            if (await games.BalanceAsync(role.GameUlongUID, item) < PetalsNeeded)
            {
                return;
            }
        }

        if (!Failed(await games.TradeAsync(role, activity.Row.ActivityID, [PetalPrize], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonPetalReward, reply)))
        {
            numbers[PetalDone] = 1;
        }
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPetalActivityStatusReq)]
    public Task<GamePacket[]> OnPetalStatusReq(GamePacket request) =>
        ChangeAsync(request, Petal, pbCSPetalActivityStatusReq.Parser.ParseFrom(request.PkgData).ActivityID, "looks at the petals", async (role, activity, numbers, reply) =>
        {
            await CheckPetalsAsync(role, activity, numbers, reply);
            return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
        }, async (reply, role, activity, result) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPetalActivityStatusRsp, new pbSCPetalActivityStatusRsp
        {
            ResultInfo = result,
            ViewInfo = activity is null ? new pbCOMDT_ACTIVITY_PETAL_VIEW_INFO() : await BuildPetalsAsync(role, activity),
        }));

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPetalActivityBuyResReq)]
    public Task<GamePacket[]> OnPetalBuyReq(GamePacket request)
    {
        var message = pbCSPetalActivityBuyResReq.Parser.ParseFrom(request.PkgData);
        var petals = (message.ResList?.ResListInfo ?? []).Where(res => res.ResCnt > 0).GroupBy(res => res.ResID).Select(res => (ResID: res.Key, ResNum: res.Sum(one => one.ResCnt))).ToArray();
        return ChangeAsync(request, Petal, message.ActivityID, $"buys {petals.Sum(petal => petal.ResNum)} petals", async (role, activity, numbers, reply) =>
        {
            foreach (var (resID, resNum) in petals)
            {
                if (resID is < PetalFirstItem or >= PetalFirstItem + PetalColours || await games.BalanceAsync(role.GameUlongUID, resID) + resNum > PetalsNeeded)
                {
                    return PB_ENUM_RES_ERROR_CODE.PbErrPetalGetBuyLimit;
                }
            }

            if (petals.Length == 0)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrPetalGetBuyInfoFailed;
            }

            var result = await games.TradeAsync(role, activity.Row.ActivityID, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonPetalItem, reply, CoinID.Coupons, PetalPrice * petals.Sum(petal => petal.ResNum), petals);
            if (!Failed(result))
            {
                await CheckPetalsAsync(role, activity, numbers, reply);
            }

            return result;
        }, (reply, _, _, result) =>
        {
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPetalActivityBuyResRsp, new pbSCPetalActivityBuyResRsp { ResultInfo = result });
            return Task.CompletedTask;
        });
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPetalActivityClearRedDotReq)]
    public Task<GamePacket[]> OnPetalClearReq(GamePacket request)
    {
        var message = pbCSPetalActivityClearRedDotReq.Parser.ParseFrom(request.PkgData);
        return ChangeAsync(request, Petal, message.ActivityID, "has seen a petal's missions", async (role, activity, numbers, _) =>
        {
            if (message.PetalItemID is >= PetalFirstItem and < PetalFirstItem + PetalColours)
            {
                numbers[PetalSeen + message.PetalItemID - PetalFirstItem] = (await BuildPetalsAsync(role, activity)).StageID;
            }

            return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
        }, async (reply, role, activity, result) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPetalActivityClearRedDotRsp, new pbSCPetalActivityClearRedDotRsp
        {
            ResultInfo = result,
            ViewInfo = activity is null ? new pbCOMDT_ACTIVITY_PETAL_VIEW_INFO() : await BuildPetalsAsync(role, activity),
        }));
    }

    // ---- Team Up & Rank Up: extra ranked points for playing with friends; the page shows how many are left today
    private const PB_ENUM_RES_ACTIVITY_TYPE TeamUp = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypePlayTogetherBuff;
    private const int TeamUpDay = 1, TeamUpUsed = 2;

    public static int TeamUpTimes(GameData gameData) => gameData.GetGlobalIntData(PB_ENUM_RES_RESGLOBAL.PbResglobalPlayTogetherBuffCount);

    /// <summary>How many of today's bonuses are used up; all of them outside the event.</summary>
    public static async Task<int> TeamUpUsedAsync(MiniGames games, ulong uid)
    {
        if (games.Open(TeamUp) is not { } activity)
        {
            return int.MaxValue;
        }

        var numbers = await games.LoadAsync(uid, activity.Row.ActivityID);
        return numbers[TeamUpDay] == MiniGames.Today ? numbers[TeamUpUsed] : 0;
    }

    /// <summary>A ranked match was played: the bots of the team stand in for the friends.</summary>
    public static async Task CountTeamUpAsync(MiniGames games, GameData gameData, ulong uid)
    {
        if (games.Open(TeamUp) is { } activity && await TeamUpUsedAsync(games, uid) is var used && used < TeamUpTimes(gameData))
        {
            var numbers = await games.LoadAsync(uid, activity.Row.ActivityID);
            (numbers[TeamUpDay], numbers[TeamUpUsed]) = (MiniGames.Today, used + 1);
            await games.SaveAsync(uid, activity.Row.ActivityID, numbers);
        }
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPlayTogetherActivityInfoReq)]
    public async Task<GamePacket[]> OnTeamUpInfoReq(GamePacket request) =>
        [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidPlayTogetherActivityInfoRsp, new pbSCPlayTogetherActivityInfoRsp
        {
            ResultInfo = MiniGames.Result(),
            BuffCnt = Math.Min(await TeamUpUsedAsync(games, request.Uid), TeamUpTimes(gameData)),
            TotalBuffCnt = TeamUpTimes(gameData),
            ResetCntTime = (int)new DateTimeOffset(games.Now.UtcDateTime.Date.AddDays(1), TimeSpan.Zero).ToUnixTimeSeconds(),
        })];

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPlayTogetherActivityFirstOpenReq)]
    public GamePacket[] OnTeamUpFirstOpenReq(GamePacket request) =>
        [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidPlayTogetherActivityFirstOpenRsp, new pbSCPlayTogetherActivityFirstOpenRsp { ResultInfo = MiniGames.Result() })];

    // ---- Lechonk: a prize a day, five in all
    private const PB_ENUM_RES_ACTIVITY_TYPE Lechonk = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeLechonk;
    private const int LechonkDay = 1, LechonkCount = 2;
    private static readonly int[] LechonkPrizes = [92103, 92104, 92105, 92106, 92107];

    private static (int Stage, int Status) LechonkState(MiniGameNumbers numbers) =>
        numbers[LechonkCount] >= LechonkPrizes.Length ? (LechonkPrizes.Length, Claimed)
        : numbers[LechonkDay] == MiniGames.Today ? (numbers[LechonkCount], Claimed) : (numbers[LechonkCount] + 1, CanClaim);

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidLechonkActivityStatusReq)]
    public Task<GamePacket[]> OnLechonkStatusReq(GamePacket request) =>
        ChangeAsync(request, Lechonk, pbCSLechonkActivityStatusReq.Parser.ParseFrom(request.PkgData).ActivityID, "visits Lechonk", Nothing, async (reply, role, activity, result) =>
        {
            var (stage, status) = activity is null ? (0, NotReached) : LechonkState(await games.LoadAsync(role.GameUlongUID, activity.Row.ActivityID));
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidLechonkActivityStatusRsp, new pbSCLechonkActivityStatusRsp { ResultInfo = result, Stage = stage, RewardStatus = status });
        });

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidLechonkActivityAwardReq)]
    public Task<GamePacket[]> OnLechonkAwardReq(GamePacket request) =>
        ChangeAsync(request, Lechonk, pbCSLechonkActivityAwardReq.Parser.ParseFrom(request.PkgData).ActivityID, "claims Lechonk's prize", async (role, activity, numbers, reply) =>
        {
            var (stage, status) = LechonkState(numbers);
            if (status != CanClaim)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrLechonkAlreadyReceiveAward;
            }

            (numbers[LechonkDay], numbers[LechonkCount]) = (MiniGames.Today, stage);
            return await games.TradeAsync(role, activity.Row.ActivityID, [LechonkPrizes[stage - 1]], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonLechonkAward, reply);
        }, (reply, _, _, result) =>
        {
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidLechonkActivityAwardRsp, new pbSCLechonkActivityAwardRsp { ResultInfo = result });
            return Task.CompletedTask;
        });

    // ---- The daily gift box: open one of the boxes; the prizes are those of the event's missions (one for every day, others on special days)
    private const PB_ENUM_RES_ACTIVITY_TYPE GiftBox = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeNewyearGiftbox;
    private const int GiftDay = 1, GiftOpened = 10, GiftBoxes = 20, GiftReady = 0, GiftTaken = 2;

    // The Anniversary Present is the same with five boxes and a drop of its own; the day after the fifth all are closed again.
    private const PB_ENUM_RES_ACTIVITY_TYPE LuckyBox = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeLuckyGiftbox;
    private const int LuckyBoxes = 5;

    private PB_ENUM_RES_ACTIVITY_TYPE BoxTypeOf(int activityID) => games.Open(GiftBox, activityID) is null && games.Open(LuckyBox, activityID) is not null ? LuckyBox : GiftBox;

    private static void CloseLuckyBoxes(ScheduledActivity activity, MiniGameNumbers numbers)
    {
        var boxes = Enumerable.Range(GiftOpened + 1, LuckyBoxes);
        if (activity.Row.ActivityType == (int)LuckyBox && numbers[GiftDay] != MiniGames.Today && boxes.All(box => numbers[box] != 0))
        {
            foreach (var box in boxes)
            {
                numbers[box] = 0;
            }
        }
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidDailyGiftBoxInfoReq)]
    public Task<GamePacket[]> OnGiftBoxInfoReq(GamePacket request)
    {
        var activityID = pbCSDailyGiftBoxInfoReq.Parser.ParseFrom(request.PkgData).ActivityID;
        return ChangeAsync(request, BoxTypeOf(activityID), activityID, "looks at the gift boxes", Nothing, async (reply, role, activity, result) =>
        {
            var response = new pbSCDailyGiftBoxInfoRsp { ResultInfo = result, CanGetGift = GiftTaken };
            if (activity is not null)
            {
                var numbers = await games.LoadAsync(role.GameUlongUID, activity.Row.ActivityID);
                CloseLuckyBoxes(activity, numbers);
                response.CanGetGift = numbers[GiftDay] == MiniGames.Today ? GiftTaken : GiftReady;
                response.HasGetItemIndexList.AddRange(Enumerable.Range(1, GiftBoxes).Where(box => numbers[GiftOpened + box] != 0));
            }

            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidDailyGiftBoxInfoRsp, response);
        });
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidDailyGiftBoxGetReq)]
    public Task<GamePacket[]> OnGiftBoxGetReq(GamePacket request)
    {
        var message = pbCSDailyGiftBoxGetReq.Parser.ParseFrom(request.PkgData);
        return ChangeAsync(request, BoxTypeOf(message.ActivityID), message.ActivityID, $"opens gift box {message.GetIndex}", async (role, activity, numbers, reply) =>
        {
            var lucky = activity.Row.ActivityType == (int)LuckyBox;
            CloseLuckyBoxes(activity, numbers);
            if (!numbers.FirstToday(GiftDay) || message.GetIndex < 1 || message.GetIndex > (lucky ? LuckyBoxes : GiftBoxes) || numbers[GiftOpened + message.GetIndex] != 0)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrRewardAlreadyReceived;
            }

            numbers[GiftOpened + message.GetIndex] = 1;
            if (lucky)
            {
                return await games.TradeAsync(role, activity.Row.ActivityID, [gameData.SpecialActivity.Find(activity.Row.ActivityID)?.SDropID ?? 0], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonTaskaward, reply);
            }

            var date = (games.Now.Year * 100 + games.Now.Month) * 100 + games.Now.Day;
            var drops = Group(activity.Row.ActivityParam)
                .Where(task => task.FinishCondition.Where(condition => condition.ID != 0).All(condition => condition.ParamD.Count < 3 || condition.ParamD[0] <= date && date < condition.ParamD[2]))
                .Select(task => task.SDropID);
            return await games.TradeAsync(role, activity.Row.ActivityID, drops, PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonTaskaward, reply);
        }, (reply, _, _, result) =>
        {
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidDailyGiftBoxGetRsp, new pbSCDailyGiftBoxGetRsp { ResultInfo = result });
            return Task.CompletedTask;
        });
    }

    // ---- A new Pokemon's prize box: missions give its tokens, a hundred open a box
    private const PB_ENUM_RES_ACTIVITY_TYPE PrizeBox = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypePokemonNew;
    private const int BoxPrice = 100, BoxOpened = 1;

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPokemonNewActivityActivateReq)]
    public GamePacket[] OnPrizeBoxActivateReq(GamePacket request)
    {
        var activityID = pbCSPokemonNewActivityActivateReq.Parser.ParseFrom(request.PkgData).ActivityID;
        return [request.Reply(PB_ENUM_CS_MSGID_DEF.PbScidPokemonNewActivityActivateRsp, new pbSCPokemonNewActivityActivateRsp { ResultInfo = MiniGames.Result(), ActivityID = activityID, ActivityStatus = games.Open(PrizeBox, activityID) is null ? 0 : 1 })];
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPokemonNewActivityGetRewardReq)]
    public Task<GamePacket[]> OnPrizeBoxOpenReq(GamePacket request) =>
        ChangeAsync(request, PrizeBox, pbCSPokemonNewActivityGetRewardReq.Parser.ParseFrom(request.PkgData).ActivityID, "opens a prize box", async (role, activity, numbers, reply) =>
        {
            numbers[BoxOpened]++;
            var prizes = Enumerable.Range(0, Math.Max(1, activity.Row.Parme.ElementAtOrDefault(1))).SelectMany(_ => games.RollBox(activity.Row.Parme.FirstOrDefault())).ToArray();
            return prizes.Length == 0 ? PB_ENUM_RES_ERROR_CODE.PbErrDropSystemUnValidDropId
                : await games.TradeAsync(role, activity.Row.ActivityID, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonPokemonNewGetBox, reply, activity.Row.SpecialResID, BoxPrice, prizes);
        }, (reply, _, _, result) =>
        {
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPokemonNewActivityGetRewardRsp, new pbSCPokemonNewActivityGetRewardRsp { ResultInfo = result });
            return Task.CompletedTask;
        });

    // ---- World Championships lucky tickets: a ticket for each mission, eight digits, compared from the right with the number that was drawn
    private const PB_ENUM_RES_ACTIVITY_TYPE Tickets = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeWatchandwinbig;
    private const int TicketCoin = 1000000140, TicketCode = 10, TicketLevel = 20, TicketClaimed = 30, TicketPrize = 1, MaxTickets = 9, DrawnStage = 4, LowestLevel = 4;
    private static readonly (int Level, int Chance, int Digits)[] TicketOdds = [(1, 5, 5), (2, 15, 4), (3, 30, 3), (LowestLevel, 50, 0)];

    private int TicketStage(int activityID) =>
        gameData.WatchAndWinBigTime.Rows.Where(row => row.ActivityID == activityID && ActivitySchedule.ParseConfigTime(row.StartTime) <= games.Now).Select(row => row.Statge).DefaultIfEmpty(1).Max() is var stage ? Math.Min(stage, DrawnStage) : 1;

    private pbCOMDT_LUCKGIFT_DETAIL Ticket(int activityID, MiniGameNumbers numbers, int sequence) => new()
    {
        Sequence = sequence,
        LuckCode = numbers[TicketCode + sequence],
        IsAward = numbers[TicketClaimed + sequence],
        RewardStats = TicketStage(activityID) == DrawnStage ? numbers[TicketLevel + sequence] : 0,
    };

    private static int TicketNumber(MiniGameNumbers numbers)
    {
        if (numbers[TicketPrize] == 0)
        {
            numbers[TicketPrize] = Random.Shared.Next(10_000_000, 100_000_000);
        }

        return numbers[TicketPrize];
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidWatchAndWinBigStatusReq)]
    public Task<GamePacket[]> OnTicketStatusReq(GamePacket request)
    {
        var response = new pbSCWatchAndWinBigStatusRsp();
        return ChangeAsync(request, Tickets, 0, "looks at the lucky tickets", async (role, activity, numbers, _) =>
        {
            var id = activity.Row.ActivityID;
            response.CurrentStatus = TicketStage(id);
            response.LuckGiftList.AddRange(Enumerable.Range(1, Math.Min(MaxTickets, await games.BalanceAsync(role.GameUlongUID, TicketCoin))).Select(sequence => Ticket(id, numbers, sequence)));
            response.PrizeCode = response.CurrentStatus == DrawnStage ? TicketNumber(numbers) : 0;
            return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
        }, (reply, _, _, result) =>
        {
            response.ResultInfo = result;
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidWatchAndWinBigStatusRsp, response);
            return Task.CompletedTask;
        });
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidWatchAndWinBigScratchReq)]
    public Task<GamePacket[]> OnTicketScratchReq(GamePacket request)
    {
        var sequence = pbCSWatchAndWinBigScratchReq.Parser.ParseFrom(request.PkgData).Sequence;
        pbCOMDT_LUCKGIFT_DETAIL? ticket = null;
        return ChangeAsync(request, Tickets, 0, $"scratches lucky ticket {sequence}", async (role, activity, numbers, _) =>
        {
            if (sequence is < 1 or > MaxTickets || sequence > await games.BalanceAsync(role.GameUlongUID, TicketCoin))
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrWatchAndWinBigSequence;
            }

            if (numbers[TicketCode + sequence] != 0)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrWatchAndWinBigAlreadyGetRandomCode;
            }

            var drawn = TicketNumber(numbers);
            var pick = Random.Shared.Next(TicketOdds.Sum(odds => odds.Chance));
            var (level, _, digits) = TicketOdds.First(odds => (pick -= odds.Chance) < 0);
            var same = (int)Math.Pow(10, digits);                           // the last digits that agree; the one before them never does
            var other = (drawn / same % 10 + Random.Shared.Next(1, 10)) % 10;
            numbers[TicketCode + sequence] = Random.Shared.Next(10_000_000 / same / 10, 100_000_000 / same / 10) * same * 10 + other * same + drawn % same;
            numbers[TicketLevel + sequence] = level;
            ticket = Ticket(activity.Row.ActivityID, numbers, sequence);
            return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
        }, (reply, _, _, result) =>
        {
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidWatchAndWinBigScratchRsp, new pbSCWatchAndWinBigScratchRsp { ResultInfo = result, LuckGift = ticket ?? new pbCOMDT_LUCKGIFT_DETAIL() });
            return Task.CompletedTask;
        });
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidWatchAndWinBigRewardReq)]
    public Task<GamePacket[]> OnTicketRewardReq(GamePacket request)
    {
        int[] sequences = [.. pbCSWatchAndWinBigRewardReq.Parser.ParseFrom(request.PkgData).SequenceList.Distinct().Where(sequence => sequence is >= 1 and <= MaxTickets)];
        return ChangeAsync(request, Tickets, 0, "claims lucky ticket prizes", async (role, activity, numbers, reply) =>
        {
            if (TicketStage(activity.Row.ActivityID) != DrawnStage)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrWatchAndWinBigNotLottery;
            }

            sequences = [.. sequences.Where(sequence => numbers[TicketLevel + sequence] != 0 && numbers[TicketClaimed + sequence] == 0)];
            if (sequences.Length == 0)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrWatchAndWinBigRepeatReward;
            }

            var drops = sequences.Select(sequence => gameData.WatchAndWinBigReward.Rows.FirstOrDefault(row => row.ActivityID == activity.Row.ActivityID && row.Reward == numbers[TicketLevel + sequence])?.DropID ?? 0).ToArray();
            foreach (var sequence in sequences)
            {
                numbers[TicketClaimed + sequence] = 1;
            }

            return await games.TradeAsync(role, activity.Row.ActivityID, drops, PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonWatchAndWinbigReward, reply);
        }, (reply, _, _, result) =>
        {
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidWatchAndWinBigRewardRsp, new pbSCWatchAndWinBigRewardRsp { ResultInfo = result, SequenceList = { sequences } });
            return Task.CompletedTask;
        });
    }
}
