using System.Collections.Concurrent;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite;

/// <summary>
/// The player's own choices (bot ranks, hosting, event dates): "key = value" lines in the file UNITE_SETTINGS names, read again when it changes.
/// </summary>
public static class LocalSettings
{
    public const int RankStamp = 7700;   // written into a spare field of a bot (AchievementScore, then FakeLogicWorldID), read by engine/runtime/unite_ai.cpp
    private static readonly string[] Ranks = ["beginner", "great", "expert", "veteran", "ultra", "master"];
    private static readonly int[] TreeOfRank = [2, 2, 3, 3, 4, 4];   // the game's own decision trees: easy, normal, difficult
    private static readonly object Gate = new();
    private static Dictionary<string, string> values = new(StringComparer.OrdinalIgnoreCase);
    private static DateTime read;

    public static string Get(string key, string fallback)
    {
        var path = Environment.GetEnvironmentVariable("UNITE_SETTINGS");
        lock (Gate)
        {
            if (path is not null && File.Exists(path) && File.GetLastWriteTimeUtc(path) is var time && time != read)
            {
                try
                {
                    var next = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                    foreach (var line in File.ReadAllLines(path))
                    {
                        var text = line.Split('#')[0];
                        var at = text.IndexOf('=');
                        if (at > 0)
                        {
                            next[text[..at].Trim()] = text[(at + 1)..].Trim();
                        }
                    }

                    (values, read) = (next, time);
                }
                catch (IOException)
                {
                    // being written right now: the old values stay until the next look
                }
            }

            return values.TryGetValue(key, out var value) && value.Length > 0 ? value : fallback;
        }
    }

    public static bool On(string key, bool fallback) => Get(key, fallback ? "1" : "0") is "1" or "on" or "true";

    public static int Number(string key, int fallback) => int.TryParse(Get(key, ""), out var value) ? value : fallback;

    public static int RankOfTree(int aiLevel) => aiLevel switch { <= 1 => 0, 2 => 1, 3 => 2, _ => 4 };

    public static int TreeOf(int rankStamp) => rankStamp - RankStamp is >= 0 and < 6 and var rank ? TreeOfRank[rank] : 0;

    /// <summary>Gives every bot of a match its rank: ai.allies and ai.opponents (auto, random or a rank name), ai.mixed spreads a team by one rank.</summary>
    public static void StampRanks(pbCOMDT_MULTROOMMEMBER_INFO members, int autoRank)
    {
        var humanCamp = members.CampMem.FirstOrDefault(camp => camp.CampClient != Game.Room.MatchRoom.JudgeCamp && camp.MemInfo.Any(member => member.MemberDetail?.MemberOfAcnt is not null))?.CampClient;
        var player = members.CampMem.SelectMany(camp => camp.MemInfo).Select(member => member.MemberDetail?.MemberOfAcnt).FirstOrDefault(account => account is not null);
        var level = player is null || Get("ai.opponents", "auto") != AdaptiveRank.Name ? autoRank : AdaptiveRank.Begin(player.Uid, player.MemberName, autoRank);
        foreach (var camp in members.CampMem)
        {
            var wish = Get(camp.CampClient == humanCamp ? "ai.allies" : "ai.opponents", "auto").ToLowerInvariant();
            foreach (var (member, seat) in camp.MemInfo.Select((member, seat) => (member, seat)))
            {
                if (member.MemberDetail?.MemberOfNpc?.Detail is not { } npc || npc.AchievementScore >= RankStamp)
                {
                    continue;
                }

                var single = Get($"ai.{(camp.CampClient == humanCamp ? "ally" : "opponent")}{seat + 1}", "").ToLowerInvariant();   // one seat set by hand
                var rank = Array.IndexOf(Ranks, single) is >= 0 and var own ? own
                    : wish == AdaptiveRank.Name ? AdaptiveRank.RankFor(level)
                    : wish == "random" ? Random.Shared.Next(Ranks.Length)
                    : Array.IndexOf(Ranks, wish) is >= 0 and var named ? named : autoRank;
                if (On("ai.mixed", false) && single.Length == 0)
                {
                    rank += Random.Shared.Next(-1, 2);
                }

                npc.AchievementScore = RankStamp + Math.Clamp(rank, 0, Ranks.Length - 1);
            }
        }
    }
}
