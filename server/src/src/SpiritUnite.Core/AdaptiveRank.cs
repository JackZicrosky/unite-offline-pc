using System.Globalization;
using System.Text;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite;

/// <summary>
/// Opponents that adapt to the player (ai.opponents = adaptive): a level between 0 (Beginner) and 5 (Master) that rises after wins and falls after
/// losses, more after clear ones, so that matches become close. In between two ranks the team is a mix of both. Kept in bot-level.txt on this PC.
/// </summary>
public static class AdaptiveRank
{
    public const string Name = "adaptive";
    private const double Highest = 5, SmallestStep = 0.2, StepPerShare = 4;
    private static readonly object Gate = new();

    private static string? FilePath =>
        Path.GetDirectoryName(Environment.GetEnvironmentVariable("UN_AI_MEMORY") ?? Environment.GetEnvironmentVariable("UNITE_SETTINGS")) is { Length: > 0 } folder
            ? Path.Combine(folder, "bot-level.txt") : null;

    // Two saves on one PC both have trainer 1: the name tells them apart.
    private static string KeyOf(ulong uid, string name) => $"{uid}-{Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(Encoding.UTF8.GetBytes(name)))[..8]}";

    public static double LevelOf(ulong uid, string name, int start)
    {
        lock (Gate)
        {
            return double.TryParse(BotDraft.Read(FilePath).GetValueOrDefault(KeyOf(uid, name)), NumberStyles.Float, CultureInfo.InvariantCulture, out var level)
                ? Math.Clamp(level, 0, Highest) : Math.Clamp(start, 0, (int)Highest);
        }
    }

    public static int RankFor(double level) => (int)Math.Floor(level) + (Random.Shared.NextDouble() < level - Math.Floor(level) ? 1 : 0);

    /// <summary>The level after a match: own share of all points, 50 % = even. A narrow win moves it by 0.2, 75 % of the points by a whole rank.</summary>
    public static double Next(double level, bool won, int own, int other)
    {
        var step = own + other <= 0 ? 0 : (own / (double)(own + other) - 0.5) * StepPerShare;
        step = won ? Math.Clamp(step, SmallestStep, 1) : Math.Clamp(step, -1, -SmallestStep);
        return Math.Clamp(level + step, 0, Highest);
    }

    /// <summary>The level for the next match; the first time it is the trainer's own rank.</summary>
    public static double Begin(ulong uid, string name, int start)
    {
        lock (Gate)
        {
            var level = LevelOf(uid, name, start);
            Save(uid, name, level);
            return level;
        }
    }

    public static (double Before, double After) Record(ulong uid, string name, bool won, int own, int other)
    {
        lock (Gate)
        {
            var before = LevelOf(uid, name, 2);
            var after = Next(before, won, own, other);
            Save(uid, name, after);
            return (before, after);
        }
    }

    private static void Save(ulong uid, string name, double level)
    {
        if (FilePath is not { } path)
        {
            return;
        }

        var lines = BotDraft.Read(path);
        lines[KeyOf(uid, name)] = level.ToString("0.00", CultureInfo.InvariantCulture);
        try
        {
            File.WriteAllLines(path, ["# How strong the opponents are that adapt to a trainer: 0 Beginner ... 5 Master. Delete a line to start again.", .. lines.Select(line => $"{line.Key} = {line.Value}")]);
        }
        catch (IOException)
        {
            // the next match counts again
        }
    }
}
