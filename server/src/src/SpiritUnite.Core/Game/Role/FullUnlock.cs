using Microsoft.Extensions.Logging;
using SpiritUnite.Database.Repositories;
using SpiritUnite.Databin;
using SpiritUnite.Game.Bag;
using SpiritUnite.Game.HeldItem;
using SpiritUnite.Game.Pokemon;
using SpiritUnite.Game.Wallet;
using SpiritUnite.Packets.Messages;

namespace SpiritUnite.Game.Role;

/// <summary>
/// Private server: before every log-in, gives the trainer everything that can be owned and equipped, so nothing is
/// locked. Only adds what is missing; names, outfits and loadouts are never touched.
/// </summary>
public sealed class FullUnlock(
    GameData gameData,
    BagManager bag,
    BagRepository bagRepository,
    RoleRepository roleRepository,
    WalletManager wallets,
    TimeProvider clock,
    ILogger<FullUnlock> logger)
{
    private const long Placeholder = 20290101000000;   // rows dated later than this were never released
    private const long CoinFloor = 1_000_000, CoinTarget = 9_999_999;
    private const int EmblemCount = 10;
    private const int HeldItemConfig = 1;
    private const int CrystalPokemonBase = 0;

    private static readonly int[] StockedTypes =
    [
        (int)PB_ENUM_RES_OUTSIDEITEM_TYPE.PbResOutsideitemTypeAvatarStain,       // outfit colours
        (int)PB_ENUM_RES_OUTSIDEITEM_TYPE.PbResOutsideitemTypeSprayer,           // holowear sprays
        (int)PB_ENUM_RES_OUTSIDEITEM_TYPE.PbResOutsideitemTypeTraineritem,       // battle items
        (int)PB_ENUM_RES_OUTSIDEITEM_TYPE.PbResOutsideitemTypeTowerDefenseBuff,
        (int)PB_ENUM_RES_OUTSIDEITEM_TYPE.PbResOutsideitemTypeRenamecard,
    ];

    public async Task ApplyAsync(LMNRoleInfo role)
    {
        var uid = role.GameUlongUID;
        var now = clock.GetUtcNow().ToUnixTimeSeconds();
        var reason = (int)PB_ENUM_ENM_RESOURCE_CHG_REASON.PbEnmResourceChgReasonMail;

        RolePokemonInfo[] pokemon =
        [
            .. gameData.PokemonBase.Rows
                .Where(row => row.HideInBox == 0 && (row.OriginalForm == CrystalPokemonBase || row.OriginalForm == row.PokemonId))
                .Select(row => row.PokemonId).Distinct().Where(id => !role.OwnsPokemon(id))
                .Select(id => new RolePokemonInfo(id, now, reason, RolePokemonInfo.NoNewTag)),
        ];
        RoleItemInfo[] items =
        [
            .. Cosmetics().Distinct().Where(item => item.Id != 0 && !role.OwnsItem(item.Type, item.Id))
                .Select(item => new RoleItemInfo(item.Type, item.Id, now, RoleItemInfo.Permanent, 0)),
        ];

        if (gameData.HeldItemSystemConfig.Find(HeldItemConfig)?.MaxLevel is > 0 and var topGrade)
        {
            await bagRepository.CapItemLevelsAsync(uid, topGrade);
        }

        var ownedBag = (await bagRepository.LoadAsync(uid, RoleItemType.OutSideItem)).ToDictionary(item => item.ItemId);
        var ownedEmblems = (await bagRepository.LoadAsync(uid, RoleItemType.Badge)).Select(item => item.ItemId).ToHashSet();
        var maxLevel = gameData.HeldItemSystemConfig.Find(HeldItemConfig)?.MaxLevel ?? 1;
        BagGrant[] grants =
        [
            .. gameData.OutSideItemBase.Rows
                .Where(row => !ownedBag.ContainsKey(row.OutSideItemId))
                .Select(row => (Row: row, Count: CountOf(row)))
                .Where(entry => entry.Count > 0)
                .Select(entry => bag.CreateOutSideItemGrant(entry.Row.OutSideItemId, entry.Count) is { } grant
                    ? grant with { InitialLevel = entry.Row.OutSideItemCategory == BagManager.HeldItemCategory ? maxLevel : grant.InitialLevel, NewTag = 0 }
                    : null)
                .OfType<BagGrant>(),
            .. gameData.BadgeBase.Rows.Where(row => !ownedEmblems.Contains(row.BadgeId))
                .Select(row => bag.CreateBadgeGrant(row.BadgeId, EmblemCount)).OfType<BagGrant>().Select(grant => grant with { NewTag = 0 }),
        ];

        var wallet = await wallets.LoadAsync(uid);
        var coins = CoinID.WalletCoins.Where(coin => wallet.GetCoinVal(coin) < CoinFloor)
            .ToDictionary(coin => coin, coin => CoinTarget - wallet.GetCoinVal(coin));

        if (pokemon.Length + items.Length + grants.Length + coins.Count > 0)
        {
            var commit = await bagRepository.CommitAsync(uid, new BagChange { PokemonGrants = pokemon, ItemGrants = items, Grants = grants, CoinGrants = coins }, now);
            if (commit.Result != PB_ENUM_RES_ERROR_CODE.PbErrCommonSucc)
            {
                logger.LogError("Full unlock refused for uid {Uid}: {Result}", uid, commit.Result);
                return;
            }

            foreach (var item in items)
            {
                role.GrantItem(item.ItemType, item.ItemId, item.GainTime, item.TimeLimited, item.NewTag);
            }

            foreach (var entry in pokemon)
            {
                role.GrantPokemon(entry.PokemonId, entry.GainTime, entry.GainChannel);
            }

            logger.LogInformation("Full unlock for uid {Uid}: {Pokemon} Pokemon, {Items} cosmetics, {Grants} held items, emblems and bag items, {Coins} currencies",
                uid, pokemon.Length, items.Length, grants.Length, coins.Count);
        }

        // held items the game handed out itself start at level 1
        foreach (var held in ownedBag.Values.Where(item => item.Level < maxLevel
            && gameData.OutSideItemBase.Find(item.ItemId) is { OutSideItemCategory: BagManager.HeldItemCategory }))
        {
            await bagRepository.CommitAsync(uid, new BagChange { LevelUp = new BagLevelUp(held.ItemId, held.Level, maxLevel) }, now);
        }

        // trainer level high enough for every feature (held item slots, ranked, emblems, ...)
        var needed = gameData.SystemUnlock.Rows.Max(row => row.TrainerExp);
        if (role.RoleTotalExp < needed && await roleRepository.AddTotalExpAsync(uid, needed - role.RoleTotalExp) is { } total)
        {
            role.ApplyCommittedRoleTotalExp(total);
        }
    }

    private int CountOf(pbOutSideItem_Base row) =>
        row.OutSideItemCategory == BagManager.HeldItemCategory ? 1
        : row.OutSideItemId == HeldItemManager.HeldItemLevelUpConsumableId || StockedTypes.Contains(row.OutSideItemType)
            ? Math.Clamp(row.OutSideItemStackSize, 1, 999)
            : 0;

    private IEnumerable<(RoleItemType Type, int Id)> Cosmetics() =>
    [
        .. gameData.PokemonAvatarBase.Rows.Where(row => row.OnTime < Placeholder).Select(row => (RoleItemType.Paster, row.PokemonAvatarId)),
        .. gameData.AvatarItem.Rows.Where(row => row.AvatarName.Length + row.AvatarNameMale.Length + row.AvatarNameFemale.Length > 0)
            .Select(row => (RoleItemType.AvatarItem, row.AvatarItemId)),
        .. gameData.HeadIconBase.Rows.Where(row => row.OnTime < Placeholder).Select(row => (RoleItemType.HeadIcon, row.HeadIconID)),
        .. gameData.PersonStyleHeadFrame.Rows.Where(row => row.OnTime < Placeholder).Select(row => (RoleItemType.PersonStyleHeadFrame, row.HeadIconID)),
        .. gameData.LobbyBg.Rows.Where(row => row.LobbyBgID != gameData.DefaultLobbyBgId && row.OnTime < Placeholder).Select(row => (RoleItemType.LobbyBg, row.LobbyBgID)),
        .. gameData.ContestantCardDecoration.Rows.Where(row => row.OnTime < Placeholder).Select(row => (RoleItemType.ContestantCardDecoration, row.DecorationID)),
        .. gameData.SkillEffectExpandPackBase.Rows.Where(row => row.OnTime < Placeholder).Select(row => (RoleItemType.SkillEffectsExpandPack, row.SkillEffectsExpandPackID)),
        .. gameData.CardFace.Rows.Select(row => (RoleItemType.CardFace, row.CardFaceID)),
        .. gameData.CanopyBase.Rows.Select(row => (RoleItemType.Canopy, row.CanopyID)),
        .. gameData.PersonaliseButton.Rows.Select(row => (RoleItemType.NewPersonaliseButton, row.ButtonID)),
        .. gameData.GloryAnnounce.Rows.Select(row => (RoleItemType.GloryAnnounce, row.AnnounceID)),
    ];
}
