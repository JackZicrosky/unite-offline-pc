using System.Globalization;

namespace SpiritUnite;

/// <summary>
/// The server's calendar. Normally real time shifted back by whole weeks, going round a four-week stretch of early 2025 so the battle pass,
/// shop and events never run out. With "events.date" (yyyy-mm-dd) and "events.days" in the settings file it goes round that stretch instead,
/// so the events of those days are on; ranked keeps its own season either way (see RankedMatch.FindCurrentSeason).
/// </summary>
public sealed class SeasonClock : TimeProvider
{
    private static readonly DateTimeOffset Start = new(2025, 1, 20, 0, 0, 0, TimeSpan.Zero);   // a Monday
    private static readonly TimeSpan Loop = TimeSpan.FromDays(28);
    private static readonly DateTimeOffset First = new(2021, 7, 21, 0, 0, 0, TimeSpan.Zero);
    private readonly TimeSpan shift;

    public SeasonClock()
    {
        shift = ShiftInto(Start, Loop);
        if (DateTimeOffset.TryParseExact(LocalSettings.Get("events.date", ""), "yyyy-MM-dd", CultureInfo.InvariantCulture, DateTimeStyles.AssumeUniversal, out var day) && day >= First && day < Start + Loop)
        {
            shift = ShiftInto(day, TimeSpan.FromDays(Math.Clamp(LocalSettings.Number("events.days", 7), 1, 60)));
        }
    }

    /// <summary>The normal calendar, whatever event days are chosen.</summary>
    public static DateTimeOffset Home => DateTimeOffset.UtcNow - ShiftInto(Start, Loop);

    public static bool TimeTravels => LocalSettings.Get("events.date", "").Length > 0;

    public override DateTimeOffset GetUtcNow() => DateTimeOffset.UtcNow - shift;   // fixed while the server runs: time never jumps mid-game

    private static TimeSpan ShiftInto(DateTimeOffset from, TimeSpan length) => TimeSpan.FromTicks((DateTimeOffset.UtcNow - from).Ticks / length.Ticks * length.Ticks);
}
