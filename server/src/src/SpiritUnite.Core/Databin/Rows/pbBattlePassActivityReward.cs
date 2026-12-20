namespace SpiritUnite.Databin;

/// <summary>One tier of an event pass: reached at <see cref="ScoreNum"/> points, a free drop and a premium ("middle") drop.</summary>
public sealed record pbBattlePassActivityReward(int ActivityID, int Seq, int ScoreNum, int FreeDropID, int MiddleDropID, int IsBigReward = 0)
{
    public static long Key(int activityID, int seq) => ((long)activityID << 32) | (uint)seq;
}
