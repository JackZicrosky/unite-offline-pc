namespace SpiritUnite.Databin;

/// <summary>The rules of the Weekly Log-In Bonus: how a streak shrinks or starts over when weeks are missed.</summary>
public sealed record pbSerialLoginActivity(int ActivityID, int MaxWeekReward, int NotLoginDecWeek, int NotLoginResetWeek);

public sealed record pbSerialLoginReward(int ActivityID, int WeekNum, int DropID)
{
    public static long Key(int activityID, int weekNum) => ((long)activityID << 32) | (uint)weekNum;
}
