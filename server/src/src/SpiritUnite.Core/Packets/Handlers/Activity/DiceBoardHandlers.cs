using Microsoft.Extensions.Logging;
using SpiritUnite.Databin;
using SpiritUnite.Game.Activity;
using SpiritUnite.Game.Role;
using SpiritUnite.Game.Wallet;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Packets.Handlers.Activity;

// The dice boards ("progress through the maps"): a die a day, two missions on every tile, prize coins for missions and for every map.
// A map has 17 squares; the last one is also the first of the next map. SpecialResID is the prize coin, Parme[0] the die.
public sealed class DiceBoardHandlers(
    MiniGames games,
    ActivityManager activities,
    RoleInfoStore roles,
    GameData gameData,
    ILogger<DiceBoardHandlers> logger)
{
    private const PB_ENUM_RES_ACTIVITY_TYPE Board = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeMonopoly;
    private const int Position = 1, Laps = 2, Point = 3, Rerolls = 4, NewTask = 5, TaskSlot = MiniGameTasks.BoardTaskSlot, TaskTime = MiniGameTasks.BoardTaskTime;
    private const int DailyDie = 9, FastLaps = 10, FastTasks = 11, BuffSlot = 20, Buffs = 3;       // BuffSlot + 2n: position, + 1: squares
    private const int DieSides = 6, RoadType = 1, LastSquare = 17, SmallScoreChance = 90, Forward = 1;

    private delegate Task<PB_ENUM_RES_ERROR_CODE> Move(LMNRoleInfo role, ScheduledActivity activity, MiniGameNumbers numbers, ReplyList reply);

    // Every request: load the board, do the move, keep the board, answer.
    private async Task<GamePacket[]> PlayAsync(GamePacket request, int activityID, string what, Move move, Action<ReplyList, pbResultInfo, pbCOMDT_ACTIVITY_MONOPOLY_VIEW_INFO, int> answer)
    {
        var role = roles.Require(request.Uid);
        var reply = new ReplyList(request);
        await games.Gate.WaitAsync();
        try
        {
            var result = PB_ENUM_RES_ERROR_CODE.PbErrActivityNotExit;
            var view = new pbCOMDT_ACTIVITY_MONOPOLY_VIEW_INFO();
            if (games.Open(Board, activityID) is { } activity)
            {
                activityID = activity.Row.ActivityID;
                var numbers = await games.LoadAsync(role.GameUlongUID, activityID);
                if (numbers[Position] == 0)
                {
                    numbers[Position] = 1;
                    PlaceBuffs(numbers, avoid: 0);
                }

                result = await move(role, activity, numbers, reply);
                await games.SaveAsync(role.GameUlongUID, activityID, numbers);
                view = await BuildViewAsync(role, activity, numbers);
                logger.LogInformation("Uid {Uid}, dice board {ActivityID}: {What}: {Result}; map {Lap}, square {Position}, die {Point}, missions {One} and {Two}",
                    request.Uid, activityID, what, result, numbers[Laps] + 1, numbers[Position], numbers[Point], numbers[TaskSlot], numbers[TaskSlot + 1]);
            }

            answer(reply, MiniGames.Result(result), view, activityID);
            return reply.ToArray();
        }
        finally
        {
            games.Gate.Release();
        }
    }

    private static int DieItem(ScheduledActivity activity) => activity.Row.Parme.FirstOrDefault();

    private static int Region(MiniGameNumbers numbers) => numbers[Laps] % 2 + 1;

    private static int Node(MiniGameNumbers numbers) => (Region(numbers) - 1) * LastSquare + numbers[Position];

    private async Task<pbCOMDT_ACTIVITY_MONOPOLY_VIEW_INFO> BuildViewAsync(LMNRoleInfo role, ScheduledActivity activity, MiniGameNumbers numbers)
    {
        pbCOMDT_ACTIVITY_MONOPOLY_BUFF_INFO[] buffs =
        [
            .. Enumerable.Range(0, Buffs).Where(i => numbers[BuffSlot + 2 * i] != 0).Select(i => new pbCOMDT_ACTIVITY_MONOPOLY_BUFF_INFO
            {
                PositionID = numbers[BuffSlot + 2 * i],
                NodeID = (Region(numbers) - 1) * LastSquare + numbers[BuffSlot + 2 * i],
                BuffType = Forward,
                RoadType = RoadType,
                BuffNum = numbers[BuffSlot + 2 * i + 1],
            }),
        ];
        int[] tasks = [.. Enumerable.Range(TaskSlot, MiniGameTasks.BoardTasks).Select(slot => numbers[slot]).Where(task => task != 0)];
        return new pbCOMDT_ACTIVITY_MONOPOLY_VIEW_INFO
        {
            RegionID = Region(numbers),
            RoadType = RoadType,
            DicePoint = numbers[Point],
            CookiesResetCnt = numbers[Rerolls],
            ConfirmState = numbers[Point] != 0 ? 1 : 0,
            PositionID = numbers[Position],
            NodeID = Node(numbers),
            NormalDiceNum = await games.BalanceAsync(role.GameUlongUID, DieItem(activity)),
            PassRegionCoupons = gameData.MonopolyActivity.Find(activity.Row.ActivityID)?.PassRegionCoupons ?? 0,
            PassRegion = numbers[Laps],
            TaskList = { tasks },
            BuffList = { buffs },
            InitBuffList = { buffs },
            DailyDiceCnt = numbers[DailyDie] == MiniGames.Today ? 1 : 0,
            NewTaskReddot = numbers[NewTask],
            MonopolyRegionIndex = gameData.MonopolyRegion.Rows.FirstOrDefault(row => row.ActivityID == activity.Row.ActivityID && row.RegionID == Region(numbers))?.Index ?? 0,
            QuickPassRegionCnt = numbers[FastLaps],
            QuickCompleteTaskCnt = numbers[FastTasks],
            TaskInfo = new pbCOMDT_ACTIVITY_MONOPOLY_TASK_LIST { TaskList = { tasks.Select(task => new pbCOMDT_ACTIVITY_MONOPOLY_TASK_INFO { TaskID = task, BuyTaskCoupons = TaskPrice(task) }) } },
        };
    }

    private int TaskPrice(int taskID) => gameData.MonopolyFixedTask.Find(taskID)?.CompleteCoupons ?? gameData.MonopolyRandomTask.Find(taskID)?.CompleteCoupons ?? 0;

    // Bonus squares move the trainer 1 to 3 squares on; they lie apart, so one never leads to another or to the next map.
    private static void PlaceBuffs(MiniGameNumbers numbers, int avoid)
    {
        for (var i = 0; i < Buffs; i++)
        {
            var square = 3 + 4 * i + Random.Shared.Next(2);
            numbers[BuffSlot + 2 * i] = square == avoid ? 0 : square;
            numbers[BuffSlot + 2 * i + 1] = Random.Shared.Next(1, square % 4 == 3 ? 4 : 3);
        }
    }

    private async Task<PB_ENUM_RES_ERROR_CODE> FinishMapAsync(LMNRoleInfo role, ScheduledActivity activity, ReplyList reply)
    {
        var row = gameData.MonopolyActivity.Find(activity.Row.ActivityID);
        int[] scores = [.. (row?.RandomScoreList ?? []).Where(score => score != 0)];
        var score = scores.Length < 2 ? row?.FixedScore ?? 0 : scores[Random.Shared.Next(100) < SmallScoreChance ? 0 : 1];
        return score == 0 ? PB_ENUM_RES_ERROR_CODE.PbErrMonopolyInitGenScoreFailed
            : await games.TradeAsync(role, activity.Row.ActivityID, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonMonopolyPassRegionAward, reply, extra: [(activity.Row.SpecialResID, score)]);
    }

    // Two different missions the trainer has not done already (one from the fixed list where the event has one).
    private async Task DrawTasksAsync(LMNRoleInfo role, ScheduledActivity activity, MiniGameNumbers numbers, ReplyList reply)
    {
        ClearTasks(numbers);
        if ((gameData.MonopolyNode.Find(Node(numbers))?.TaskDifficulty ?? 0) == 0)
        {
            return;
        }

        pbTask_Base[] pool = [.. gameData.TaskBase.Rows.Where(task => task.GroupID == activity.Row.ActivityParam && gameData.MonopolyRandomTask.Contains(task.TaskID)).OrderBy(_ => Random.Shared.Next())];
        int[] fixedTasks = [.. gameData.MonopolyFixedTask.Rows.Where(task => task.ActivityID == activity.Row.ActivityID).Select(task => task.TaskID)];
        numbers[TaskTime] = (int)games.Now.ToUnixTimeSeconds();
        var next = 0;
        foreach (var slot in Enumerable.Range(TaskSlot, MiniGameTasks.BoardTasks))
        {
            if (slot == TaskSlot && fixedTasks.Length > 0)
            {
                numbers[slot] = fixedTasks[Random.Shared.Next(fixedTasks.Length)];
                continue;
            }

            while (next < pool.Length)
            {
                numbers[slot] = pool[next++].TaskID;
                await games.SaveAsync(role.GameUlongUID, activity.Row.ActivityID, numbers);
                if ((await activities.BuildTaskInfoListAsync(role, [numbers[slot]])).FirstOrDefault() is { Status: (int)PB_ENUM_ENM_TASKSTATUS.PbEnmTaskstatusRecved })
                {
                    break;
                }
            }
        }

        numbers[NewTask] = 1;
        await games.SaveAsync(role.GameUlongUID, activity.Row.ActivityID, numbers);
        reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidUpdateTaskInfoNtf, new pbSCUpdateTaskInfoNtf { TaskInfoList = { await activities.BuildTaskInfoListAsync(role, [numbers[TaskSlot], numbers[TaskSlot + 1]]) } });
    }

    private static void ClearTasks(MiniGameNumbers numbers) => (numbers[TaskSlot], numbers[TaskSlot + 1], numbers[NewTask]) = (0, 0, 0);

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidMonopolyActivityStatusReq)]
    public Task<GamePacket[]> OnStatusReq(GamePacket request) =>
        PlayAsync(request, pbCSMonopolyActivityStatusReq.Parser.ParseFrom(request.PkgData).ActivityID, "looks", async (role, activity, numbers, reply) =>
        {
            // one die for logging in, and never more than one of those at a time
            if (numbers[DailyDie] != MiniGames.Today && numbers[Point] == 0 && await games.BalanceAsync(role.GameUlongUID, DieItem(activity)) == 0
                && await games.TradeAsync(role, activity.Row.ActivityID, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonMonopolyDailyDice, new ReplyList(request), extra: [(DieItem(activity), 1)]) == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc)
            {
                numbers[DailyDie] = MiniGames.Today;
            }

            return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
        }, (reply, result, view, id) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidMonopolyActivityStatusRsp, new pbSCMonopolyActivityStatusRsp { ResultInfo = result, ViewInfo = view, ActivityID = id }));

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidMonopolyActivityThrowDiceReq)]
    public Task<GamePacket[]> OnThrowReq(GamePacket request)
    {
        var message = pbCSMonopolyActivityThrowDiceReq.Parser.ParseFrom(request.PkgData);
        return PlayAsync(request, message.ActivityID, message.ThrowDiceType == 0 ? "throws the die" : "throws it again", async (role, activity, numbers, reply) =>
        {
            var id = activity.Row.ActivityID;
            if (message.ThrowDiceType == 0)
            {
                if (numbers[Point] != 0)                                   // thrown before the game was closed: that throw counts
                {
                    return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
                }

                if (numbers[TaskSlot] != 0)
                {
                    return PB_ENUM_RES_ERROR_CODE.PbErrMonopolyTaskNotCompleted;
                }

                if (await games.TradeAsync(role, id, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonMonopolyThrowDice, reply, DieItem(activity), 1) != PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc)
                {
                    return PB_ENUM_RES_ERROR_CODE.PbErrMonopolyDiceNotEnough;
                }

                numbers[Point] = Random.Shared.Next(1, DieSides + 1);
                numbers[Rerolls] = 0;
                return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
            }

            // again for Aeos coins: always a higher number
            if (numbers[Point] is 0 or DieSides)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrMonopolyDicePointLimit;
            }

            if (gameData.MonopolyDiceReset.Rows.FirstOrDefault(row => row.ActivityID == id && row.ResetCnt == numbers[Rerolls] + 1) is not { } price)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrMonopolyResetCntLimit;
            }

            var paid = await games.TradeAsync(role, id, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonMonopolyResetDice, reply, CoinID.Cookies, price.Cookies);
            if (paid == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc)
            {
                numbers[Point] = Random.Shared.Next(numbers[Point] + 1, DieSides + 1);
                numbers[Rerolls]++;
            }

            return paid;
        }, (reply, result, view, id) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidMonopolyActivityThrowDiceRsp, new pbSCMonopolyActivityThrowDiceRsp { ResultInfo = result, ViewInfo = view, ActivityID = id }));
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidMonopolyActivityConfirmDiceReq)]
    public Task<GamePacket[]> OnConfirmReq(GamePacket request)
    {
        var walk = new pbCOMDT_ACTIVITY_MONOPOLY_WALK_DATA();
        return PlayAsync(request, pbCSMonopolyActivityConfirmDiceReq.Parser.ParseFrom(request.PkgData).ActivityID, "walks", async (role, activity, numbers, reply) =>
        {
            if (numbers[Point] == 0)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrMonopolyDicePointAbnormal;
            }

            var from = (Node: Node(numbers), Position: numbers[Position], Region: Region(numbers));
            var bonus = 0;
            numbers[Position] += numbers[Point];
            numbers[Point] = numbers[Rerolls] = 0;
            if (numbers[Position] >= LastSquare)
            {
                numbers[Position] -= LastSquare - 1;
                numbers[Laps]++;
                await FinishMapAsync(role, activity, reply);
                PlaceBuffs(numbers, avoid: numbers[Position]);
            }
            else if (Enumerable.Range(0, Buffs).FirstOrDefault(i => numbers[BuffSlot + 2 * i] == numbers[Position], -1) is >= 0 and var buff)
            {
                bonus = numbers[BuffSlot + 2 * buff + 1];
                numbers[Position] += bonus;
                numbers[BuffSlot + 2 * buff] = 0;
            }

            walk.WalkList.Add(new pbCOMDT_ACTIVITY_MONOPOLY_WALK_INFO
            {
                StartNodeID = from.Node, EndNodeID = Node(numbers), StartPositionID = from.Position, EndPositionID = numbers[Position],
                RoadType = RoadType, RegionID = Region(numbers), TriggerBuff = bonus > 0 ? 1 : 0,
            });
            await DrawTasksAsync(role, activity, numbers, reply);
            return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
        }, (reply, result, view, id) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidMonopolyActivityConfirmDiceRsp, new pbSCMonopolyActivityConfirmDiceRsp { ResultInfo = result, ViewInfo = view, WalkData = walk, ActivityID = id }));
    }

    // The coins for a tile's mission; some boards have them only in the list for missions finished with gems.
    private Task<PB_ENUM_RES_ERROR_CODE> PayTaskAsync(LMNRoleInfo role, ScheduledActivity activity, bool gems, ReplyList reply, int price) => games.TradeAsync(
        role, activity.Row.ActivityID,
        [
            gameData.MonopolyTaskDifficulty.Find(activity.Row.ActivityID)?.SiteTaskDropID is > 0 and var tile ? tile
                : gameData.MonopolyActivity.Find(activity.Row.ActivityID)?.QuickCompleteTaskDropID ?? 0,
        ],
        gems ? PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonMonopolyCompleteTask : PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonMonopolyGetTaskReward,
        reply, CoinID.Coupons, price);

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidMonopolyActivityGetTaskRewardReq)]
    public Task<GamePacket[]> OnTaskRewardReq(GamePacket request) =>
        PlayAsync(request, pbCSMonopolyActivityGetTaskRewardReq.Parser.ParseFrom(request.PkgData).ActivityID, "claims a tile mission", async (role, activity, numbers, reply) =>
        {
            var tasks = await activities.BuildTaskInfoListAsync(role, [numbers[TaskSlot], numbers[TaskSlot + 1]]);
            if (tasks.All(task => task.Status != (int)PB_ENUM_ENM_TASKSTATUS.PbEnmTaskstatusComplete))
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrMonopolyTaskNotCompleted;
            }

            var result = await PayTaskAsync(role, activity, gems: false, reply, price: 0);
            if (result == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc)
            {
                ClearTasks(numbers);
            }

            return result;
        }, (reply, result, view, id) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidMonopolyActivityGetTaskRewardRsp, new pbSCMonopolyActivityGetTaskRewardRsp { ResultInfo = result, ActivityID = id }));

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidMonopolyActivityCompleteTaskReq)]
    public Task<GamePacket[]> OnCompleteTaskReq(GamePacket request)
    {
        var message = pbCSMonopolyActivityCompleteTaskReq.Parser.ParseFrom(request.PkgData);
        return PlayAsync(request, message.ActivityID, "finishes a tile mission with gems", async (role, activity, numbers, reply) =>
        {
            if (message.TaskID == 0 || (numbers[TaskSlot] != message.TaskID && numbers[TaskSlot + 1] != message.TaskID))
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrMonopolyTaskAlreadyFinished;
            }

            var result = await PayTaskAsync(role, activity, gems: true, reply, TaskPrice(message.TaskID));
            if (result == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc)
            {
                numbers[FastTasks]++;
                ClearTasks(numbers);
            }

            return result;
        }, (reply, result, view, id) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidMonopolyActivityCompleteTaskRsp, new pbSCMonopolyActivityCompleteTaskRsp { ResultInfo = result, ViewInfo = view, ActivityID = id }));
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidMonopolyActivityQuickPassRegionReq)]
    public Task<GamePacket[]> OnQuickPassReq(GamePacket request) =>
        PlayAsync(request, pbCSMonopolyActivityQuickPassRegionReq.Parser.ParseFrom(request.PkgData).ActivityID, "skips the map with gems", async (role, activity, numbers, reply) =>
        {
            var paid = await games.TradeAsync(role, activity.Row.ActivityID, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonMonopolyFastPassRegion, reply,
                CoinID.Coupons, gameData.MonopolyActivity.Find(activity.Row.ActivityID)?.PassRegionCoupons ?? 0);
            if (paid == PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc)
            {
                numbers[FastLaps]++;
                numbers[Laps]++;
                numbers[Position] = 1;
                numbers[Point] = numbers[Rerolls] = 0;
                ClearTasks(numbers);
                PlaceBuffs(numbers, avoid: 0);
                await FinishMapAsync(role, activity, reply);
            }

            return paid;
        }, (reply, result, view, id) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidMonopolyActivityQuickPassRegionRsp, new pbSCMonopolyActivityQuickPassRegionRsp { ResultInfo = result, ViewInfo = view, ActivityID = id }));

    // This version's boards have a single road.
    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidMonopolyActivitySelectRouteReq)]
    public Task<GamePacket[]> OnSelectRouteReq(GamePacket request) =>
        PlayAsync(request, pbCSMonopolyActivitySelectRouteReq.Parser.ParseFrom(request.PkgData).ActivityID, "picks the road", (_, _, _, _) => Task.FromResult(PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc),
            (reply, result, view, id) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidMonopolyActivitySelectRouteRsp, new pbSCMonopolyActivitySelectRouteRsp { ResultInfo = result, ViewInfo = view, WalkData = new pbCOMDT_ACTIVITY_MONOPOLY_WALK_DATA(), ActivityID = id }));

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidMonopolyActivityClearNewTaskReddotReq)]
    public Task<GamePacket[]> OnClearRedDotReq(GamePacket request) =>
        PlayAsync(request, pbCSMonopolyActivityClearNewTaskReddotReq.Parser.ParseFrom(request.PkgData).ActivityID, "has seen the new missions", (_, _, numbers, _) =>
        {
            numbers[NewTask] = 0;
            return Task.FromResult(PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc);
        }, (reply, result, view, id) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidMonopolyActivityClearNewTaskReddotRsp, new pbSCMonopolyActivityClearNewTaskReddotRsp { ResultInfo = result, ViewInfo = view, ActivityID = id }));
}
