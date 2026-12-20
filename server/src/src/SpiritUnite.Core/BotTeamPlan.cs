using System.Globalization;

namespace SpiritUnite;

/// <summary>
/// One plan for a whole team's bots: which Pokemon and which lane each takes, made at once (the bots "talk it over") instead of
/// one bot after another. The players' picks are fixed and planned around: their lane is theirs, their role is not taken twice,
/// and Pokemon that work well with theirs count more, most in their own lane. Aims for one of each role (attacker, all-rounder,
/// defender, speedster, supporter), a speedster or all-rounder in the jungle and a front line plus damage in each side lane.
/// The plan only changes when its inputs change (a player picks or moves), and a bot keeps what it shows unless the new team is
/// clearly better, so bots never keep swapping among themselves. Data: ai-meta.txt (tiers, tags, lanes, pairs).
/// </summary>
public static class BotTeamPlan
{
    public const int Top = 1, Jungle = 2, Bottom = 3;
    private const int Supporter = 6, AllRounder = 7, Attacker = 8, Defender = 9, Speedster = 10;
    private static readonly string[] TagNames = ["carry", "heal", "peel", "engage", "dive"];

    /// <summary>A bot to plan for. Key is the caller's; CurrentHero / CurrentLane what it shows now (0: nothing yet).</summary>
    public sealed record Seat(object Key, int CurrentHero, int CurrentLane, int Rank);

    /// <summary>A pick that is decided: a player's (planned around most) or a locked bot's.</summary>
    public sealed record Member(int HeroID, int Lane, bool IsPlayer);

    public sealed record Result(Dictionary<object, (int Hero, int Lane)> Picks, string Why);

    public static Result Plan(
        IReadOnlyList<Seat> seats,
        IReadOnlyList<Member> members,
        (int Top, int Jungle, int Bottom) capacity,
        IReadOnlyList<int> pool,
        Func<int, int> pokemonIdOf,
        Func<int, int> roleOf,
        Func<int, int> gameLaneOf,
        IReadOnlyCollection<int> knownEnemyRoles,
        int seed)
    {
        var meta = new Meta(BotDraft.Read(Environment.GetEnvironmentVariable("UNITE_META")));
        var picks = new Dictionary<object, (int Hero, int Lane)>();
        if (seats.Count == 0)
        {
            return new Result(picks, "");
        }

        var answers = BotDraft.Answers(knownEnemyRoles);
        var players = members.Where(member => member.IsPlayer && member.HeroID != 0).ToArray();

        double Noise(int hero) => ((uint)HashCode.Combine(seed, hero) % 1000) / 1000.0 - 0.5;   // same for the whole pick phase

        double LaneFit(int hero, int lane)
        {
            var id = pokemonIdOf(hero);
            if (meta.LaneOverride.TryGetValue(id, out var fixedLanes))
            {
                return fixedLanes.Contains(lane) ? 1.0 : lane == Jungle ? 0.1 : 0.55;
            }

            if (roleOf(hero) == Speedster)
            {
                return lane == Jungle ? 1.0 : 0.35;
            }

            if (lane == Jungle)
            {
                return meta.Junglers.Contains(id) ? 0.85 : 0.15;
            }

            var usual = gameLaneOf(hero);
            return usual == lane ? 1.0 : usual is Top or Bottom ? 0.75 : 0.6;
        }

        double Pair(int a, int b) => meta.Pair(pokemonIdOf(a), pokemonIdOf(b));

        double Single(Seat seat, int hero, int lane)
        {
            var score = 2.2 * LaneFit(hero, lane);
            score += 0.5 * BotDraft.TierTrust[Math.Clamp(seat.Rank, 0, 5)] * meta.Tier(pokemonIdOf(hero));
            score += 0.8 * Noise(hero);    // variety from match to match, fixed within one
            score += seat.Rank >= 3 && answers.Contains(roleOf(hero)) ? 0.4 : 0;
            foreach (var player in players)
            {
                score += Pair(hero, player.HeroID) * (player.Lane == lane ? 1.4 : 0.6);
            }

            foreach (var member in members.Where(member => !member.IsPlayer && member.HeroID != 0))
            {
                score += 0.3 * Pair(hero, member.HeroID) * (member.Lane == lane ? 2 : 1);
            }

            score += hero == seat.CurrentHero ? 0.9 : 0;    // what it already shows: only replaced for a clearly better team
            score += lane == seat.CurrentLane ? 0.2 : 0;
            return score;
        }

        // Lanes still open after the decided picks; a seat that cannot fit anywhere takes the emptiest lane.
        var room = new Dictionary<int, int>
        {
            [Top] = capacity.Top - members.Count(member => member.Lane == Top),
            [Jungle] = capacity.Jungle - members.Count(member => member.Lane == Jungle),
            [Bottom] = capacity.Bottom - members.Count(member => member.Lane == Bottom),
        };
        var laneSets = new List<int[]>();
        LaneSets(new int[seats.Count], 0, room, laneSets);
        if (laneSets.Count == 0)
        {
            laneSets.Add([.. seats.Select((_, at) => new[] { Top, Bottom, Jungle }[at % 3])]);
        }

        var fixedRoles = members.Where(member => member.HeroID != 0).Select(member => roleOf(member.HeroID)).ToList();
        var taken = members.Select(member => member.HeroID).ToHashSet();
        var free = pool.Where(hero => !taken.Contains(hero)).Distinct().ToArray();
        double best = double.NegativeInfinity;
        int[] bestHeroes = [];
        int[] bestLanes = [];
        foreach (var lanes in laneSets)
        {
            // each seat's best Pokemon of every role for its lane, two more of the best overall, and what it shows now
            var options = seats.Select((seat, at) =>
            {
                var scored = free.Select(hero => (Hero: hero, Score: Single(seat, hero, lanes[at]))).OrderByDescending(option => option.Score).ToArray();
                return scored.GroupBy(option => roleOf(option.Hero)).Select(role => role.First())
                    .Concat(scored.Take(2))
                    .Concat(scored.Where(option => option.Hero == seat.CurrentHero))
                    .DistinctBy(option => option.Hero)
                    .ToArray();
            }).ToArray();
            var chosen = new (int Hero, double Score)[seats.Count];
            Search(0);

            void Search(int at)
            {
                if (at == seats.Count)
                {
                    var total = chosen.Sum(option => option.Score) + Team(chosen.Select(option => option.Hero).ToArray(), lanes);
                    if (total > best)
                    {
                        best = total;
                        bestHeroes = [.. chosen.Select(option => option.Hero)];
                        bestLanes = [.. lanes];
                    }

                    return;
                }

                foreach (var option in options[at])
                {
                    if (chosen.Take(at).Any(other => other.Hero == option.Hero))
                    {
                        continue;
                    }

                    chosen[at] = option;
                    Search(at + 1);
                }
            }
        }

        double Team(int[] heroes, int[] lanes)
        {
            var roles = fixedRoles.Concat(heroes.Select(roleOf)).ToArray();
            var distinct = roles.Distinct().Count();
            var score = (1.6 * distinct) - (1.3 * (roles.Length - distinct));
            for (var i = 0; i < heroes.Length; i++)
            {
                for (var j = i + 1; j < heroes.Length; j++)
                {
                    score += 0.3 * Pair(heroes[i], heroes[j]) * (lanes[i] == lanes[j] ? 2 : 1);
                }
            }

            // a front line and damage in each side lane; jungle to a speedster or all-rounder
            var all = members.Where(member => member.HeroID != 0).Select(member => (member.HeroID, member.Lane))
                .Concat(heroes.Select((hero, at) => (HeroID: hero, Lane: lanes[at]))).ToArray();
            foreach (var lane in new[] { Top, Bottom })
            {
                var here = all.Where(entry => entry.Lane == lane).Select(entry => roleOf(entry.HeroID)).ToArray();
                if (here.Length >= 2)
                {
                    score += here.Any(role => role is Defender or Supporter or AllRounder) ? 0.6 : -0.6;
                    score += here.Any(role => role is Attacker or AllRounder or Speedster) ? 0.4 : -0.4;
                }
            }

            score += all.Where(entry => entry.Lane == Jungle).Select(entry => roleOf(entry.HeroID)).Any(role => role is Speedster or AllRounder) ? 0.5 : 0;
            return score;
        }

        for (var i = 0; i < seats.Count && i < bestHeroes.Length; i++)
        {
            picks[seats[i].Key] = (bestHeroes[i], bestLanes[i]);
        }

        var why = players.Length == 0
            ? "no player pick yet"
            : string.Join("; ", players.Select(player => $"good with {pokemonIdOf(player.HeroID)}: " + string.Join(",", free
                .Where(hero => hero != player.HeroID && Pair(hero, player.HeroID) >= 0.6)
                .OrderByDescending(hero => Pair(hero, player.HeroID))
                .Take(10)
                .Select(pokemonIdOf))));
        return new Result(picks, why);
    }

    private static void LaneSets(int[] lanes, int at, Dictionary<int, int> room, List<int[]> sets)
    {
        if (at == lanes.Length)
        {
            sets.Add([.. lanes]);
            return;
        }

        foreach (var lane in new[] { Top, Jungle, Bottom })
        {
            if (room[lane] <= 0)
            {
                continue;
            }

            room[lane]--;
            lanes[at] = lane;
            LaneSets(lanes, at + 1, room, sets);
            room[lane]++;
        }
    }

    private sealed class Meta
    {
        private readonly Dictionary<int, double> tiers = [];
        private readonly Dictionary<int, HashSet<string>> tags = [];
        private readonly Dictionary<(string, string), double> tagPairs = [];
        private readonly Dictionary<(int, int), double> duos = [];

        public HashSet<int> Junglers { get; } = [];

        public Dictionary<int, HashSet<int>> LaneOverride { get; } = [];

        public Meta(Dictionary<string, string> lines)
        {
            foreach (var (tier, value) in new[] { ("S", 2.0), ("A", 1.0), ("C", -1.0), ("D", -2.0) })
            {
                foreach (var id in Ids(lines.GetValueOrDefault(tier, "")))
                {
                    tiers[id] = value;
                }
            }

            foreach (var tag in TagNames)
            {
                foreach (var id in Ids(lines.GetValueOrDefault("tag." + tag, "")))
                {
                    (tags.TryGetValue(id, out var set) ? set : tags[id] = []).Add(tag);
                }
            }

            foreach (var (key, value) in lines.Where(line => line.Key.StartsWith("pair.", StringComparison.Ordinal)))
            {
                var parts = key[5..].Split('+');
                if (parts.Length == 2 && double.TryParse(value, NumberStyles.Float, CultureInfo.InvariantCulture, out var weight))
                {
                    tagPairs[(parts[0], parts[1])] = weight;
                    tagPairs[(parts[1], parts[0])] = weight;
                }
            }

            foreach (var duo in lines.GetValueOrDefault("duos", "").Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries))
            {
                var ids = duo.Split('&', StringSplitOptions.TrimEntries).Select(part => int.TryParse(part.Split(' ')[0], out var id) ? id : 0).ToArray();
                if (ids.Length == 2 && ids[0] > 0 && ids[1] > 0)
                {
                    duos[(ids[0], ids[1])] = 1.2;
                    duos[(ids[1], ids[0])] = 1.2;
                }
            }

            Junglers.UnionWith(Ids(lines.GetValueOrDefault("lane.jungle", "")));
            foreach (var (name, lane) in new[] { ("lane.top", Top), ("lane.bottom", Bottom), ("lane.sides", 0) })
            {
                foreach (var id in Ids(lines.GetValueOrDefault(name, "")))
                {
                    var set = LaneOverride.TryGetValue(id, out var have) ? have : LaneOverride[id] = [];
                    if (lane == 0)
                    {
                        set.Add(Top);
                        set.Add(Bottom);
                    }
                    else
                    {
                        set.Add(lane);
                    }
                }
            }
        }

        public double Tier(int id) => tiers.GetValueOrDefault(id);

        public double Pair(int a, int b)
        {
            if (duos.TryGetValue((a, b), out var duo))
            {
                return duo;
            }

            if (!tags.TryGetValue(a, out var ta) || !tags.TryGetValue(b, out var tb))
            {
                return 0;
            }

            var best = 0.0;
            var worst = 0.0;
            foreach (var x in ta)
            {
                foreach (var y in tb)
                {
                    var weight = tagPairs.GetValueOrDefault((x, y));
                    best = Math.Max(best, weight);
                    worst = Math.Min(worst, weight);
                }
            }

            return best > 0 ? best : worst;
        }

        private static IEnumerable<int> Ids(string list) =>
            list.Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries)
                .Select(entry => int.TryParse(entry.Split(' ')[0], NumberStyles.None, CultureInfo.InvariantCulture, out var id) ? id : 0)
                .Where(id => id > 0);
    }
}
