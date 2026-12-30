namespace SpiritUnite.Databin;

/// <summary>A prize of the Prize Machine (the game's "ball lottery").</summary>
public sealed record pbBallLotteryAward(int AwardID, int AwardResID, int AwardResNum, int AwardProgressScheme);

/// <summary>The prizes a pool shows on its <see cref="RrefreshIndex"/>-th day (the misspelling is the game's).</summary>
public sealed record pbBallLotteryPoolAward(int AwardPoolID, int RrefreshIndex, int[] AwardID)
{
    public static long Key(int poolID, int refreshIndex) => ((long)poolID << 32) | (uint)refreshIndex;
}

public sealed record pbBallLotteryPoolOpen(int AwardPoolID, long PeriodStartTime, long PeriodEndTime);

public sealed record pbBallLotteryProgressScheme(int ProgressSchemeID, int NeedProgress, pbBallLotteryProgress[] AwardProgress);

public sealed record pbBallLotteryProgress(int Progress, int Weight);
