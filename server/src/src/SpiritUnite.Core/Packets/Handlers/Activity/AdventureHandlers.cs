using Microsoft.Extensions.Logging;
using SpiritUnite.Databin;
using SpiritUnite.Game.Activity;
using SpiritUnite.Game.Role;
using SpiritUnite.Game.Wallet;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Packets.Handlers.Activity;

// Adventure in Zacian's Weald: three dice a day, a Pokemon on every square, two missions with each (one of them is enough).
// First a path of nine squares with Zacian at its end, then a circle of fourteen, again and again.
public sealed class AdventureHandlers(
    MiniGames games,
    ActivityManager activities,
    RoleInfoStore roles,
    GameData gameData,
    ILogger<AdventureHandlers> logger)
{
    private const PB_ENUM_RES_ACTIVITY_TYPE Adventure = PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypePokemonAdventure;
    private const int Stage = 1, Square = 2, Rolled = 3, Bonus = 4, First = 6, Second = 7, Battles = 8, DiceDay = 9, DiceBought = 10;
    private const int PathNode = 100, CircleNode = 120, Met = 200;          // + square; + square; + the Pokemon's place in the list
    private const int Path = 1, Circle = 2, PathEnd = 9, CircleEnd = 14, BonusSquares = 3, BonusChance = 20;
    private const int Zacian = 888, BoughtDie = 1002009004, DiePrice = 20, MaxDice = 50, FirstLapPrize = 92001, LapPrize = 92013;
    private const int TaskOpen = 1, TaskDone = 2, TaskClaimed = 3;

    private static bool Failed(PB_ENUM_RES_ERROR_CODE result) => result != PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;

    private pbAdventureInfo[] Pokemon => [.. gameData.AdventureInfo.Rows.OrderBy(row => row.PokemonId)];

    private int MetSlot(int pokemon) => Met + Array.FindIndex(Pokemon, row => row.PokemonId == pokemon);

    private static int NodeSlot(MiniGameNumbers numbers) => (numbers[Stage] == Circle ? CircleNode : PathNode) + numbers[Square];

    private static bool HasOpenTask(MiniGameNumbers numbers) => numbers[First] is TaskOpen or TaskDone || numbers[Second] is TaskOpen or TaskDone;

    private pbCOMDT_POKEMON_ADVENTURE_NODE_DETAIL Node(MiniGameNumbers numbers) => new()
    {
        NodeIndex = numbers[Square],
        NodePkmID = numbers[NodeSlot(numbers)],
        TaskOneStatus = numbers[First],
        TaskTwoStatus = numbers[Second],
        TaskTwoProcess = numbers[Battles],
        MeetPkmNum = numbers[NodeSlot(numbers)] is not 0 and var pokemon ? numbers[MetSlot(pokemon)] : 0,
    };

    private IEnumerable<pbCOMDT_POKEMON_ADVENTURE_NODE_DETAIL> Nodes(MiniGameNumbers numbers, int stage) =>
        numbers[Stage] != stage && stage == Circle ? [] :
        Enumerable.Range(1, stage == Path ? PathEnd : CircleEnd)
            .Select(square => (square, pokemon: numbers[(stage == Path ? PathNode : CircleNode) + square]))
            .Where(node => node.pokemon != 0)
            .Select(node => numbers[Stage] == stage && node.square == numbers[Square] ? Node(numbers)
                : new pbCOMDT_POKEMON_ADVENTURE_NODE_DETAIL { NodeIndex = node.square, NodePkmID = node.pokemon, TaskOneStatus = TaskClaimed, TaskTwoStatus = TaskClaimed, MeetPkmNum = numbers[MetSlot(node.pokemon)] });

    private async Task<GamePacket[]> PlayAsync(GamePacket request, string what, Func<LMNRoleInfo, ScheduledActivity, MiniGameNumbers, ReplyList, Task<PB_ENUM_RES_ERROR_CODE>> move, Action<ReplyList, pbResultInfo, MiniGameNumbers> answer)
    {
        var role = roles.Require(request.Uid);
        var reply = new ReplyList(request);
        await games.Gate.WaitAsync();
        try
        {
            var result = PB_ENUM_RES_ERROR_CODE.PbErrActivityNotExit;
            var numbers = new MiniGameNumbers([]);
            if (games.Open(Adventure) is { } activity)
            {
                numbers = await games.LoadAsync(role.GameUlongUID, activity.Row.ActivityID);
                if (numbers[Stage] == 0)
                {
                    (numbers[Stage], numbers[Square]) = (Path, 1);
                }

                result = await move(role, activity, numbers, reply);
                await games.SaveAsync(role.GameUlongUID, activity.Row.ActivityID, numbers);
            }

            logger.LogInformation("Uid {Uid}, adventure: {What}: {Result}; part {Stage}, square {Square}, Pokemon {Pokemon}, missions {First} and {Second}",
                request.Uid, what, result, numbers[Stage], numbers[Square], numbers[NodeSlot(numbers)], numbers[First], numbers[Second]);
            answer(reply, MiniGames.Result(result), numbers);
            return reply.ToArray();
        }
        finally
        {
            games.Gate.Release();
        }
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPokemonAdventureStatusReq)]
    public Task<GamePacket[]> OnStatusReq(GamePacket request) => PlayAsync(request, "looks", async (role, activity, numbers, reply) =>
    {
        // up to three dice for the day, what is left of yesterday's included
        if (numbers.FirstToday(DiceDay))
        {
            var missing = activity.Row.Parme.FirstOrDefault() - await games.BalanceAsync(role.GameUlongUID, activity.Row.SpecialResID);
            if (missing > 0)
            {
                await games.TradeAsync(role, activity.Row.ActivityID, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonTaskaward, reply, extra: [(activity.Row.SpecialResID, missing)]);
            }
        }

        return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
    }, (reply, result, numbers) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPokemonAdventureStatusRsp, new pbSCPokemonAdventureStatusRsp
    {
        ResultInfo = result,
        Stage = numbers[Stage],
        FirstRoundIndex = numbers[Stage] == Path ? numbers[Square] : PathEnd,
        FirstRoundList = { Nodes(numbers, Path) },
        SecondRoundIndex = numbers[Stage] == Circle ? numbers[Square] : 1,
        SecondRoundList = { Nodes(numbers, Circle) },
    }));

    // Two steps: the throw (Stage 0), and the arrival (Stage 1) once the game has walked there.
    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPokemonAdventureRollDiceReq)]
    public Task<GamePacket[]> OnRollReq(GamePacket request)
    {
        var arrives = pbCSPokemonAdventureRollDiceReq.Parser.ParseFrom(request.PkgData).Stage != 0;
        var response = new pbSCPokemonAdventureRollDiceRsp { Stage = arrives ? 1 : 0 };
        return PlayAsync(request, arrives ? "arrives" : "throws the die", async (role, activity, numbers, reply) =>
        {
            var id = activity.Row.ActivityID;
            if (!arrives)
            {
                if (numbers[Rolled] == 0)
                {
                    if (HasOpenTask(numbers))
                    {
                        return PB_ENUM_RES_ERROR_CODE.PbErrPokemAdventureRollDiceFail;
                    }

                    var free = await games.BalanceAsync(role.GameUlongUID, activity.Row.SpecialResID) > 0;
                    if (Failed(await games.TradeAsync(role, id, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonMonopolyThrowDice, reply, free ? activity.Row.SpecialResID : BoughtDie, 1)))
                    {
                        return PB_ENUM_RES_ERROR_CODE.PbErrPokemAdventureRollDiceFail;
                    }

                    numbers[Rolled] = Random.Shared.Next(1, 7);
                    numbers[Bonus] = numbers[Stage] == Circle && numbers[Square] + numbers[Rolled] + BonusSquares < CircleEnd && Random.Shared.Next(100) < BonusChance ? BonusSquares : 0;
                }

                (response.NormalGoNum, response.TrapGoNum) = (numbers[Rolled], numbers[Bonus]);
                return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
            }

            if (numbers[Rolled] == 0)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrPokemAdventureRollDiceFail;
            }

            numbers[Square] = Math.Min(numbers[Square] + numbers[Rolled] + numbers[Bonus], numbers[Stage] == Path ? PathEnd : CircleEnd);
            (numbers[Rolled], numbers[Bonus]) = (0, 0);
            var pokemon = PickPokemon(numbers);
            numbers[NodeSlot(numbers)] = pokemon.PokemonId;
            (numbers[First], numbers[Second], numbers[Battles]) = (TaskOpen, TaskOpen, 0);
            var newlyMet = numbers[MetSlot(pokemon.PokemonId)]++ == 0;
            (response.NodePkmID, response.MeetPkmNum) = (pokemon.PokemonId, numbers[MetSlot(pokemon.PokemonId)]);
            if (pokemon.IsZacian == 0)                                      // its limited license and rental Holowear
            {
                await games.TradeAsync(role, id, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonTaskaward, reply,
                    extra: new[] { pokemon.PokemonCardID, pokemon.PasterID }.Where(item => gameData.OutSideItemBase.Contains(item)).Select(item => (item, 1)));
            }

            await CountMeetingAsync(role, pokemon, newlyMet, numbers, reply);
            reply.Add((int)MeetRewardNtf, Google.Protobuf.MessageExtensions.ToByteArray(new pbSCPokemonAdventureMeetRewardNtf { ActivityID = id, NodePkmID = pokemon.PokemonId, MeetPkmNum = response.MeetPkmNum }));
            return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
        }, (reply, result, _) =>
        {
            response.ResultInfo = result;
            reply.Add((int)PB_ENUM_CS_MSGID_DEF.PbCsidPokemonAdventureRollDiceReq + 1, Google.Protobuf.MessageExtensions.ToByteArray(response));
        });
    }

    private const int MeetRewardNtf = 126539;

    // Somebody new as long as there is somebody new; Zacian waits at the end of the path.
    private pbAdventureInfo PickPokemon(MiniGameNumbers numbers)
    {
        if (numbers[Stage] == Path && numbers[Square] == PathEnd && Pokemon.FirstOrDefault(row => row.PokemonId == Zacian) is { } zacian)
        {
            return zacian;
        }

        pbAdventureInfo[] others = [.. Pokemon.Where(row => row.IsZacian == 0)];
        pbAdventureInfo[] unmet = [.. others.Where(row => numbers[MetSlot(row.PokemonId)] == 0)];
        return Random.Shared.GetItems(unmet.Length > 0 ? unmet : others, 1)[0];
    }

    // The achievements ask for all 49 of the original; one of them is not in this game, so the last one here counts twice.
    private async Task CountMeetingAsync(LMNRoleInfo role, pbAdventureInfo pokemon, bool newlyMet, MiniGameNumbers numbers, ReplyList reply)
    {
        const int OriginalCount = 49;
        var progress = new List<pbCOMDT_TASK_INFO>();
        if (newlyMet)
        {
            var isLast = Pokemon.All(row => numbers[MetSlot(row.PokemonId)] != 0);
            var count = isLast ? OriginalCount - Pokemon.Length + 1 : 1;
            progress.AddRange((await activities.RecordConditionAsync(role, PB_ENUM_RES_CONDITION_ID.PbResConditionIdTotalMeetPokemon, count)).UpdatedTasks);
        }

        if (pokemon.PokemonId == Zacian)
        {
            progress.AddRange((await activities.RecordConditionAsync(role, PB_ENUM_RES_CONDITION_ID.PbResConditionIdMeetSpecalPokemon, 1)).UpdatedTasks);
        }

        if (progress.Count > 0)
        {
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidUpdateTaskInfoNtf, new pbSCUpdateTaskInfoNtf { TaskInfoList = { progress } });
        }
    }

    // Finishing a mission with gems.
    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPokemonAdventureTaskFinishReq)]
    public Task<GamePacket[]> OnTaskFinishReq(GamePacket request)
    {
        var slot = pbCSPokemonAdventureTaskFinishReq.Parser.ParseFrom(request.PkgData).Task <= 1 ? First : Second;
        return PlayAsync(request, "finishes a mission with gems", async (role, activity, numbers, reply) =>
        {
            if (numbers[slot] != TaskOpen)
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrRewardAlreadyReceived;
            }

            var price = gameData.AdventureInfo.Find(numbers[NodeSlot(numbers)])?.CouponsNum ?? 0;
            var paid = await games.TradeAsync(role, activity.Row.ActivityID, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonMonopolyCompleteTask, reply, CoinID.Coupons, price);
            if (!Failed(paid))
            {
                numbers[slot] = TaskDone;
                reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPokemonAdventureNodeChangeNtf, new pbSCPokemonAdventureNodeChangeNtf { CurrentNodeStatus = Node(numbers) });
            }

            return paid;
        }, (reply, result, _) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPokemonAdventureTaskFinishRsp, new pbSCPokemonAdventureTaskFinishRsp { ResultInfo = result }));
    }

    // One mission done is enough for the square's coins; the last square also pays for the lap and starts the circle (again).
    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidPokemonAdventureAwardReq)]
    public Task<GamePacket[]> OnAwardReq(GamePacket request) => PlayAsync(request, "claims the square's prize", async (role, activity, numbers, reply) =>
    {
        if (numbers[First] != TaskDone && numbers[Second] != TaskDone)
        {
            return PB_ENUM_RES_ERROR_CODE.PbErrCommonFailed;
        }

        var ends = numbers[Square] >= (numbers[Stage] == Path ? PathEnd : CircleEnd);
        var result = await games.TradeAsync(role, activity.Row.ActivityID,
            [gameData.AdventureInfo.Find(numbers[NodeSlot(numbers)])?.NodeDropID ?? 0, !ends ? 0 : numbers[Stage] == Path ? FirstLapPrize : LapPrize],
            PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonTaskaward, reply);
        if (Failed(result))
        {
            return result;
        }

        (numbers[First], numbers[Second]) = (TaskClaimed, TaskClaimed);
        if (ends)
        {
            foreach (var square in Enumerable.Range(1, CircleEnd))
            {
                numbers[CircleNode + square] = 0;
            }

            (numbers[Stage], numbers[Square], numbers[First], numbers[Second], numbers[Battles]) = (Circle, 1, 0, 0, 0);
        }

        return result;
    }, (reply, result, _) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidPokemonAdventureAwardRsp, new pbSCPokemonAdventureAwardRsp { ResultInfo = result }));

    /// <summary>A finished battle: win one as the square's Pokemon, or play three as anyone.</summary>
    public static async Task<GamePacket[]> CountBattleAsync(MiniGames games, GameData gameData, ulong uid, bool won, int pokemonID)
    {
        if (games.Open(Adventure) is not { } activity)
        {
            return [];
        }

        await games.Gate.WaitAsync();
        try
        {
            var numbers = await games.LoadAsync(uid, activity.Row.ActivityID);
            if (numbers[First] != TaskOpen && numbers[Second] != TaskOpen)
            {
                return [];
            }

            var pokemon = numbers[NodeSlot(numbers)];
            if (won && pokemonID == pokemon && numbers[First] == TaskOpen)
            {
                numbers[First] = TaskDone;
            }

            var needed = Math.Max(1, gameData.AdventureInfo.Find(pokemon)?.MatchNumber ?? 1);
            numbers[Battles] = Math.Min(needed, numbers[Battles] + 1);
            if (numbers[Battles] >= needed && numbers[Second] == TaskOpen)
            {
                numbers[Second] = TaskDone;
            }

            await games.SaveAsync(uid, activity.Row.ActivityID, numbers);
            return
            [
                GamePacket.Create(PB_ENUM_CS_MSGID_DEF.PbScidPokemonAdventureNodeChangeNtf, new pbSCPokemonAdventureNodeChangeNtf
                {
                    CurrentNodeStatus = new pbCOMDT_POKEMON_ADVENTURE_NODE_DETAIL { NodeIndex = numbers[Square], NodePkmID = pokemon, TaskOneStatus = numbers[First], TaskTwoStatus = numbers[Second], TaskTwoProcess = numbers[Battles] },
                }),
            ];
        }
        finally
        {
            games.Gate.Release();
        }
    }

    // ---- More dice for gems
    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidActivityPropsMaxBuyNumReq)]
    public Task<GamePacket[]> OnMaxDiceReq(GamePacket request)
    {
        var message = pbCSActivityPropsMaxBuyNumReq.Parser.ParseFrom(request.PkgData);
        return PlayAsync(request, "asks how many dice are for sale", (_, _, _, _) => Task.FromResult(PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc), (reply, result, numbers) =>
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidActivityPropsMaxBuyNumRsp, new pbSCActivityPropsMaxBuyNumRsp { ResultInfo = result, ActivityID = message.ActivityID, ResID = message.ResID, CoinID = message.CoinID, MaxNum = MaxDice - numbers[DiceBought] }));
    }

    [PacketHandler(eNetEventServerType.LobbyServer, PB_ENUM_CS_MSGID_DEF.PbCsidActivityPropsBuyReq)]
    public Task<GamePacket[]> OnBuyDiceReq(GamePacket request)
    {
        var message = pbCSActivityPropsBuyReq.Parser.ParseFrom(request.PkgData);
        return PlayAsync(request, $"buys {message.ResNum} dice", async (role, activity, numbers, reply) =>
        {
            if (message.ResID != BoughtDie || message.ResNum < 1 || message.ResNum > MaxDice - numbers[DiceBought])
            {
                return PB_ENUM_RES_ERROR_CODE.PbErrCommonFailed;
            }

            var paid = await games.TradeAsync(role, activity.Row.ActivityID, [], PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonMonopolyDailyDice, reply, CoinID.Coupons, DiePrice * message.ResNum, [(BoughtDie, message.ResNum)]);
            numbers[DiceBought] += Failed(paid) ? 0 : message.ResNum;
            return paid;
        }, (reply, result, _) => reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidActivityPropsBuyRsp, new pbSCActivityPropsBuyRsp { ResultInfo = result, ActivityID = message.ActivityID }));
    }
}
