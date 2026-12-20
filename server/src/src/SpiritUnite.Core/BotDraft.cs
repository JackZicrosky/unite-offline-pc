using System.Globalization;

namespace SpiritUnite;

/// <summary>
/// Which Pokemon a bot picks. The role comes from the team (as before); within it, ranks lean on the tier list in ai-meta.txt, and from Veteran up
/// on what the other team is known to play: picks both teams can see (draft), or the player's own favourites from earlier matches (ai-memory.txt).
/// A hidden pick of the other team is never used.
/// </summary>
public static class BotDraft
{
    internal static readonly double[] TierTrust = [0, 0.3, 0.7, 1.1, 1.5, 2.0];   // Beginner .. Master
    private static readonly string[] Roles = ["Supporter", "AllRounder", "Attacker", "Defender", "Speedster"];   // occupation types 6 .. 10

    public static int RoleOf(string name) => Array.IndexOf(Roles, name) is >= 0 and var at ? at + 6 : 0;

    public static int Choose(IReadOnlyList<int> heroIDs, int rank, IReadOnlyCollection<int> knownEnemyRoles, Func<int, int> pokemonIdOf, Func<int, int> roleOf)
    {
        var lines = Read(Environment.GetEnvironmentVariable("UNITE_META"));
        var tiers = new Dictionary<int, double>();
        foreach (var (tier, value) in new[] { ("S", 2.0), ("A", 1.0), ("C", -1.0), ("D", -2.0) })
        {
            foreach (var entry in lines.GetValueOrDefault(tier, "").Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries))
            {
                if (int.TryParse(entry.Split(' ')[0], NumberStyles.None, CultureInfo.InvariantCulture, out var id))
                {
                    tiers[id] = value;
                }
            }
        }

        var wanted = rank >= 3 ? AnswersTo(lines, knownEnemyRoles) : [];
        var weights = heroIDs.Select(hero => Math.Exp(TierTrust[Math.Clamp(rank, 0, 5)] * tiers.GetValueOrDefault(pokemonIdOf(hero)) * 0.7) * (wanted.Contains(roleOf(hero)) ? 1.6 : 1)).ToArray();
        var roll = Random.Shared.NextDouble() * weights.Sum();
        for (var i = 0; i < weights.Length; i++)
        {
            roll -= weights[i];
            if (roll <= 0)
            {
                return heroIDs[i];
            }
        }

        return heroIDs[^1];
    }

    /// <summary>The roles to prefer when the other team has two or more of one role; also used to choose the role itself.</summary>
    public static HashSet<int> Answers(IReadOnlyCollection<int> knownEnemyRoles) => AnswersTo(Read(Environment.GetEnvironmentVariable("UNITE_META")), knownEnemyRoles);

    /// <summary>The Pokemon the player used in at least a third of the last matches (the bots' memory, kept on this PC only).</summary>
    public static int[] Favourites() =>
        !LocalSettings.On("ai.learning", true) ? [] :
        [.. Read(Environment.GetEnvironmentVariable("UN_AI_MEMORY")).Where(line => line.Key.StartsWith("hero.", StringComparison.Ordinal))
            .Select(line => (Hero: int.TryParse(line.Key[5..], out var hero) ? hero : 0, Share: int.TryParse(line.Value, out var share) ? share : 0))
            .Where(entry => entry.Hero > 0 && entry.Share >= 33).Select(entry => entry.Hero)];

    private static HashSet<int> AnswersTo(Dictionary<string, string> lines, IReadOnlyCollection<int> roles) =>
        [.. roles.CountBy(role => role).Where(entry => entry.Value >= 2).SelectMany(entry => lines.GetValueOrDefault(entry.Key is >= 6 and <= 10 ? Roles[entry.Key - 6] : "", "").Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries)).Select(RoleOf).Where(role => role > 0)];

    internal static Dictionary<string, string> Read(string? path)
    {
        var lines = new Dictionary<string, string>(StringComparer.Ordinal);
        try
        {
            foreach (var line in path is null || !File.Exists(path) ? [] : File.ReadAllLines(path))
            {
                var at = line.IndexOf('=');
                if (at > 0 && line[0] != '#')
                {
                    lines[line[..at].Trim()] = line[(at + 1)..].Trim();
                }
            }
        }
        catch (IOException)
        {
            // being written right now: this pick goes without it
        }

        return lines;
    }
}
