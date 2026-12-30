using LinqToDB;
using LinqToDB.Async;
using LinqToDB.Data;
using Microsoft.Extensions.Logging;
using SpiritUnite.Database.Models;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Databin;

/// <summary>
/// Duraludon is not part of this server. tools/remove_pokemon.py takes it out of the tables; this makes sure of it: the
/// server does not start with tables that still have it, and what a trainer already had of it leaves the save.
/// </summary>
public static class RemovedPokemon
{
    public const int PokemonId = 884;
    private const int FirstHolowear = 1006088400, LastHolowear = 1006088499;
    private const int Sticker = 1007003033;
    private const int OtherPokemon = 25;                              // Pikachu, where the save needs one

    private static readonly int[] Items = [1002004022, 1002004023, 1002004024, 1002004025, 1002009068, 1002009116, 1002010566, 1002010567, 1002010568, 1002010765, 1002010766, 1002010767, 1002100013];   // licence, trial cards, tokens

    public static bool IsHolowear(int id) => id is >= FirstHolowear and <= LastHolowear;

    /// <summary>Whether somebody played it in a stored match: its battle number, 100884, as it is written in the record.</summary>
    public static bool IsIn(byte[] record) => record.AsSpan().IndexOf([(byte)0x94, (byte)0x94, (byte)0x06]) >= 0;

    public static void Check(GameData gameData)
    {
        if (gameData.PokemonBase.Contains(PokemonId) || gameData.PokemonAvatarBase.Rows.Any(row => IsHolowear(row.PokemonAvatarId)))
        {
            throw new InvalidDataException("The game data tables still contain Duraludon: run tools/remove_pokemon.py server, then build the server again.");
        }
    }

    public static async Task CleanSavesAsync(DataOptions options, ILogger logger)
    {
        await using var database = new DataConnection(options);
        await using var transaction = await database.BeginTransactionAsync();
        var removed = await database.GetTable<RolePokemon>().DeleteAsync(row => row.PokemonId == PokemonId)
            + await database.GetTable<RolePokemonTimeLimited>().DeleteAsync(row => row.PokemonId == PokemonId)
            + await database.GetTable<RolePokemonUsed>().DeleteAsync(row => row.PokemonId == PokemonId)
            + await database.GetTable<RolePokemonCarryEquipment>().DeleteAsync(row => row.PokemonId == PokemonId)
            + await database.GetTable<RoleItem>().DeleteAsync(row => (row.ItemId >= FirstHolowear && row.ItemId <= LastHolowear) || row.ItemId == Sticker || Items.Contains(row.ItemId))
            + await database.ExecuteAsync($"DELETE FROM role_paster_time_limited WHERE paster_id BETWEEN {FirstHolowear} AND {LastHolowear}")
            + await database.ExecuteAsync($"DELETE FROM role_paster_spray WHERE paster_id BETWEEN {FirstHolowear} AND {LastHolowear}")
            + await database.ExecuteAsync($"DELETE FROM role_skill_effects_expand_pack WHERE pokemon_avatar_id BETWEEN {FirstHolowear} AND {LastHolowear}")
            + await database.ExecuteAsync($"DELETE FROM role_all_pkm_challenge WHERE pkm_id = {PokemonId}")
            + await database.ExecuteAsync($"DELETE FROM role_star_road_site WHERE cur_pokemon_id = {PokemonId}");
        await database.GetTable<Role>().Where(role => role.FollowPokemonId == PokemonId).Set(role => role.FollowPokemonId, OtherPokemon).UpdateAsync();
        await database.GetTable<Role>().Where(role => role.FirstPokemonId == PokemonId).Set(role => role.FirstPokemonId, OtherPokemon).UpdateAsync();

        foreach (var style in await database.GetTable<RoleProfileStyle>().ToArrayAsync())      // the trainer card
        {
            var card = pbCOMDT_PLAYER_CONTESTANT_INFO.Parser.ParseFrom(style.PlayerContestantInfo);
            var image = card.TrainerImageInfo;
            if (image is null || (image.PokemonId != PokemonId && image.PokemonEffect?.ResId != Sticker))
            {
                continue;
            }

            image.PokemonId = image.PokemonId == PokemonId ? 0 : image.PokemonId;
            image.PokemonEffect = image.PokemonEffect?.ResId == Sticker ? null : image.PokemonEffect;
            var bytes = Google.Protobuf.MessageExtensions.ToByteArray(card);
            removed += await database.GetTable<RoleProfileStyle>().Where(row => row.GameUlongUID == style.GameUlongUID)
                .Set(row => row.PlayerContestantInfo, bytes).UpdateAsync();
        }

        await transaction.CommitAsync();
        if (removed > 0)
        {
            logger.LogInformation("Duraludon left the saves: {Rows} entries removed", removed);
        }
    }
}
