using SpiritUnite.Databin;
using SpiritUnite.Packets.Messages;
using Goal = SpiritUnite.Packets.Messages.PB_ENUM_RES_CONDITION_ID;

namespace SpiritUnite.Game.Tasks;

/// <summary>What else a battle result says, for the goals of the event missions.</summary>
public sealed record BattleTaskDetails
{
    public DateTimeOffset At { get; init; }
    public bool Mvp { get; init; }
    public int Lead { get; init; }
    public int Difficulty { get; init; }
    public int Goals { get; init; }
    public int GoalsWithAllies { get; init; }
    public int Damage { get; init; }
    public int Healing { get; init; }
    public int PickedUpScore { get; init; }
    public int FastKills { get; init; }
    public int RecoverBerries { get; init; }
    public int MoveBerries { get; init; }
    public int ConveyorSeconds { get; init; }
    public int SpringBoards { get; init; }
    public int Pumpkins { get; init; }
    public int PumpkinHits { get; init; }
    public int FoundItems { get; init; }
    public int UsedItems { get; init; }
    public int CaughtKills { get; init; }
    public IReadOnlyList<int> HeldItemIDs { get; init; } = [];
    public IReadOnlyList<int> AllPokemonIDs { get; init; } = [];
    public IReadOnlyDictionary<int, int> Signals { get; init; } = new Dictionary<int, int>();
    public IReadOnlyDictionary<int, int> Caught { get; init; } = new Dictionary<int, int>();
}

/// <summary>
/// The goals of event missions beyond the common ones in <see cref="BattleTasks"/>: a third of all event missions use one of these.
/// ParamA is a list of maps in most of them (none = every map) and of Pokemon in some; the meaning is that of the missions' texts.
/// </summary>
public static class EventMissionGoals
{
    // Goals that are about something the trainer has (or about real-money purchases, which this server has none of: always met).
    private static readonly HashSet<Goal> StateGoals =
    [
        Goal.PbResConditionIdOwnResPokemon, Goal.PbResConditionIdPokemonHaveSpecialPaster, Goal.PbResConditionIdOwnResId,
        Goal.PbResConditionIdOwnResAvatarTop, Goal.PbResConditionIdOwnResAvatarOuterwear, Goal.PbResConditionIdOwnResAvatarBottom,
        Goal.PbResConditionIdOwnResAvatarBackpack, Goal.PbResConditionIdOwnResAvatarHand, Goal.PbResConditionIdOwnResAvatarGlasses,
        Goal.PbResConditionIdOwnResAvatarHat, Goal.PbResConditionIdOwnResAvatarSocks, Goal.PbResConditionIdOwnResAvatarShoes,
        Goal.PbResConditionIdOwnResAvatarSuit, Goal.PbResConditionIdOwnResPaster, Goal.PbResConditionIdJoinGuild,
        Goal.PbResConditionIdEverydayLimittimelogin, Goal.PbResConditionIdLimittimeLogin,
        Goal.PbResConditionIdCumulativePay, Goal.PbResConditionIdCouponsFillValue, Goal.PbResConditionIdRechargeFirst, Goal.PbResConditionIdRechargePresent,
        Goal.PbResConditionIdRegisterPhoneNumber,
    ];

    // Goals counted when something happens outside a battle.
    private static readonly HashSet<Goal> ActionGoals =
    [
        Goal.PbResConditionIdConsumeCoupons, Goal.PbResConditionIdCostResId, Goal.PbResConditionIdTotalMeetPokemon, Goal.PbResConditionIdMeetSpecalPokemon,
        Goal.PbResConditionIdWatchTheGame, Goal.PbResConditionIdWatchAndWinbig, Goal.PbResConditionIdRoomChatUseShortcut, Goal.PbResConditionIdSendChatMsg,
        Goal.PbResConditionIdChatWithFriend, Goal.PbResConditionIdGetAcntProfile, Goal.PbResConditionIdInviteFriendJoinRoom, Goal.PbResConditionIdSkyCityShopDraw,
        Goal.PbResConditionIdPetalActivityShare, Goal.PbResConditionIdAnniversaryRetrospect, Goal.PbResConditionIdDailyPlatformShareBigpic,
        Goal.PbResConditionIdSharePokemon, Goal.PbResConditionIdShareAvatar,
    ];

    /// <summary>Requests that are themselves what a mission asks for.</summary>
    public static readonly IReadOnlyDictionary<int, Goal[]> Requests = new Dictionary<int, Goal[]>
    {
        [(int)PB_ENUM_CS_MSGID_DEF.PbCsidChatReq] = [Goal.PbResConditionIdSendChatMsg, Goal.PbResConditionIdRoomChatUseShortcut, Goal.PbResConditionIdChatWithFriend],
        [(int)PB_ENUM_CS_MSGID_DEF.PbCsidWatchTheGameLiveReq] = [Goal.PbResConditionIdWatchTheGame],
        [(int)PB_ENUM_CS_MSGID_DEF.PbCsidGetAcntProfileReq] = [Goal.PbResConditionIdGetAcntProfile],
        [(int)PB_ENUM_CS_MSGID_DEF.PbCsidGetAcntProfileNewReq] = [Goal.PbResConditionIdGetAcntProfile],
        [(int)PB_ENUM_CS_MSGID_DEF.PbCsidInviteFriendJoinRoomReq] = [Goal.PbResConditionIdInviteFriendJoinRoom],
        [(int)PB_ENUM_CS_MSGID_DEF.PbCsidShareContentReportReq] =
        [
            Goal.PbResConditionIdPetalActivityShare, Goal.PbResConditionIdAnniversaryRetrospect, Goal.PbResConditionIdDailyPlatformShareBigpic,
            Goal.PbResConditionIdSharePokemon, Goal.PbResConditionIdShareAvatar, Goal.PbResConditionIdWatchAndWinbig,
        ],
    };

    public static bool IsState(pbFinishCondition condition) => StateGoals.Contains((Goal)condition.ID);

    public static bool IsAction(pbFinishCondition condition) => ActionGoals.Contains((Goal)condition.ID);

    public static bool IsBattle(pbFinishCondition condition) => BattleGoals.ContainsKey((Goal)condition.ID) || HeroGoals.ContainsKey((Goal)condition.ID);

    // Goals about one Pokemon's own trick; the game reports those by the number of its achievement.
    private static readonly Dictionary<Goal, int> HeroGoals = new()
    {
        [Goal.PbResConditionIdGcpUseSkillKill] = 59,
        [Goal.PbResConditionIdDneUseSkillDefeat] = 67,
        [Goal.PbResConditionIdDgtKillRefreshSkill] = 167,
        [Goal.PbResConditionIdGdaUseSkillPull2] = 174,
    };

    private delegate int Count(pbFinishCondition goal, BattleTaskEvent battle, BattleTaskDetails more);

    private static int Once(bool met) => met ? 1 : 0;

    private static bool OnMap(pbFinishCondition goal, BattleTaskEvent battle) => goal.ParamA.All(map => map == 0) || goal.ParamA.Contains(battle.MapID);

    private static bool As(IEnumerable<int> pokemon, BattleTaskEvent battle) => pokemon.All(id => id == 0) || pokemon.Contains(battle.PokemonID);

    private static int First(IReadOnlyList<int> list, int otherwise) => list.Count > 0 ? list[0] : otherwise;

    private static Count Here(Func<BattleTaskEvent, BattleTaskDetails, int> count) => (goal, battle, more) => OnMap(goal, battle) ? count(battle, more) : 0;

    private static readonly Count Mvp = Here((_, more) => Once(more.Mvp));
    private static readonly Count FullScore = (goal, battle, _) => Once(battle.Score >= First(goal.ParamA, 1));
    private static readonly Count Variety = Here((_, _) => 1);
    private static readonly Count BrokenGoals = Here((battle, _) => battle.BreakCnt);

    private static readonly Dictionary<Goal, Count> BattleGoals = new()
    {
        [Goal.PbResConditionIdTotalScoreTimeLimit] = (goal, battle, more) => IsDuring(goal.ParamD, more.At) ? battle.Score : 0,
        [Goal.PbResConditionIdTotalScoreCnt] = Here((_, more) => more.Goals),
        [Goal.PbResConditionIdDoScoreTogerther] = Here((_, more) => more.GoalsWithAllies),
        [Goal.PbResConditionIdPokemonListOneAnyCamp] = (goal, battle, more) => Once(OnMap(goal, battle) && more.AllPokemonIDs.Any(goal.ParamB.Contains)),
        [Goal.PbResConditionIdWinLeadScoreAnyMode] = (goal, battle, more) => Once(OnMap(goal, battle) && battle.Won && more.Lead >= goal.ParamD.DefaultIfEmpty(1).Max()),
        [Goal.PbResConditionIdUseDiffrentPokemon] = Here((battle, _) => Once(battle.Won)),
        [Goal.PbResConditionIdUseMultiTypePokemonWin] = Here((battle, _) => Once(battle.Won)),
        [Goal.PbResConditionIdUseMultiTypePokemonAnyMode] = Variety,
        [Goal.PbResConditionIdUseMultiTypePokemonRaceMode] = Variety,
        [Goal.PbResConditionIdUseMultiTypePokemonRankedMatch] = Variety,
        [Goal.PbResConditionIdUseMultiTypePokemonRelaxMode] = Variety,
        [Goal.PbResConditionIdWinWithFriendAnyMode] = Here((battle, _) => Once(battle.Won && battle.PlayedWithFriend)),
        [Goal.PbResConditionIdWinWithFriendRankedMatch] = Here((battle, _) => Once(battle.Won && battle.PlayedWithFriend)),
        [Goal.PbResConditionIdPlayWithFriendRankedMatch] = Here((battle, _) => Once(battle.PlayedWithFriend)),
        [Goal.PbResConditionIdPokemonOccupationWin] = (goal, battle, _) => Once(OnMap(goal, battle) && battle.Won && goal.ParamB.Contains(battle.OccupationType)),
        [Goal.PbResConditionIdRelaxTotalScore] = Here((battle, _) => battle.Score),
        [Goal.PbResConditionIdRaceTotalScore] = Here((battle, _) => battle.Score),
        [Goal.PbResConditionIdRankedMatachTotalScore] = Here((battle, _) => battle.Score),
        [Goal.PbResConditionIdTotalScore] = Here((battle, _) => battle.Score),
        [Goal.PbResConditionIdBattleDamage] = Here((_, more) => more.Damage),
        [Goal.PbResConditionIdBattleCure] = Here((_, more) => more.Healing),
        [Goal.PbResConditionIdSingleGameScore] = FullScore,
        [Goal.PbResConditionIdRaceSingleGameScore] = FullScore,
        [Goal.PbResConditionIdRelaxSingleGameScore] = FullScore,
        [Goal.PbResConditionIdRankedMatachSingleGameScore] = FullScore,
        [Goal.PbResConditionIdRoomTypeMatchUseSpecPokemonWinSpecMap] = (goal, battle, _) => Once(battle.Won && As(goal.ParamA, battle) && (goal.ParamB.Count == 0 || goal.ParamB.Contains(battle.MapID))),
        [Goal.PbResConditionIdRoomTypeMatchUseSpecPokemonSpecMap] = (goal, battle, _) => Once(As(goal.ParamA, battle) && (goal.ParamB.Count == 0 || goal.ParamB.Contains(battle.MapID))),
        [Goal.PbResConditionIdUseSpecPokemonSpecMap] = (goal, battle, _) => Once(As(goal.ParamA, battle) && (goal.ParamB.Count == 0 || goal.ParamB.Contains(battle.MapID))),
        [Goal.PbResConditionIdUseSpecPokemonTotalKill] = (goal, battle, _) => As(goal.ParamB, battle) ? battle.KillCnt : 0,
        [Goal.PbResConditionIdScenePickrecoverberry] = Here((_, more) => more.RecoverBerries),
        [Goal.PbResConditionIdScenePickMoveFruit] = Here((_, more) => more.MoveBerries),
        [Goal.PbResConditionIdUseUltimateSkillInOneGame] = (goal, battle, _) => Once(OnMap(goal, battle) && battle.UltimateSkillCnt >= First(goal.ParamB, 1)),
        [Goal.PbResConditionIdSceneUltimateSkill] = Here((battle, _) => battle.UltimateSkillCnt),
        [Goal.PbResConditionIdTotoalMvpCnt] = Mvp,
        [Goal.PbResConditionIdRaceTotoalMvpCnt] = Mvp,
        [Goal.PbResConditionIdRelaxTotoalMvpCnt] = Mvp,
        [Goal.PbResConditionIdRankedMatachTotoalMvpCnt] = Mvp,
        // the result does not say how quickly they followed each other: three in one battle count
        [Goal.PbResConditionIdTripleKill] = Here((battle, _) => Once(battle.KillCnt >= 3)),
        [Goal.PbResConditionIdCatchPokemon] = (goal, _, more) => more.Caught.Where(pokemon => goal.ParamA.Count == 0 || goal.ParamA.Contains(pokemon.Key)).Sum(pokemon => pokemon.Value),
        [Goal.PbResConditionIdSingleCatchDiffPokemon] = (goal, _, more) => Once(more.Caught.Count >= First(goal.ParamB, 1)),
        [Goal.PbResConditionIdUseCatchPokemonKill] = (_, _, more) => more.CaughtKills,
        [Goal.PbResConditionIdUseSpecDifficultyWin] = (goal, battle, more) => Once(battle.Won && (goal.ParamB.Count == 0 || goal.ParamB.Contains(battle.MapID)) && more.Difficulty >= First(goal.ParamA, 0)),
        [Goal.PbResConditionIdWrestScore] = Here((_, more) => more.PickedUpScore),
        [Goal.PbResConditionIdSceneTransformPumpkin] = Here((_, more) => more.Pumpkins),
        [Goal.PbResConditionIdScenePumpkinCollideCnt] = Here((_, more) => more.PumpkinHits),
        [Goal.PbResConditionIdSceneSendsignal] = (goal, battle, more) => OnMap(goal, battle) ? more.Signals.Where(signal => goal.ParamB.Count == 0 || goal.ParamB.Contains(signal.Key)).Sum(signal => signal.Value) : 0,
        [Goal.PbResConditionIdSceneMoveontransport] = Here((_, more) => more.ConveyorSeconds),
        [Goal.PbResConditionIdSceneSpringboarduse] = Here((_, more) => more.SpringBoards),
        [Goal.PbResConditionIdKillSpeedPokemon] = Here((_, more) => more.FastKills),
        [Goal.PbResConditionIdSceneGetOnetimeTrainerItem] = Here((_, more) => more.FoundItems),
        [Goal.PbResConditionIdSceneUseOnetimeTrainerItem] = Here((_, more) => more.UsedItems),
        [Goal.PbResConditionIdTotalKillCnt] = Here((battle, _) => battle.KillCnt),
        [Goal.PbResConditionIdRaceTotalKillCnt] = Here((battle, _) => battle.KillCnt),
        [Goal.PbResConditionIdRelaxTotalKillCnt] = Here((battle, _) => battle.KillCnt),
        [Goal.PbResConditionIdRankedMatachTotalKillCnt] = Here((battle, _) => battle.KillCnt),
        [Goal.PbResConditionIdTotalAssistCnt] = Here((battle, _) => battle.AssistCnt),
        [Goal.PbResConditionIdRaceTotalAssistCnt] = Here((battle, _) => battle.AssistCnt),
        [Goal.PbResConditionIdRankedMatachTotalAssistCnt] = Here((battle, _) => battle.AssistCnt),
        [Goal.PbResConditionIdRaceTotoalBreakScoreCnt] = BrokenGoals,
        [Goal.PbResConditionIdRelaxTotoalBreakScoreCnt] = BrokenGoals,
        [Goal.PbResConditionIdRankedMatachTotoalBreakScoreCnt] = BrokenGoals,
        [Goal.PbResConditionIdFinish] = Here((_, _) => 1),                  // the one kind left: "with any battle item"
    };

    /// <summary>What this battle adds to a goal, or nothing. Modes (ranked, standard, quick) come from the game's own list.</summary>
    public static int? Measure(GameData gameData, pbFinishCondition goal, BattleTaskEvent battle)
    {
        if (gameData.SettlementTaskMode.Find(goal.ID)?.MapSubMode is > 0 and var mode && mode != battle.MapSubMode)
        {
            return null;
        }

        var added = HeroGoals.TryGetValue((Goal)goal.ID, out var report)
            ? battle.ReportConditions.Where(one => one.ConditionType == report).Sum(one => one.Value)
            : BattleGoals.TryGetValue((Goal)goal.ID, out var count) ? count(goal, battle, battle.Details) : 0;
        return added > 0 ? added : null;
    }

    /// <summary>"With different Pokemon" or "of different roles": only a new one counts.</summary>
    public static int? CountedValue(pbFinishCondition goal, BattleTaskEvent battle) => (Goal)goal.ID switch
    {
        Goal.PbResConditionIdUseDiffrentPokemon => battle.PokemonID,
        Goal.PbResConditionIdUseMultiTypePokemonWin or Goal.PbResConditionIdUseMultiTypePokemonAnyMode or Goal.PbResConditionIdUseMultiTypePokemonRaceMode
            or Goal.PbResConditionIdUseMultiTypePokemonRankedMatch or Goal.PbResConditionIdUseMultiTypePokemonRelaxMode => battle.OccupationType,
        _ => null,
    };

    // [first day, time, last day, time], as numbers: 20211225, 0, 20211225, 235959
    private static bool IsDuring(IReadOnlyList<int> window, DateTimeOffset at)
    {
        var now = (at.Year * 10000L + at.Month * 100 + at.Day) * 1000000 + at.Hour * 10000 + at.Minute * 100 + at.Second;
        return window.Count < 4 || (now >= window[0] * 1000000L + window[1] && now <= window[2] * 1000000L + window[3]);
    }

    /// <summary>Log-in on certain days ([first day, time, day after]).</summary>
    public static bool LoggedInDuring(pbFinishCondition goal, IEnumerable<DateOnly> days) =>
        goal.ParamD.Count < 3 || days.Any(day => day.Year * 10000 + day.Month * 100 + day.Day is var number && number >= goal.ParamD[0] && number < goal.ParamD[2]);
}
