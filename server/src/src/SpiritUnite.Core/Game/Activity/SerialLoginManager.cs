using SpiritUnite.Database.Repositories;
using SpiritUnite.Databin;
using SpiritUnite.Game.Role;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Game.Activity;

public sealed record SerialLoginClaim(PB_ENUM_RES_ERROR_CODE Result, ActivityRewardGroup? Rewards);

// The Weekly Log-In Bonus: each week in a row with a log-in opens the next, bigger coin reward (12 at most, then the 12th every week).
// A reward that was not claimed stays claimable while the streak holds.
// Saved in RoleActivityExchange under negative ids no real exchange uses (see ScratchCardHandlers and BallLotteryHandlers for the others):
//   -(StreakKey)      DoneCount = weeks in a row, Notify = the last week with a log-in
//   -(SlotKeys + n)   Notify = 1 once the n-th reward is claimed
//   -(HistoryKeys + w) DoneCount = coins claimed in week w, Notify = when
// Weeks are real weeks (from Monday), not the looping server calendar's.
public sealed class SerialLoginManager(GameData gameData, ActivityExchangeRepository repository, ActivityManager activities, TimeProvider clock)
{
    private const int StreakKey = 2_100_000_000, SlotKeys = 2_100_000_100, HistoryKeys = 2_100_001_000;
    private const int HistoryRange = 10_000, HistoryShown = 20;
    private const int NotGet = 0, CanGet = 1, Rewarded = 2;
    private const int DaysToMonday = 3;                             // day 0 of Unix time was a Thursday
    private readonly SemaphoreSlim gate = new(1, 1);

    private static int Week(long unixTime) => (int)((unixTime / 86400 + DaysToMonday) / 7);

    private static int ThisWeek => Week(DateTimeOffset.UtcNow.ToUnixTimeSeconds());

    public long NextWeekTime => (((long)Week(clock.GetUtcNow().ToUnixTimeSeconds()) + 1) * 7 - DaysToMonday) * 86400;

    /// <summary>Counts this week's log-in; any further one in the same week changes nothing.</summary>
    public async Task RecordLoginAsync(ulong uid)
    {
        if (gameData.SerialLoginActivity.Rows.FirstOrDefault() is not { } rules)
        {
            return;
        }

        await gate.WaitAsync();
        try
        {
            var states = await repository.LoadStatesAsync(uid);
            var streak = states.GetValueOrDefault(-StreakKey);
            var missed = streak is null ? 0 : ThisWeek - streak.Notify - 1;
            if (streak is not null && missed < 0)
            {
                return;
            }

            var before = streak?.DoneCount ?? 0;
            var weeks = missed >= rules.NotLoginResetWeek ? 1 : Math.Clamp(before - missed * rules.NotLoginDecWeek + 1, 1, rules.MaxWeekReward);
            for (var slot = weeks; slot <= rules.MaxWeekReward; slot++)
            {
                if (states.TryGetValue(-(SlotKeys + slot), out var claimed) && claimed.Notify != 0)
                {
                    await repository.SaveNotifyAsync(uid, -(SlotKeys + slot), 0);
                }
            }

            await repository.AddDoneCountAsync(uid, -StreakKey, weeks - before);
            await repository.SaveNotifyAsync(uid, -StreakKey, ThisWeek);
        }
        finally
        {
            gate.Release();
        }
    }

    private static int Status(IReadOnlyDictionary<int, ActivityExchangeState> states, int slot) =>
        slot > (states.GetValueOrDefault(-StreakKey)?.DoneCount ?? 0) ? NotGet
        : states.TryGetValue(-(SlotKeys + slot), out var claimed) && claimed.Notify != 0 ? Rewarded : CanGet;

    public async Task<pbCOMDT_SERIAL_LOGIN_ACTIVITY_INFO> BuildInfoAsync(ulong uid, int activityID)
    {
        await RecordLoginAsync(uid);                                // (the game may stay open over a Monday)
        var states = await repository.LoadStatesAsync(uid);
        var history = states.Where(state => state.Key <= -HistoryKeys && state.Key > -(HistoryKeys + HistoryRange)).Select(state => state.Value).OrderByDescending(state => state.Notify).ToArray();
        var weeks = Math.Max(1, states.GetValueOrDefault(-StreakKey)?.DoneCount ?? 1);
        return new pbCOMDT_SERIAL_LOGIN_ACTIVITY_INFO
        {
            SerialWeek = weeks,
            LastWeekLoginTime = clock.GetUtcNow().ToUnixTimeSeconds(),
            RewardInfo = new pbCOMDT_SERIAL_LOGIN_ACTIVITY_REWARD_LIST
            {
                RewardList =                                        // only the weeks reached: the game takes the last one for this week
                {
                    gameData.SerialLoginReward.Rows.Where(row => row.ActivityID == activityID && row.WeekNum <= weeks).OrderBy(row => row.WeekNum)
                        .Select(row => new pbCOMDT_SERIAL_LOGIN_ACTIVITY_REWARD_INFO { WeekNum = row.WeekNum, RewardStatus = Status(states, row.WeekNum) }),
                },
            },
            HistoryInfo = new pbCOMDT_SERIAL_LOGIN_ACTIVITY_HISTORY_LIST
            {
                HistoryList = { history.Take(HistoryShown).Select(week => new pbCOMDT_SERIAL_LOGIN_ACTIVITY_HISTORY_INFO { CookieNum = week.DoneCount, ReceiveTime = week.Notify }) },
            },
            TotalReceiveCookie = (int)Math.Min(int.MaxValue, history.Sum(week => (long)week.DoneCount)),
        };
    }

    public async Task<SerialLoginClaim> ClaimAsync(LMNRoleInfo role, int activityID, int slot)
    {
        const PB_ENUM_ENM_RESOURCE_CHG_REASON Reason = PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonSerialLoginActivityReward;
        var uid = role.GameUlongUID;
        await gate.WaitAsync();
        try
        {
            var status = Status(await repository.LoadStatesAsync(uid), slot);
            if (gameData.SerialLoginReward.Find(pbSerialLoginReward.Key(activityID, slot)) is not { } reward || status != CanGet)
            {
                return new SerialLoginClaim(status == Rewarded ? PB_ENUM_RES_ERROR_CODE.PbErrRewardAlreadyReceived : PB_ENUM_RES_ERROR_CODE.PbErrRewardUnlock, null);
            }

            var now = clock.GetUtcNow().ToUnixTimeSeconds();
            if (activities.PlanDropGrant(role, reward.DropID, now) is not { } grant)
            {
                return new SerialLoginClaim(PB_ENUM_RES_ERROR_CODE.PbErrActivityDataErr, null);
            }

            var commit = await repository.CommitAsync(uid, new ActivityExchangeTrade(-(SlotKeys + slot), 1, int.MaxValue, grant.Change, grant, null, null, now));
            if (commit.Wallet is not { } wallet)
            {
                return new SerialLoginClaim(commit.Result, null);
            }

            await repository.SaveNotifyAsync(uid, -(SlotKeys + slot), 1);
            var week = -(HistoryKeys + ThisWeek % HistoryRange);
            await repository.AddDoneCountAsync(uid, week, (int)grant.Change.CoinGrants.Values.Sum());
            await repository.SaveNotifyAsync(uid, week, (int)now);
            ActivityManager.GrantToRole(role, grant, now, Reason);
            return new SerialLoginClaim(PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc, new ActivityRewardGroup(
                wallet, [.. grant.Change.CoinGrants.Keys], new Dictionary<int, long>(), commit.ChangedItems, grant.PokemonIds, grant.Awards) { Items = grant.Items });
        }
        finally
        {
            gate.Release();
        }
    }
}
