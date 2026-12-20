namespace SpiritUnite.Databin;

/// <summary>An event pass's prices: <see cref="MiddleCertCoupons"/> Aeos gems unlock the premium track, <see cref="ScoreUintCoupons"/> buy <see cref="BuyScoreUnit"/> points.</summary>
public sealed record pbBattlePassActivityOption(int ActivityID, int BuyScoreUnit, int ScoreUintCoupons, int MiddleCertCoupons);
