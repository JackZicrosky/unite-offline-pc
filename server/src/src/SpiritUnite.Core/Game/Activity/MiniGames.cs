using Microsoft.Extensions.Logging;
using SpiritUnite.Database.Repositories;
using SpiritUnite.Databin;
using SpiritUnite.Game.Bag;
using SpiritUnite.Game.Role;
using SpiritUnite.Game.Wallet;
using SpiritUnite.Packets;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Game.Activity;

/// <summary>What the old events' mini-games share: which event is on, a trainer's numbers in it, prizes and prices.</summary>
/// <remarks>
/// The numbers are kept in RoleActivityExchange under negative ids no real exchange uses: -(KeyBase + activity * SlotCount + slot), the value
/// in Notify (ScratchCardHandlers and BallLotteryHandlers use other stretches). Days are real days, not the looping server calendar's.
/// </remarks>
public sealed class MiniGames(
    ActivitySchedule schedule,
    ActivityManager activities,
    ActivityRewardNotices rewardNotices,
    ActivityExchangeRepository repository,
    WalletRepository wallets,
    BagManager bag,
    TimeProvider clock,
    ILogger<MiniGames> logger)
{
    private const int KeyBase = 100_000_000, SlotCount = 1000, PaymentSlot = 999;
    private static readonly ActivityTaskGrant NoGrant = new([], [], new BagChange(), [], new Dictionary<int, int>());

    /// <summary>Held by whoever changes a trainer's numbers.</summary>
    public SemaphoreSlim Gate { get; } = new(1, 1);

    public static int Today => (int)(DateTimeOffset.UtcNow.ToUnixTimeSeconds() / 86400);

    public DateTimeOffset Now => clock.GetUtcNow();

    public ScheduledActivity[] AllOpen(PB_ENUM_RES_ACTIVITY_TYPE type) => [.. schedule.FindActive(Now).Where(activity => activity.Row.ActivityType == (int)type)];

    public ScheduledActivity? Open(PB_ENUM_RES_ACTIVITY_TYPE type, int activityID = 0) =>
        AllOpen(type).FirstOrDefault(activity => activityID == 0 || activity.Row.ActivityID == activityID);

    /// <summary>1 on the event's first day.</summary>
    public int DayOf(ScheduledActivity activity) => (Now.UtcDateTime.Date - activity.ValidStart.UtcDateTime.Date).Days + 1;

    public static pbResultInfo Result(PB_ENUM_RES_ERROR_CODE code = PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc) => new() { ResultId = (int)code };

    public Task<MiniGameNumbers> LoadAsync(ulong uid, int activityID) => LoadAsync(repository, uid, activityID);

    public (int ResID, int ResNum)[] RollBox(int dropID) => bag.RollDrop(dropID);

    public static async Task<MiniGameNumbers> LoadAsync(ActivityExchangeRepository repository, ulong uid, int activityID)
    {
        var last = -(KeyBase + activityID * SlotCount);
        return new MiniGameNumbers((await repository.LoadStatesAsync(uid))
            .Where(state => state.Key <= last && state.Key > last - SlotCount)
            .ToDictionary(state => last - state.Key, state => state.Value.Notify));
    }

    /// <summary>How many of a coin or an item the trainer has.</summary>
    public async Task<int> BalanceAsync(ulong uid, int resID) => CoinID.IsGrantableCoin(resID) || resID == CoinID.Coupons
        ? (int)Math.Min(int.MaxValue, (await wallets.FindAsync(uid)).GetCoinVal(resID))
        : (await bag.GetOwnedOutSideItemsAsync(uid)).Where(item => item.ItemId == resID).Sum(item => item.Cnt);

    /// <summary>Writes back the numbers that were changed.</summary>
    public async Task SaveAsync(ulong uid, int activityID, MiniGameNumbers numbers)
    {
        foreach (var slot in numbers.TakeChanged())
        {
            await repository.SaveNotifyAsync(uid, -(KeyBase + activityID * SlotCount + slot), numbers[slot]);
        }
    }

    /// <summary>Takes the price (a coin or an item) and gives the prize lists; nothing happens if the price cannot be paid.</summary>
    public async Task<PB_ENUM_RES_ERROR_CODE> TradeAsync(
        LMNRoleInfo role,
        int activityID,
        IEnumerable<int> dropIDs,
        PB_ENUM_ENM_RESOURCE_CHG_REASON reason,
        ReplyList reply,
        int costID = 0,
        int cost = 0,
        IEnumerable<(int ResID, int ResNum)>? extra = null)
    {
        var now = Now.ToUnixTimeSeconds();
        var grants = new List<ActivityTaskGrant>();
        foreach (var dropID in dropIDs.Where(dropID => dropID != 0))
        {
            Collect(activities.PlanDropGrant(role, dropID, now), dropID);
        }

        foreach (var (resID, resNum) in extra ?? [])
        {
            Collect(activities.PlanResourceGrant(role, resID, resNum, now), resID);
        }

        if (grants.Count == 0 && cost == 0)
        {
            return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;
        }

        var grant = grants.Count == 0 ? NoGrant : ActivityDropRewards.Merge(grants);
        var change = cost == 0 ? grant.Change
            : CoinID.IsGrantableCoin(costID) || costID == CoinID.Coupons ? grant.Change with { CoinCosts = new Dictionary<int, long> { [costID] = cost } }
            : grant.Change with { Costs = [new BagCost(RoleItemType.OutSideItem, costID, cost)] };
        var commit = await repository.CommitAsync(role.GameUlongUID, new ActivityExchangeTrade(-(KeyBase + activityID * SlotCount + PaymentSlot), 1, int.MaxValue, change, grant, null, null, now));
        if (commit.Wallet is null)
        {
            logger.LogInformation("Uid {Uid}, event {ActivityID}: {Cost} of {CostID} could not be taken: {Result}", role.GameUlongUID, activityID, cost, costID, commit.Result);
            return commit.Result;
        }

        ActivityManager.GrantToRole(role, grant, now, reason);
        reply.AddRange(await rewardNotices.BuildAsync(role, new ActivityRewardGroup(
            commit.Wallet,
            [.. change.CoinGrants.Keys.Concat(change.CoinCosts.Keys).Distinct()],
            commit.BeforeCoinNums.Where(coin => CoinID.IsSpecialCoin(coin.Key)).ToDictionary(),
            commit.ChangedItems,
            grant.PokemonIds,
            grant.Awards) { Items = grant.Items }));
        if (grant.Awards.Count > 0)
        {
            reply.Add(PB_ENUM_CS_MSGID_DEF.PbScidResourcesAwardNotify, new pbSCResourcesAwardNotify { ResultInfo = Result(), AwardReason = (int)reason, ResourcesList = { grant.Awards } });
        }

        return PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc;

        void Collect(ActivityTaskGrant? planned, int id)
        {
            if (planned is null)
            {
                logger.LogWarning("Event {ActivityID}: prize {PrizeID} has no grant path and is left out", activityID, id);
                return;
            }

            grants.Add(planned);
        }
    }
}

/// <summary>A trainer's numbers in one event; a slot never written is 0.</summary>
public sealed class MiniGameNumbers(Dictionary<int, int> values)
{
    private readonly HashSet<int> changed = [];

    public int this[int slot]
    {
        get => values.GetValueOrDefault(slot);
        set
        {
            if (values.GetValueOrDefault(slot) != value)
            {
                values[slot] = value;
                changed.Add(slot);
            }
        }
    }

    public int[] TakeChanged()
    {
        int[] slots = [.. changed];
        changed.Clear();
        return slots;
    }

    /// <summary>True the first time it is asked on a real day; the slot keeps that day.</summary>
    public bool FirstToday(int slot)
    {
        if (this[slot] == MiniGames.Today)
        {
            return false;
        }

        this[slot] = MiniGames.Today;
        return true;
    }
}
