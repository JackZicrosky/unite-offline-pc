using Microsoft.Extensions.Logging;
using SpiritUnite.Database.Repositories;
using SpiritUnite.Game.Role;
using SpiritUnite.Game.Tasks;
using SpiritUnite.Packets;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Game.Activity;

/// <summary>Counts what event missions ask for outside battles: requests such as chatting or sharing, and spending.</summary>
public sealed class EventMissionRecorder
{
    private readonly ActivityManager activities;
    private readonly ActivityProgressPushes pushes;
    private readonly RoleInfoStore roles;
    private readonly ILogger<EventMissionRecorder> logger;

    public EventMissionRecorder(ActivityManager activities, ActivityProgressPushes pushes, RoleInfoStore roles, ILogger<EventMissionRecorder> logger)
    {
        (this.activities, this.pushes, this.roles, this.logger) = (activities, pushes, roles, logger);
        // after the payment's own transaction: the page asks for its missions again anyway
        WalletRepository.Spent += (uid, coinID, amount) => _ = Task.Run(() => RecordSpendingAsync(uid, coinID, amount));
    }

    private async Task RecordSpendingAsync(ulong uid, int coinID, long amount)
    {
        try
        {
            if (roles.Find(uid) is { } role)
            {
                await activities.RecordSpendingAsync(role, coinID, amount);
            }
        }
        catch (Exception error)
        {
            logger.LogWarning(error, "Spending of uid {Uid} was not counted for missions", uid);
        }
    }

    public async Task<GamePacket[]> RecordAsync(LMNRoleInfo role, params PB_ENUM_RES_CONDITION_ID[] goals)
    {
        var added = new List<GamePacket>();
        foreach (var goal in goals)
        {
            var progress = await activities.RecordConditionAsync(role, goal, 1);
            if (progress.UpdatedTasks.Length > 0)
            {
                logger.LogInformation("Uid {Uid}: {Goal} counts for missions {Tasks}", role.GameUlongUID, goal, string.Join(", ", progress.UpdatedTasks.Select(task => task.TaskId)));
                added.AddRange(await pushes.BuildAsync(role, progress));
            }
        }

        return [.. added];
    }

    /// <summary>The answer to a request, with the missions it moved.</summary>
    public async Task<GamePacket[]> AfterAsync(GamePacket request, GamePacket[] answer) =>
        EventMissionGoals.Requests.TryGetValue(request.MsgID, out var goals) && roles.Find(request.Uid) is { } role
            ? [.. answer, .. await RecordAsync(role, goals)]
            : answer;
}
