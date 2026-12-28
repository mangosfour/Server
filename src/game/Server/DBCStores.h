/**
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * MaNGOS is a full featured server for World of Warcraft, supporting
 * the following clients: 1.12.x, 2.4.3, 3.3.5a, 4.3.4a and 5.4.8
 *
 * Copyright (C) 2005-2026 MaNGOS <https://www.getmangos.eu>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * World of Warcraft, and all World of Warcraft or Warcraft art, images,
 * and lore are copyrighted by Blizzard Entertainment, Inc.
 */

#ifndef MANGOS_DBCSTORES_H
#define MANGOS_DBCSTORES_H

#include "Common.h"
#include "DataStores/DBCStore.h"
#include "DBCStructure.h"

#include <list>

/**
 * Checks whether the specified client build is supported by the server.
 */
bool IsAcceptableClientBuild(uint32 build);

/**
 * Checks whether a connecting client's wire build is supported.
 *
 * Deliberately narrower than IsAcceptableClientBuild: that one validates DATA FILES, which the
 * 18414 client tags 18273, whereas this validates the CLIENT ITSELF and admits 18414 only. Do not
 * merge them -- see EXPECTED_MANGOSD_WIRE_BUILD in SharedDefines.h.
 */
bool IsAcceptableClientWireBuild(uint32 build);

/**
 * Returns a formatted list of supported client builds.
 */
std::string AcceptableClientBuildsListStr();

/**
 * Returns a formatted list of supported client wire builds.
 */
std::string AcceptableClientWireBuildsListStr();

/**
 * Returns the client build of the DBC files loaded at startup,
 * or 0 before LoadDBCStores has run.
 */
uint32 GetDBCLoadedBuild();

/**
 * This function checks to see if there is a valid locale file (component.wow-<locale>.txt)
 * and returns an index to the locale or -1 if not found
 * @PARAM dataPath full path to the data directory
 * @RETURN index number representing the location of the locale in the its structure,
 * LocaleNameStr in Common.cpp
 */
int ReadDBCLocale(const std::string sDataPath);

typedef std::list<uint32> SimpleFactionsList;

/**
 * Returns the faction team membership list for the specified faction id.
 */
SimpleFactionsList const* GetFactionTeamList(uint32 faction);

/**
 * Returns the localized pet family name for the specified family and locale.
 */
char const* GetPetName(uint32 petfamily, uint32 dbclang);

/**
 * Returns the talent point cost of the specified talent spell.
 */
uint32 GetTalentSpellCost(uint32 spellId);

/**
 * Returns the talent point cost for the specified talent spell position.
 */
uint32 GetTalentSpellCost(TalentSpellPos const* pos);

/**
 * Returns the talent spell position metadata for the specified spell id.
 */
TalentSpellPos const* GetTalentSpellPos(uint32 spellId);
SpellEffectEntry const* GetSpellEffectEntry(uint32 spellId, SpellEffectIndex effect);
/// All costs of a spell, or NULL if it has none
SpellPowerList const* GetSpellPowerList(uint32 spellId);

/// How the value of a spell effect grows with the level, NULL if it does not
SpellEffectScalingEntry const* GetSpellEffectScaling(uint32 effectId);
void RegisterCustomSpellEffect(uint32 spellId, SpellEffectIndex index, SpellEffectEntry const* effect);

int32 GetAreaFlagByAreaID(uint32 area_id);                  // -1 if not found
/**
 * Returns the default area flag associated with the specified map id.
 */
uint32 GetAreaFlagByMapId(uint32 mapid);

/**
 * Returns the WMO area entry matching the specified root, adt, and group identifiers.
 */
WMOAreaTableEntry const* GetWMOAreaTableEntryByTripple(int32 rootid, int32 adtid, int32 groupid);

/**
 * Returns the area table entry for the specified area id.
 */
AreaTableEntry const* GetAreaEntryByAreaID(uint32 area_id);

/**
 * Returns the area table entry for the specified area flag on the given map.
 */
AreaTableEntry const* GetAreaEntryByAreaFlagAndMap(uint32 area_flag, uint32 map_id);

/**
 * Returns the virtual map id that should be used for the specified map and zone.
 */
uint32 GetVirtualMapForMapAndZone(uint32 mapid, uint32 zoneId);

enum ContentLevels
{
    CONTENT_1_60 = 0,
    CONTENT_61_70,
    CONTENT_71_80,
    CONTENT_81_85,
    CONTENT_86_90,
    CONTENT_91_95,
};
ContentLevels GetContentLevelsForMapAndZone(uint32 mapId, uint32 zoneId);

/**
 * Returns the chat channel entry for the specified channel identifier.
 */
ChatChannelsEntry const* GetChannelEntryFor(uint32 channel_id);

/**
 * Returns the chat channel entry matching the specified channel name.
 */
ChatChannelsEntry const* GetChannelEntryFor(const std::string& name);

bool IsTotemCategoryCompatiableWith(uint32 itemTotemCategoryId, uint32 requiredTotemCategoryId);

/**
 * Converts local zone coordinates into map coordinates for the specified zone.
 */
bool Zone2MapCoordinates(float& x, float& y, uint32 zone);

/**
 * Converts map coordinates into local zone coordinates for the specified zone.
 */
bool Map2ZoneCoordinates(float& x, float& y, uint32 zone);

// Random character name for the creation screen's randomise button, or NULL when
// NameGen.dbc has no entry for that race/sex pair.
std::string const* GetRandomCharacterName(uint32 race, uint32 sex);

typedef std::map<uint32/*pair32(map,diff)*/, MapDifficultyEntry const*> MapDifficultyMap;
MapDifficultyEntry const* GetMapDifficultyData(uint32 mapId, Difficulty difficulty);
// The index GetMapDifficultyData answers from, keyed on INTERNAL 0-based modes.
// Exposed only so the reset scheduler can enumerate every tier that carries a global
// reset. It must not be joined against sMapDifficultyMap: that one is keyed on raw
// client DifficultyIDs, and no raw id except 0 equals its own internal mode.
MapDifficultyMap const& GetMapDifficultyLegacyMap();
// Raw client DifficultyID -> internal 0-based mode, or -1 if the id is not translated:
// LFR (7), 5-man challenge (8), scenarios (11, 12) and flexible (14). Challenge mode is
// the odd one out -- DUNGEON_DIFFICULTY_CHALLENGE exists, so a mapping to internal 2 is
// available and is deliberately NOT made, because no spawn on any challenge map carries
// bit 2 and admitting it would open an empty instance. See the note at the definition.
int32 ToInternalDifficulty(uint32 clientDifficultyId);
// Internal 0-based mode -> the RAW client DifficultyID to put ON THE WIRE.
//
// The inverse of ToInternalDifficulty is not a function -- several raw ids collapse to the
// same internal mode -- so the caller must say whether it is talking about a raid tier or a
// dungeon tier. That is exactly why the client keeps dungeon and raid difficulty in two
// separate fields with two separate opcodes.
//
// Every packet that reports a difficulty to the client MUST go through this. Retail never
// sends 0 for SMSG_SET_DUNGEON_DIFFICULTY: across 954 build-18414 captures the value set is
// exactly {1 x512, 2 x424, 8 x18}, and FrameXML/Constants.lua declares DIFFICULTY_DUNGEON_NORMAL = 1,
// DIFFICULTY_DUNGEON_HEROIC = 2, DIFFICULTY_DUNGEON_CHALLENGE = 8. The raid side is the same
// key space -- an observed SMSG_SET_RAID_DIFFICULTY body carries 9, which is a legacy
// 40-player raid and cannot be an internal mode at all, since those stop at 3.
uint32 ToClientDifficulty(Difficulty difficulty, bool isRaid);
// Internal mode -> raw client DifficultyID for a SPECIFIC map. Use this, not the fixed table
// above, for anything that reports a difficulty ALONGSIDE a map id -- raid lockouts, instance
// binds, calendar entries, reset warnings, transfer refusals. Eleven instanceable maps disagree
// with the fixed table: the seven 25-player-only TBC raids, canonicalised to internal 0 but
// shipping raw 4 (retail sends 4, as the SMSG_CALENDAR_RAID_LOCKOUT_REMOVED fixture for map 580
// pins), and the four legacy 40-player raids 169/409/469/531, which ship raw 9 -- Difficulty.dbc
// "40 Player" -- where the fixed table would call Molten Core a 10-player normal lockout.
uint32 ToClientDifficultyForMap(uint32 mapId, Difficulty difficulty, bool isRaid);
// Raw client DifficultyID -> internal mode, rejecting ids from the OTHER key space.
// Use this for anything arriving from the client: the opcode says which field is being
// set, so a raid id in a dungeon request is malformed, not translatable. A plain range
// check does not catch it -- raw 5 (10-player heroic raid) translates to internal 2 and
// would pass as DUNGEON_DIFFICULTY_CHALLENGE, which ToInternalDifficulty deliberately
// never produces.
int32 ToInternalDifficultyChecked(uint32 clientDifficultyId, bool isRaid);
// True when (mapId, clientDifficultyId) is a row the OLD raw-keyed reset scheduler could have
// written into `instance_reset`. A migration PREDICATE, not an accessor -- it returns no row, so it
// is not a way around the tree-wide ban on raw-keyed lookups. Used to tell a genuine stale raw row
// from an arbitrary out-of-range hand edit, which must not condemn a whole table.
bool IsLegacyRawResetKey(uint32 mapId, uint32 clientDifficultyId);
// True when a DungeonEncounter.dbc row applies at the given INTERNAL difficulty.
// That table's DifficultyID is a raw client id and must not be compared to a
// Difficulty directly; 0 there means "every difficulty of this map", not internal
// mode 0. Both encounter-credit sites must use this so they agree.
// mapId is required: whether a lower-tier encounter row applies depends on whether THIS map
// ships one of its own for the tier being asked about. See the definition.
bool EncounterDifficultyMatches(uint32 mapId, uint32 encounterDifficultyId, Difficulty difficulty);
void BuildMapSpawnModeMasks(std::map<uint32, uint32>& spawnMasks);

// natural order for difficulties up-down iteration
// difficulties for dungeons/battleground ordered in normal way
// and if more high version not exist must be used lesser version
// for raid order different:
// 10 man normal version must be used instead nonexistent 10 man heroic version
// 25 man normal version must be used instead nonexistent 25 man heroic version
inline Difficulty GetPrevDifficulty(Difficulty diff, bool isRaid)
{
    switch (diff)
    {
        default:
        case RAID_DIFFICULTY_10MAN_NORMAL:                  // == DUNGEON_DIFFICULTY_NORMAL == REGULAR_DIFFICULTY
            return REGULAR_DIFFICULTY;                      // return itself, caller code must properly check and not call for this case
        case RAID_DIFFICULTY_25MAN_NORMAL:                  // == DUNGEON_DIFFICULTY_HEROIC
            return RAID_DIFFICULTY_10MAN_NORMAL;
        case RAID_DIFFICULTY_10MAN_HEROIC:
            return isRaid ? RAID_DIFFICULTY_10MAN_NORMAL : DUNGEON_DIFFICULTY_HEROIC;
        case RAID_DIFFICULTY_25MAN_HEROIC:
            return isRaid ? RAID_DIFFICULTY_25MAN_NORMAL : RAID_DIFFICULTY_10MAN_HEROIC;
    }
}

uint32 const* /*[3]*/ GetTalentTabPages(uint32 cls);
std::vector<uint32> const* GetTalentTreeMasterySpells(uint32 talentTree);
std::vector<uint32> const* GetTalentTreePrimarySpells(uint32 talentTree);
uint32 GetTalentTreeRolesMask(uint32 talentTree);

/**
 * Checks whether a point lies inside the specified area trigger zone.
 */
bool IsPointInAreaTriggerZone(AreaTriggerEntry const* atEntry, uint32 mapid, float x, float y, float z, float delta = 0.0f);

PvPDifficultyEntry const* GetBattlegroundBracketByLevel(uint32 mapid, uint32 level);
PvPDifficultyEntry const* GetBattlegroundBracketById(uint32 mapid, BattleGroundBracketId id);

 uint32 GetCreatureModelRace(uint32 model_id);

float GetCurrencyPrecision(uint32 currencyId);

extern DBCStorage <AchievementEntry>             sAchievementStore;
extern DBCStorage <AchievementCriteriaEntry>     sAchievementCriteriaStore;
extern DBCStorage <AreaTableEntry>               sAreaStore;// recommend access using functions
extern DBCStorage <AreaGroupEntry>               sAreaGroupStore;
extern DBCStorage <AreaTriggerEntry>             sAreaTriggerStore;
extern DBCStorage <ArmorLocationEntry>           sArmorLocationStore;
extern DBCStorage <AuctionHouseEntry>            sAuctionHouseStore;
extern DBCStorage <BankBagSlotPricesEntry>       sBankBagSlotPricesStore;
extern DBCStorage <BarberShopStyleEntry>         sBarberShopStyleStore;
extern DBCStorage <BattlemasterListEntry>        sBattlemasterListStore;
extern DBCStorage <ChatChannelsEntry>            sChatChannelsStore; // -- accessed using function, no usable index
extern DBCStorage <CharStartOutfitEntry>         sCharStartOutfitStore;
extern DBCStorage <CharTitlesEntry>              sCharTitlesStore;
extern DBCStorage <ChrClassesEntry>              sChrClassesStore;
extern DBCStorage <ChrPowerTypesEntry>           sChrPowerTypesStore;
extern uint32 sChrClassXPowerTypesStore[MAX_CLASSES][MAX_POWERS];
extern uint32 sChrClassXPowerIndexStore[MAX_CLASSES][MAX_STORED_POWERS];
extern DBCStorage <ChrRacesEntry>                sChrRacesStore;
extern DBCStorage <CinematicSequencesEntry>      sCinematicSequencesStore;
extern DBCStorage <CreatureDisplayInfoEntry>     sCreatureDisplayInfoStore;
extern DBCStorage <CreatureDisplayInfoExtraEntry>sCreatureDisplayInfoExtraStore;
extern DBCStorage <CreatureFamilyEntry>          sCreatureFamilyStore;
extern DBCStorage <CreatureModelDataEntry>       sCreatureModelDataStore;
extern DBCStorage <CreatureSpellDataEntry>       sCreatureSpellDataStore;
extern DBCStorage <CreatureTypeEntry>            sCreatureTypeStore;
extern DBCStorage <CurrencyTypesEntry>           sCurrencyTypesStore;
extern DBCStorage <DestructibleModelDataEntry>   sDestructibleModelDataStore;
extern DBCStorage <DungeonEncounterEntry>        sDungeonEncounterStore;
extern DBCStorage <DurabilityCostsEntry>         sDurabilityCostsStore;
extern DBCStorage <DurabilityQualityEntry>       sDurabilityQualityStore;
extern DBCStorage <EmotesEntry>                  sEmotesStore;
extern DBCStorage <EmotesTextEntry>              sEmotesTextStore;
extern DBCStorage <FactionEntry>                 sFactionStore;
extern DBCStorage <FactionTemplateEntry>         sFactionTemplateStore;
extern DBCStorage <GameObjectDisplayInfoEntry>   sGameObjectDisplayInfoStore;
extern DBCStorage <GemPropertiesEntry>           sGemPropertiesStore;
extern DBCStorage <GlyphPropertiesEntry>         sGlyphPropertiesStore;
extern DBCStorage <GlyphSlotEntry>               sGlyphSlotStore;

extern DBCStorage <GtBarberShopCostBaseEntry>    sGtBarberShopCostBaseStore;
extern DBCStorage <GtCombatRatingsEntry>         sGtCombatRatingsStore;
extern DBCStorage <GtChanceToMeleeCritBaseEntry> sGtChanceToMeleeCritBaseStore;
extern DBCStorage <GtChanceToMeleeCritEntry>     sGtChanceToMeleeCritStore;
extern DBCStorage <GtChanceToSpellCritBaseEntry> sGtChanceToSpellCritBaseStore;
extern DBCStorage <GtChanceToSpellCritEntry>     sGtChanceToSpellCritStore;
extern DBCStorage <GtOCTClassCombatRatingScalarEntry> sGtOCTClassCombatRatingScalarStore;
// extern DBCStorage <GtOCTRegenMPEntry>            sGtOCTRegenMPStore; -- not used currently
extern DBCStorage <GtOCTHpPerStaminaEntry>       sGtOCTHpPerStaminaStore;
extern DBCStorage <GtRegenMPPerSptEntry>         sGtRegenMPPerSptStore;
extern DBCStorage <GtSpellScalingEntry>          sGtSpellScalingStore;
extern DBCStorage <GtOCTBaseHPByClassEntry>      sGtOCTBaseHPByClassStore;
extern DBCStorage <GtOCTBaseMPByClassEntry>      sGtOCTBaseMPByClassStore;
extern DBCStorage <HolidaysEntry>                sHolidaysStore;
extern DBCStorage <ItemArmorQualityEntry>        sItemArmorQualityStore;
extern DBCStorage <ItemArmorShieldEntry>         sItemArmorShieldStore;
extern DBCStorage <ItemArmorTotalEntry>          sItemArmorTotalStore;
extern DBCStorage <ItemBagFamilyEntry>           sItemBagFamilyStore;
extern DBCStorage <ItemClassEntry>               sItemClassStore;
extern DBCStorage <ItemDamageEntry>              sItemDamageAmmoStore;
extern DBCStorage <ItemDamageEntry>              sItemDamageOneHandStore;
extern DBCStorage <ItemDamageEntry>              sItemDamageOneHandCasterStore;
extern DBCStorage <ItemDamageEntry>              sItemDamageRangedStore;
extern DBCStorage <ItemDamageEntry>              sItemDamageThrownStore;
extern DBCStorage <ItemDamageEntry>              sItemDamageTwoHandStore;
extern DBCStorage <ItemDamageEntry>              sItemDamageTwoHandCasterStore;
extern DBCStorage <ItemDamageEntry>              sItemDamageWandStore;
// extern DBCStorage <ItemDisplayInfoEntry>      sItemDisplayInfoStore; -- not used currently
extern DBCStorage <ItemLimitCategoryEntry>       sItemLimitCategoryStore;
extern DBCStorage <ItemRandomPropertiesEntry>    sItemRandomPropertiesStore;
extern DBCStorage <ItemRandomSuffixEntry>        sItemRandomSuffixStore;
extern DBCStorage <ItemReforgeEntry>             sItemReforgeStore;
extern DBCStorage <ItemSetEntry>                 sItemSetStore;
extern DBCStorage <LfgDungeonsEntry>             sLfgDungeonsStore;
extern DBCStorage <LiquidTypeEntry>              sLiquidTypeStore;
extern DBCStorage <LockEntry>                    sLockStore;
extern DBCStorage <MailTemplateEntry>            sMailTemplateStore;
extern DBCStorage <MapEntry>                     sMapStore;
// extern DBCStorage <MapDifficultyEntry>           sMapDifficultyStore; -- use GetMapDifficultyData insteed
extern MapDifficultyMap                          sMapDifficultyMap;
extern DBCStorage <MovieEntry>                   sMovieStore;
extern DBCStorage <MountCapabilityEntry>         sMountCapabilityStore;
extern DBCStorage <MountTypeEntry>               sMountTypeStore;
extern DBCStorage <NumTalentsAtLevelEntry>       sNumTalentsAtLevelStore;
extern DBCStorage <OverrideSpellDataEntry>       sOverrideSpellDataStore;
extern DBCStorage <QuestFactionRewardEntry>      sQuestFactionRewardStore;
extern DBCStorage <QuestV2Entry>                 sQuestV2Store;
extern DBCStorage <QuestSortEntry>               sQuestSortStore;
extern DBCStorage <QuestXPLevel>                 sQuestXPLevelStore;
extern DBCStorage <NameGenEntry>                 sNameGenStore;
extern DBCStorage <PhaseEntry>                   sPhaseStore;
extern DBCStorage <PowerDisplayEntry>            sPowerDisplayStore;
// extern DBCStorage <PvPDifficultyEntry>           sPvPDifficultyStore; -- use GetBattlegroundSlotByLevel for access
extern DBCStorage <RandomPropertiesPointsEntry>  sRandomPropertiesPointsStore;
extern DBCStorage <ScalingStatDistributionEntry> sScalingStatDistributionStore;
extern DBCStorage <ScalingStatValuesEntry>       sScalingStatValuesStore;
extern DBCStorage <SkillLineEntry>               sSkillLineStore;
extern DBCStorage <SkillLineAbilityEntry>        sSkillLineAbilityStore;
extern DBCStorage <SkillRaceClassInfoEntry>      sSkillRaceClassInfoStore;
extern DBCStorage <SoundEntriesEntry>            sSoundEntriesStore;
extern DBCStorage <SpellCastTimesEntry>          sSpellCastTimesStore;
extern DBCStorage <SpellDifficultyEntry>         sSpellDifficultyStore;
extern DBCStorage <SpellDurationEntry>           sSpellDurationStore;
extern DBCStorage <SpellFocusObjectEntry>        sSpellFocusObjectStore;
extern DBCStorage <SpellItemEnchantmentEntry>    sSpellItemEnchantmentStore;
extern DBCStorage <SpellItemEnchantmentConditionEntry> sSpellItemEnchantmentConditionStore;
extern SpellCategoryStore                        sSpellCategoryStore;
extern PetFamilySpellsStore                      sPetFamilySpellsStore;
extern DBCStorage <SpellMiscEntry>               sSpellMiscStore;
extern DBCStorage <SpellRadiusEntry>             sSpellRadiusStore;
extern DBCStorage <SpellRangeEntry>              sSpellRangeStore;
extern DBCStorage <SpellRuneCostEntry>           sSpellRuneCostStore;
extern DBCStorage <SpellShapeshiftFormEntry>     sSpellShapeshiftFormStore;
extern DBCStorage <SpellEntry>                   sSpellStore;
extern DBCStorage <SpellAuraOptionsEntry>        sSpellAuraOptionsStore;
extern DBCStorage <SpellAuraRestrictionsEntry>   sSpellAuraRestrictionsStore;
extern DBCStorage <SpellCastingRequirementsEntry> sSpellCastingRequirementsStore;
extern DBCStorage <SpellCategoriesEntry>         sSpellCategoriesStore;
extern DBCStorage <SpellClassOptionsEntry>       sSpellClassOptionsStore;
extern DBCStorage <SpellCooldownsEntry>          sSpellCooldownsStore;
extern DBCStorage <SpellEffectEntry>             sSpellEffectStore;
extern DBCStorage <SpellEquippedItemsEntry>      sSpellEquippedItemsStore;
extern DBCStorage <SpellInterruptsEntry>         sSpellInterruptsStore;
extern DBCStorage <SpellLevelsEntry>             sSpellLevelsStore;
extern DBCStorage <SpellPowerEntry>              sSpellPowerStore;
//extern DBCStorage <SpellReagentsEntry>           sSpellReagentsStore;
extern DBCStorage <SpellScalingEntry>            sSpellScalingStore;
extern DBCStorage <SpellShapeshiftEntry>         sSpellShapeshiftStore;
extern DBCStorage <SpellTargetRestrictionsEntry> sSpellTargetRestrictionsStore;
extern DBCStorage <SpellTotemsEntry>             sSpellTotemsStore;
//extern DBCStorage <StableSlotPricesEntry>        sStableSlotPricesStore;
extern DBCStorage <SummonPropertiesEntry>        sSummonPropertiesStore;
extern DBCStorage <TalentEntry>                  sTalentStore;
extern DBCStorage <TalentTabEntry>               sTalentTabStore;
extern DBCStorage <TaxiNodesEntry>               sTaxiNodesStore;
extern DBCStorage <TaxiPathEntry>                sTaxiPathStore;
extern TaxiMask                                  sTaxiNodesMask;
extern TaxiMask                                  sOldContinentsNodesMask;
extern TaxiMask                                  sHordeTaxiNodesMask;
extern TaxiMask                                  sAllianceTaxiNodesMask;
extern TaxiMask                                  sDeathKnightTaxiNodesMask;
extern TaxiPathSetBySource                       sTaxiPathSetBySource;
extern TaxiPathNodesByPath                       sTaxiPathNodesByPath;
extern DBCStorage <TotemCategoryEntry>           sTotemCategoryStore;
extern TransportAnimationsByEntry                sTransportAnimationsByEntry;
extern DBCStorage <TransportAnimationEntry>      sTransportAnimationStore;
extern TransportRotationsByEntry                 sTransportRotationsByEntry;
extern DBCStorage <TransportRotationEntry>       sTransportRotationStore;
extern DBCStorage <VehicleEntry>                 sVehicleStore;
extern DBCStorage <VehicleSeatEntry>             sVehicleSeatStore;
extern DBCStorage <WMOAreaTableEntry>            sWMOAreaTableStore;
// extern DBCStorage <WorldMapAreaEntry>           sWorldMapAreaStore; -- use Zone2MapCoordinates and Map2ZoneCoordinates
extern DBCStorage <WorldMapOverlayEntry>         sWorldMapOverlayStore;
extern DBCStorage <WorldSafeLocsEntry>           sWorldSafeLocsStore;
extern DBCStorage <WorldPvPAreaEntry>            sWorldPvPAreaStore;

/**
 * Loads all required DBC stores from the specified data path.
 */
void LoadDBCStores(const std::string& dataPath);

// script support functions
 DBCStorage <SoundEntriesEntry>          const* GetSoundEntriesStore();
 DBCStorage <SpellEntry>                 const* GetSpellStore();
 DBCStorage <SpellRangeEntry>            const* GetSpellRangeStore();
 DBCStorage <FactionEntry>               const* GetFactionStore();
 DBCStorage <CreatureDisplayInfoEntry>   const* GetCreatureDisplayStore();
 DBCStorage <EmotesEntry>                const* GetEmotesStore();
 DBCStorage <EmotesTextEntry>            const* GetEmotesTextStore();

#endif
