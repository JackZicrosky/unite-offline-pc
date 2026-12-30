using SpiritUnite.Database.Repositories;
using SpiritUnite.Databin;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Game.Activity;

/// <summary>Missions of the old events' mini-games that are not simply on for as long as the event is.</summary>
public sealed class MiniGameTasks(ActivityExchangeRepository repository, GameData gameData)
{
    /// <summary>Dice board: the two missions of the tile the trainer stands on, and since when.</summary>
    public const int BoardTaskSlot = 6, BoardTasks = 2, BoardTaskTime = 8;

    /// <summary>Solo Challenge: when the challenge missions were all done; from then on there is a random one every day.</summary>
    public const int ChallengeDoneSlot = 1;

    /// <summary>Boards: only the tile's missions, counted from the landing. Solo Challenge: also the random mission of the day.</summary>
    public async Task<ActiveActivityTask[]> ApplyAsync(ulong uid, ScheduledActivity[] open, ActiveActivityTask[] tasks, DateTimeOffset now)
    {
        foreach (var activity in open)
        {
            var type = (PB_ENUM_RES_ACTIVITY_TYPE)activity.Row.ActivityType;
            var id = activity.Row.ActivityID;
            if (type == PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeMonopoly)
            {
                var numbers = await MiniGames.LoadAsync(repository, uid, id);
                var since = DateTimeOffset.FromUnixTimeSeconds(numbers[BoardTaskTime]);
                tasks =
                [
                    .. tasks.Where(task => task.Activity.Row.ActivityID != id),
                    .. Enumerable.Range(BoardTaskSlot, BoardTasks)
                        .Select(slot => gameData.TaskBase.Find(numbers[slot]))
                        .OfType<pbTask_Base>()
                        .Select(task => new ActiveActivityTask(activity, task, since)),
                ];
            }
            else if (type == PB_ENUM_RES_ACTIVITY_TYPE.PbResActivityTypeFallingSkyTrainer
                && FindDailyRandom(uid, id, now) is { } random
                && (await MiniGames.LoadAsync(repository, uid, id))[ChallengeDoneSlot] != 0)
            {
                tasks = [.. tasks, new ActiveActivityTask(activity, random)];
            }
        }

        return tasks;
    }

    /// <summary>The same one for a trainer all day.</summary>
    public pbTask_Base? FindDailyRandom(ulong uid, int activityID, DateTimeOffset now)
    {
        var group = gameData.ActivityHeavenTrainerRandom.Find(activityID)?.GroupID ?? 0;
        pbTask_Base[] choices = group == 0 ? [] : [.. gameData.TaskBase.Rows.Where(task => task.GroupID == group).OrderBy(task => task.TaskID)];
        return choices.Length == 0 ? null : choices[new Random((int)(uid * 7919 + (ulong)(now.ToUnixTimeSeconds() / 86400) * 104729)).Next(choices.Length)];
    }
}
