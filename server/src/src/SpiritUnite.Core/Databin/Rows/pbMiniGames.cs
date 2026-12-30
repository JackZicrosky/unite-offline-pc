namespace SpiritUnite.Databin;

// Tables of the old events' mini-games (see MiniGames).

public sealed record pbLightChristmasTreeActivity(int ProcessID, int ProcessValue, int SDropID);

public sealed record pbSnowDrop(int SeqID, int SDropID, int ActivityID, int IsRepeat, int RewardProbability, int RewardLevel);

public sealed record pbSnowLoginReward(int SeqID, int ActivityID, int LoginGetNum, int BattleGetNum);

public sealed record pbSkyCityDraw(int ID, int SDropID, int ActivityID, int DrawNum, int Main, int MainRewardDrawNum);

public sealed record pbMonopolyActivity(int ActivityID, int PassRegionCoupons, int FixedScore, int QuickCompleteTaskDropID, int[] RandomScoreList, int FixedTaskNum, int RandomTaskNum);

public sealed record pbMonopolyNode(int NodeID, int TaskDifficulty);

public sealed record pbMonopolyRegion(int Index, int ActivityID, int RegionID, int RoadType, int StartNode, int EndNode, int GainScoreType);

public sealed record pbMonopolyFixedTask(int ActivityID, int TaskDifficulty, int TaskID, int CompleteCoupons);

public sealed record pbMonopolyRandomTask(int TaskID, int CompleteCoupons);

public sealed record pbMonopolyTaskDifficulty(int ActivityID, int TaskDifficulty, int SiteTaskDropID);

public sealed record pbMonopolyDiceReset(int ActivityID, int ResetCnt, int Cookies);

public sealed record pbHeavenTrainActivityReward(int ActivityID, int Seq, int ScoreNum, int RewardDropID, int BigReward);

public sealed record pbActivityHeavenTrainerRandom(int ActivityID, int GroupID);

public sealed record pbPeriodChallengeHero(int ActivityID, int PokemonID, int TaskGroupID);

public sealed record pbPeriodChallengeOption(int ActivityID, int MaxPeriod, int PeriodDay, int PeriodPokemonNum, int RewardDropID);

public sealed record pbAdventureInfo(int PokemonId, int ActivityID, int PokemonCardID, int PasterID, int MatchNumber, int IsZacian, int NodeDropID, int CouponsNum);

public sealed record pbAdventureAchievement(int ID, int ActivityID, int TaskID, int ActivityTaskParamID);

public sealed record pbActivityMultiStage(int ActivityID, int StageID, int GroupID, int NextStageCond, long ValidStartTime);

public sealed record pbScratchCardUseReward(int ID, int RewardID, int DropID, int NeedTimes);

/// <summary>A one-off prize list of an event (a table the newer game no longer has under this name).</summary>
public sealed record pbSpecialActivity(int ActivityID, int SDropID, int[] param);

public sealed record pbActivity_LoginReward(int ActivityID, int AddTime, int[] DropIdList);

public sealed record pbWatchAndWinBigReward(int ActivityID, int Reward, int DropID);

public sealed record pbWatchAndWinBigTime(int ActivityID, int Statge, long StartTime, long EndTime);
