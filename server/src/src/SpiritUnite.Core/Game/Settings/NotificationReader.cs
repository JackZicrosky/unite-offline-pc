using LinqToDB;
using LinqToDB.Async;
using LinqToDB.Data;
using SpiritUnite.Database.Models;
using SpiritUnite.Database.Repositories;
using SpiritUnite.Game.HeldItem;
using SpiritUnite.Game.Mail;
using SpiritUnite.Game.Role;

namespace SpiritUnite.Game.Settings;

/// <summary>The lobby's "Mark all as read" button: every NEW marker, unread mail, red dot and speech bubble of one player.
/// Nothing is claimed, opened or deleted.</summary>
public sealed class NotificationReader(DataOptions options, HeldItemManager heldItems, HeldItemRepository heldItemSlots, SettingsManager settings)
{
    /// <summary>The red dot number the button sends to mean "all of them" (the game's own numbers end at 285).</summary>
    public const int EveryRedDotID = 1_000_000;

    public async Task ReadAllAsync(LMNRoleInfo role)
    {
        var uid = role.GameUlongUID;
        role.ClearAllNewTags();
        await using (var database = new DataConnection(options))
        {
            await database.GetTable<RoleItem>().Where(row => row.GameUlongUID == uid && row.NewTag != 0).Set(row => row.NewTag, 0).UpdateAsync();
            await database.GetTable<RolePasterTimeLimited>().Where(row => row.GameUlongUID == uid && row.NewTag != 0).Set(row => row.NewTag, 0).UpdateAsync();
            await database.GetTable<RolePokemon>().Where(row => row.GameUlongUID == uid && row.NewTag != 0).Set(row => row.NewTag, 0).UpdateAsync();
            await database.GetTable<RolePokemonTimeLimited>().Where(row => row.GameUlongUID == uid && row.NewTag != 0).Set(row => row.NewTag, 0).UpdateAsync();
            await database.GetTable<RolePveChallengeBuff>().Where(row => row.GameUlongUID == uid && row.IsNewUnLock != 0).Set(row => row.IsNewUnLock, 0).UpdateAsync();
            await database.GetTable<RoleTowerDefense>().Where(row => row.GameUlongUID == uid && row.IsNewUnLock != 0).Set(row => row.IsNewUnLock, 0).UpdateAsync();
            await database.GetTable<RoleTowerDefenseBuff>().Where(row => row.GameUlongUID == uid && row.IsNewUnLock != 0).Set(row => row.IsNewUnLock, 0).UpdateAsync();
            await database.GetTable<RoleMail>().Where(row => row.GameUlongUID == uid && row.MailState == MailBox.Unread).Set(row => row.MailState, MailBox.Haveread).UpdateAsync();
        }

        foreach (var slotIndex in heldItems.UnlockedSlotIndexes(role))
        {
            await heldItemSlots.ClearSlotRedDotAsync(uid, slotIndex);
        }

        await settings.ClearAllNotificationsAsync(uid);
    }
}
