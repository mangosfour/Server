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

/**
 * @file Spell.cpp
 * @brief Spell casting and effect implementation
 *
 * This file implements the Spell class which handles spell casting:
 * - Spell validation and casting requirements
 * - Spell effect execution (damage, healing, summon, etc.)
 * - Spell targeting and area effects
 * - Spell cooldowns and resource costs
 * - Spell interruption and pushback
 * - Spell aura application
 * - Spell hit/miss calculations
 *
 * Spells are the primary combat mechanic in WoW, encompassing
 * abilities, talents, and item effects.
 *
 * @see Spell for the spell class
 * @see SpellAura for spell auras
 * @see SpellMgr for spell management
 */

#include "Spell.h"
#include "Database/DatabaseEnv.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Opcodes.h"
#include "Log.h"
#include "UpdateMask.h"
#include "World.h"
#include "ObjectMgr.h"
#include "SpellMgr.h"
#include "Player.h"
#include "Pet.h"
#include "Unit.h"
#include "DynamicObject.h"
#include "Group.h"
#include "UpdateData.h"
#include "MapManager.h"
#include "ObjectAccessor.h"
#include "CellImpl.h"
#include "Policies/Singleton.h"
#include "SharedDefines.h"
#include "LootMgr.h"

#include "BattleGround/BattleGround.h"
#include "Util.h"
#include "Chat.h"
#include "DB2Stores.h"
#include "SQLStorages.h"
#include "Vehicle.h"
#include "TemporarySummon.h"
#include "SQLStorages.h"
#include "DisableMgr.h"
#ifdef ENABLE_ELUNA
#include "LuaEngine.h"
#endif /* ENABLE_ELUNA */

namespace
{
    constexpr uint32 TranslateCastResultFor18414(uint32 result)
    {
        if (result <= 22)
            return result;
        if (result <= 118)
            return result + 1;
        if (result <= 162)
            return result + 2;
        if (result <= 164)
            return result + 4;
        if (result <= 202)
            return result + 9;
        return 254;
    }

    static_assert(TranslateCastResultFor18414(SPELL_FAILED_CANT_STEALTH) == 22);
    static_assert(TranslateCastResultFor18414(SPELL_FAILED_CASTER_AURASTATE) == 24);
    static_assert(TranslateCastResultFor18414(SPELL_FAILED_TARGET_IN_COMBAT) == 119);
    static_assert(TranslateCastResultFor18414(SPELL_FAILED_TARGET_IS_PLAYER) == 121);
    static_assert(TranslateCastResultFor18414(SPELL_FAILED_BM_OR_INVISGOD) == 164);
    static_assert(TranslateCastResultFor18414(SPELL_FAILED_EXPERT_RIDING_REQUIREMENT) == 167);
    static_assert(TranslateCastResultFor18414(SPELL_FAILED_ARTISAN_RIDING_REQUIREMENT) == 168);
    static_assert(TranslateCastResultFor18414(SPELL_FAILED_NOT_IDLE) == 174);
    static_assert(TranslateCastResultFor18414(SPELL_FAILED_NOT_IN_LFG_DUNGEON) == 211);
    static_assert(TranslateCastResultFor18414(SPELL_FAILED_UNKNOWN) == 254);
}

uint32 MopSpellPackets::ToClientCastResult(SpellCastResult result)
{
    return TranslateCastResultFor18414(uint32(result));
}

void MopSpellPackets::BuildCastFailed(WorldPacket& out, uint32 spellId,
    SpellCastResult result, uint8 castCount, bool isPetCastResult,
    CastFailedArguments const& arguments)
{
    out.Initialize(isPetCastResult ? SMSG_PET_CAST_FAILED : SMSG_CAST_FAILED, 18);

    uint32 const clientResult = ToClientCastResult(result);
    if (isPetCastResult)
        out << clientResult << spellId;
    else
        out << spellId << clientResult;
    out << castCount;

    // The pet reader stores the same two optional fields but consumes their
    // absence bits in the opposite order from the player-cast reader.
    if (isPetCastResult)
    {
        out.WriteBit(!arguments.hasArg18);
        out.WriteBit(!arguments.hasArg10);
    }
    else
    {
        out.WriteBit(!arguments.hasArg10);
        out.WriteBit(!arguments.hasArg18);
    }
    out.FlushBits();

    if (arguments.hasArg10)
        out << arguments.arg10;
    if (arguments.hasArg18)
        out << arguments.arg18;
}

bool MopSpellPackets::BuildSpellStart(WorldPacket& out, SpellStartPacket const& spell)
{
    if (spell.hasTargetString && spell.targetString.size() > 0x7F ||
        spell.targetMask > 0xFFFFF ||
        spell.runeCooldownCount > 7)
        return false;

    ObjectGuid unknownGuid;
    out.Initialize(SMSG_SPELL_START, 256);

    out.WriteBits(0, 24);                                  // miss count
    out.WriteGuidMask<5>(spell.casterGuid);
    out.WriteBit(true);                                    // unknown byte absent
    out.WriteBit(false);
    out.WriteGuidMask<4>(spell.casterUnitGuid);
    out.WriteGuidMask<2>(spell.casterGuid);
    out.WriteBits(spell.runeCooldownCount, 3);
    out.WriteGuidMask<2, 6>(spell.casterUnitGuid);
    out.WriteBits(0, 25);                                  // miss-type count
    out.WriteBits(0, 13);
    out.WriteGuidMask<4>(spell.casterGuid);
    out.WriteBits(0, 24);                                  // hit count
    out.WriteGuidMask<7>(spell.casterUnitGuid);
    out.WriteBit(spell.hasSourceLocation);
    out.WriteBits(spell.hasPredictedPower ? 1 : 0, 21);
    out.WriteGuidMask<3, 0, 1, 7, 2, 6, 4, 5>(spell.itemTargetGuid);
    out.WriteBit(!spell.hasElevation);
    out.WriteBit(!spell.hasTargetString);
    out.WriteBit(!spell.hasAmmoInventoryType);
    out.WriteBit(spell.hasDestinationLocation);
    out.WriteBit(true);                                    // unknown uint32 absent
    out.WriteGuidMask<3>(spell.casterGuid);
    if (spell.hasDestinationLocation)
        out.WriteGuidMask<1, 6, 2, 7, 0, 3, 5, 4>(spell.destinationTransportGuid);
    out.WriteBit(!spell.hasAmmoDisplayId);
    if (spell.hasSourceLocation)
        out.WriteGuidMask<4, 3, 5, 1, 7, 0, 6, 2>(spell.sourceTransportGuid);
    out.WriteBit(false);
    out.WriteGuidMask<6>(spell.casterGuid);
    out.WriteGuidMask<2, 1, 7, 6, 0, 5, 3, 4>(unknownGuid);
    out.WriteBit(spell.targetMask == 0);
    if (spell.targetMask)
        out.WriteBits(spell.targetMask, 20);
    out.WriteGuidMask<1>(spell.casterGuid);
    out.WriteBit(!spell.hasPredictedHeal);
    out.WriteBit(true);                                    // second unknown byte absent
    out.WriteBit(!spell.hasCastSchoolImmunities);
    out.WriteGuidMask<5>(spell.casterUnitGuid);
    out.WriteBit(false);
    out.WriteBits(0, 20);                                  // extra-target count
    out.WriteGuidMask<1, 4, 6, 7, 5, 3, 0, 2>(spell.targetGuid);
    out.WriteGuidMask<0>(spell.casterGuid);
    out.WriteGuidMask<3>(spell.casterUnitGuid);
    out.WriteBit(true);                                    // third unknown byte absent
    if (spell.hasTargetString)
        out.WriteBits(spell.targetString.size(), 7);
    out.WriteBit(!spell.hasCastImmunities);
    out.WriteGuidMask<1>(spell.casterUnitGuid);
    out.WriteBit(spell.hasVisualChain);
    out.WriteGuidMask<7>(spell.casterGuid);
    out.WriteBit(!spell.hasPredictedType);
    out.WriteGuidMask<0>(spell.casterUnitGuid);
    out.FlushBits();

    out.WriteGuidBytes<1, 7, 6, 0, 4, 2, 3, 5>(spell.itemTargetGuid);
    out.WriteGuidBytes<4, 5, 1, 7, 6, 3, 2, 0>(spell.targetGuid);
    out << spell.castTime;
    out.WriteGuidBytes<4, 5, 3, 2, 1, 6, 7, 0>(unknownGuid);
    if (spell.hasDestinationLocation)
    {
        out.WriteGuidBytes<4, 0, 5, 7, 1, 2, 3>(spell.destinationTransportGuid);
        out << spell.destinationY << spell.destinationZ;
        out.WriteGuidBytes<6>(spell.destinationTransportGuid);
        out << spell.destinationX;
    }
    if (spell.hasSourceLocation)
    {
        out.WriteGuidBytes<0, 5, 4, 7, 3, 6>(spell.sourceTransportGuid);
        out << spell.sourceX;
        out.WriteGuidBytes<2>(spell.sourceTransportGuid);
        out << spell.sourceZ;
        out.WriteGuidBytes<1>(spell.sourceTransportGuid);
        out << spell.sourceY;
    }
    out.WriteGuidBytes<4>(spell.casterGuid);
    if (spell.hasCastSchoolImmunities)
        out << spell.castSchoolImmunities;
    out.WriteGuidBytes<2>(spell.casterGuid);
    if (spell.hasCastImmunities)
        out << spell.castImmunities;
    if (spell.hasVisualChain)
        out << spell.visualChainFirst << spell.visualChainSecond;
    if (spell.hasPredictedPower)
        out << spell.predictedPower << spell.predictedPowerType;
    out << spell.castFlags;
    out.WriteGuidBytes<5, 7, 1>(spell.casterGuid);
    out << spell.castCount;
    out.WriteGuidBytes<7, 0>(spell.casterUnitGuid);
    out.WriteGuidBytes<6, 0>(spell.casterGuid);
    out.WriteGuidBytes<1>(spell.casterUnitGuid);
    if (spell.hasAmmoInventoryType)
        out << spell.ammoInventoryType;
    if (spell.hasPredictedHeal)
        out << spell.predictedHeal;
    out.WriteGuidBytes<6, 3>(spell.casterUnitGuid);
    out << spell.spellId;
    if (spell.hasAmmoDisplayId)
        out << spell.ammoDisplayId;
    out.WriteGuidBytes<4, 5, 2>(spell.casterUnitGuid);
    if (spell.hasTargetString)
        out.append(spell.targetString.data(), spell.targetString.size());
    if (spell.hasPredictedType)
        out << spell.predictedType;
    out.WriteGuidBytes<3>(spell.casterGuid);
    if (spell.hasElevation)
        out << spell.elevation;
    for (uint8 i = 0; i < spell.runeCooldownCount; ++i)
        out << spell.runeCooldowns[i];
    return true;
}

bool MopSpellPackets::BuildSpellGo(WorldPacket& out, SpellGoPacket const& spell)
{
    if ((spell.hasTargetString && spell.targetString.size() > 0x7F) ||
        spell.targetMask > 0xFFFFF ||
        spell.runeCooldownCount > 7 ||
        spell.hitGuids.size() > 0xFFFFFF ||
        spell.misses.size() > 0xFFFFFF)
        return false;

    for (SpellGoMiss const& miss : spell.misses)
    {
        if (miss.reason > 0xF ||
            (miss.reason == SPELL_MISS_REFLECT && miss.reflectResult > 0xF))
            return false;
    }

    ObjectGuid auxiliaryGuid;
    out.Initialize(SMSG_SPELL_GO, 512);

    out.WriteGuidMask<2>(spell.casterUnitGuid);
    out.WriteBit(!spell.hasAmmoInventoryType);
    out.WriteBit(spell.hasSourceLocation);
    out.WriteGuidMask<2>(spell.casterGuid);
    if (spell.hasSourceLocation)
        out.WriteGuidMask<3, 7, 4, 2, 0, 6, 1, 5>(spell.sourceTransportGuid);
    out.WriteGuidMask<6>(spell.casterGuid);
    out.WriteBit(!spell.hasDestinationTrailingByte);
    out.WriteGuidMask<7>(spell.casterUnitGuid);
    out.WriteBits(0, 20);                                  // extra-target count
    out.WriteBits(spell.misses.size(), 25);                 // miss-type count
    out.WriteBits(spell.misses.size(), 24);                 // missed GUID count
    out.WriteGuidMask<1>(spell.casterUnitGuid);
    out.WriteGuidMask<0>(spell.casterGuid);
    out.WriteBits(0, 13);
    for (SpellGoMiss const& miss : spell.misses)
        out.WriteGuidMask<1, 3, 6, 4, 5, 2, 0, 7>(miss.guid);
    out.WriteGuidMask<5>(spell.casterUnitGuid);
    out.WriteBit(false);
    out.WriteBit(false);
    out.WriteBit(!spell.hasTargetString);
    out.WriteGuidMask<7, 2, 1, 3, 6, 0, 5, 4>(spell.itemTargetGuid);
    out.WriteGuidMask<7>(spell.casterGuid);
    out.WriteGuidMask<0, 6, 5, 7, 4, 2, 3, 1>(spell.targetGuid);
    out.WriteBit(!spell.hasRuneStateBefore);
    out.WriteBits(spell.hasPredictedPower ? 1 : 0, 21);
    out.WriteGuidMask<1>(spell.casterGuid);
    out.WriteBit(!spell.hasPredictedType);
    out.WriteBit(spell.targetMask == 0);
    out.WriteGuidMask<3>(spell.casterUnitGuid);
    if (spell.hasTargetString)
        out.WriteBits(spell.targetString.size(), 7);
    out.WriteBit(!spell.hasPredictedHeal);
    out.WriteBit(false);                                   // power-data array absent
    out.WriteBit(!spell.hasCastImmunities);
    out.WriteGuidMask<6>(spell.casterUnitGuid);
    out.WriteBit(false);
    out.WriteBit(spell.hasVisualChain);
    out.WriteGuidMask<7, 6, 1, 2, 0, 5, 3, 4>(auxiliaryGuid);
    out.WriteBit(!spell.hasDelay);
    out.WriteBit(!spell.hasCastSchoolImmunities);
    out.WriteBits(spell.runeCooldownCount, 3);
    out.WriteGuidMask<0>(spell.casterUnitGuid);
    for (SpellGoMiss const& miss : spell.misses)
    {
        out.WriteBits(miss.reason, 4);
        if (miss.reason == SPELL_MISS_REFLECT)
            out.WriteBits(miss.reflectResult, 4);
    }
    if (spell.targetMask)
        out.WriteBits(spell.targetMask, 20);
    out.WriteBit(!spell.hasElevation);
    out.WriteBit(!spell.hasRuneStateAfter);
    out.WriteGuidMask<4>(spell.casterGuid);
    out.WriteBit(!spell.hasAmmoDisplayId);
    out.WriteBit(spell.hasDestinationLocation);
    out.WriteGuidMask<5>(spell.casterGuid);
    out.WriteBits(spell.hitGuids.size(), 24);
    if (spell.hasDestinationLocation)
        out.WriteGuidMask<0, 3, 2, 1, 4, 5, 6, 7>(spell.destinationTransportGuid);
    out.WriteGuidMask<4>(spell.casterUnitGuid);
    for (ObjectGuid const& hit : spell.hitGuids)
        out.WriteGuidMask<2, 7, 1, 6, 4, 5, 0, 3>(hit);
    out.WriteGuidMask<3>(spell.casterGuid);
    out.FlushBits();

    out.WriteGuidBytes<5, 2, 1, 6, 0, 3, 4, 7>(spell.targetGuid);
    out.WriteGuidBytes<5, 2, 0, 6, 7, 3, 1, 4>(spell.itemTargetGuid);
    out.WriteGuidBytes<2>(spell.casterGuid);
    for (ObjectGuid const& hit : spell.hitGuids)
        out.WriteGuidBytes<0, 6, 2, 7, 5, 4, 3, 1>(hit);
    out.WriteGuidBytes<6, 2, 7, 1, 4, 3, 5, 0>(auxiliaryGuid);
    if (spell.hasDelay)
        out << spell.delay;
    out << spell.timestamp;
    for (SpellGoMiss const& miss : spell.misses)
        out.WriteGuidBytes<4, 2, 0, 6, 7, 5, 1, 3>(miss.guid);
    if (spell.hasDestinationLocation)
    {
        out << spell.destinationZ << spell.destinationY;
        out.WriteGuidBytes<4, 5, 7, 6, 1, 2>(spell.destinationTransportGuid);
        out << spell.destinationX;
        out.WriteGuidBytes<0, 3>(spell.destinationTransportGuid);
    }
    out.WriteGuidBytes<6>(spell.casterGuid);
    out.WriteGuidBytes<7>(spell.casterUnitGuid);
    out.WriteGuidBytes<1>(spell.casterGuid);
    if (spell.hasVisualChain)
        out << spell.visualChainFirst << spell.visualChainSecond;
    out << spell.castFlags;
    if (spell.hasSourceLocation)
    {
        out.WriteGuidBytes<2>(spell.sourceTransportGuid);
        out << spell.sourceY << spell.sourceX;
        out.WriteGuidBytes<6, 5, 1, 7>(spell.sourceTransportGuid);
        out << spell.sourceZ;
        out.WriteGuidBytes<3, 0, 4>(spell.sourceTransportGuid);
    }
    out.WriteGuidBytes<6>(spell.casterUnitGuid);
    if (spell.hasPredictedType)
        out << spell.predictedType;
    out.WriteGuidBytes<4>(spell.casterGuid);
    if (spell.hasCastSchoolImmunities)
        out << spell.castSchoolImmunities;
    if (spell.hasCastImmunities)
        out << spell.castImmunities;
    if (spell.hasAmmoDisplayId)
        out << spell.ammoDisplayId;
    out.WriteGuidBytes<1>(spell.casterUnitGuid);
    if (spell.hasAmmoInventoryType)
        out << spell.ammoInventoryType;
    if (spell.hasPredictedPower)
        out << spell.predictedPowerType << spell.predictedPower;
    if (spell.hasRuneStateAfter)
        out << spell.runeStateAfter;
    for (uint8 i = 0; i < spell.runeCooldownCount; ++i)
        out << spell.runeCooldowns[i];
    if (spell.hasRuneStateBefore)
        out << spell.runeStateBefore;
    out.WriteGuidBytes<0>(spell.casterGuid);
    if (spell.hasDestinationTrailingByte)
        out << spell.destinationTrailingByte;
    if (spell.hasPredictedHeal)
        out << spell.predictedHeal;
    out << spell.castCount;
    out.WriteGuidBytes<5>(spell.casterGuid);
    out.WriteGuidBytes<2>(spell.casterUnitGuid);
    out.WriteGuidBytes<3>(spell.casterGuid);
    out.WriteGuidBytes<5>(spell.casterUnitGuid);
    if (spell.hasTargetString)
        out.append(spell.targetString.data(), spell.targetString.size());
    out << spell.spellId;
    if (spell.hasElevation)
        out << spell.elevation;
    out.WriteGuidBytes<0, 3, 4>(spell.casterUnitGuid);
    out.WriteGuidBytes<7>(spell.casterGuid);
    return true;
}

/**
 * @brief Sends the cast result for this spell to the appropriate receiver.
 *
 * @param result The cast result code.
 */
void Spell::SendCastResult(SpellCastResult result)
{
    if (result == SPELL_CAST_OK)
    {
        return;
    }

    if (m_caster->GetTypeId() != TYPEID_PLAYER)
    {
        return;
    }

    if (((Player*)m_caster)->GetSession()->PlayerLoading()) // don't send cast results at loading time
    {
        return;
    }

    SendCastResult((Player*)m_caster, m_spellInfo, m_cast_count, result);
}

/**
 * @brief Sends a cast result packet for a specific player and spell.
 *
 * @param caster The player receiving the result.
 * @param spellInfo The spell being reported.
 * @param result The cast result code.
 */
void Spell::SendCastResult(Player* caster, SpellEntry const* spellInfo, uint8 cast_count, SpellCastResult result, bool isPetCastResult /*=false*/)
{
    if (result == SPELL_CAST_OK)
    {
        return;
    }

    SpellCastResult const reportedResult =
        !IsPassiveSpell(spellInfo) ? result : SPELL_FAILED_DONT_REPORT;
    MopSpellPackets::CastFailedArguments arguments;
    auto addPrimary = [&arguments](uint32 value)
    {
        if (!arguments.hasArg18)
        {
            arguments.hasArg18 = true;
            arguments.arg18 = value;
        }
        else
        {
            arguments.hasArg10 = true;
            arguments.arg10 = value;
        }
    };
    auto setSecondary = [&arguments](uint32 value)
    {
        arguments.hasArg10 = true;
        arguments.arg10 = value;
    };

    switch (reportedResult)
    {
        case SPELL_FAILED_NOT_READY:
            // The 18414 presenter does not consume the legacy cooldown flag.
            break;
        case SPELL_FAILED_REQUIRES_SPELL_FOCUS:
            addPrimary(spellInfo->GetRequiresSpellFocus());
            break;
        case SPELL_FAILED_REQUIRES_AREA:                    // AreaTable.dbc id
            // hardcode areas limitation case
            switch (spellInfo->ID)
            {
                case 41617:                                 // Cenarion Mana Salve
                case 41619:                                 // Cenarion Healing Salve
                    addPrimary(3905);
                    break;
                case 41618:                                 // Bottled Nethergon Energy
                case 41620:                                 // Bottled Nethergon Vapor
                    addPrimary(3842);
                    break;
                case 45373:                                 // Bloodberry Elixir
                    addPrimary(4075);
                    break;
                default:                                    // default case (don't must be)
                    addPrimary(0);
                    break;
            }
            break;
        case SPELL_FAILED_TOTEMS:
            {
                SpellTotemsEntry const* totems = spellInfo->GetSpellTotems();
                for(int i = 0; i < MAX_SPELL_TOTEMS; ++i)
                    if (totems && totems->Totem[i])
                    {
                        addPrimary(totems->Totem[i]);
                    }
            }
            break;
        case SPELL_FAILED_TOTEM_CATEGORY:
            {
                SpellTotemsEntry const* totems = spellInfo->GetSpellTotems();
                for(int i = 0; i < MAX_SPELL_TOTEM_CATEGORIES; ++i)
                    if (totems && totems->RequiredTotemCategoryID[i])
                    {
                        addPrimary(totems->RequiredTotemCategoryID[i]);
                    }
            }
            break;
        case SPELL_FAILED_EQUIPPED_ITEM_CLASS:
        case SPELL_FAILED_EQUIPPED_ITEM_CLASS_MAINHAND:
        case SPELL_FAILED_EQUIPPED_ITEM_CLASS_OFFHAND:
        {
            SpellEquippedItemsEntry const* eqItems = spellInfo->GetSpellEquippedItems();
            addPrimary(uint32(eqItems ? eqItems->EquippedItemClass : -1));
            setSecondary(uint32(eqItems ? eqItems->EquippedItemSubclass : 0));
            break;
        }
        case SPELL_FAILED_PREVENTED_BY_MECHANIC:
            addPrimary(0);                                 // SpellMechanic.dbc id
            break;
        case SPELL_FAILED_CUSTOM_ERROR:
            addPrimary(0);                                 // custom error id (see enum SpellCastResultCustom)
            break;
        case SPELL_FAILED_NEED_EXOTIC_AMMO:
        {
            SpellEquippedItemsEntry const* eqItems = spellInfo->GetSpellEquippedItems();
            addPrimary(uint32(eqItems ? eqItems->EquippedItemSubclass : 0));
            break;
        }
        case SPELL_FAILED_REAGENTS:
            addPrimary(0);                                 // item id
            break;
        case SPELL_FAILED_NEED_MORE_ITEMS:
            addPrimary(0);                                 // item id
            setSecondary(0);                               // item count
            break;
        case SPELL_FAILED_MIN_SKILL:
            addPrimary(0);                                 // SkillLine.dbc id
            setSecondary(0);                               // required skill value
            break;
        case SPELL_FAILED_TOO_MANY_OF_ITEM:
            addPrimary(0);                                 // ItemLimitCategory.dbc id
            break;
        case SPELL_FAILED_FISHING_TOO_LOW:
            addPrimary(0);                                 // required fishing skill
            break;
        default:
            break;
    }

    WorldPacket data;
    MopSpellPackets::BuildCastFailed(data, spellInfo->ID, reportedResult,
        cast_count, isPetCastResult, arguments);
    caster->GetSession()->SendPacket(&data);
}

/**
 * @brief Sends the spell start packet for visible casts.
 */
void Spell::SendSpellStart()
{
    if (!IsNeedSendToClient())
    {
        return;
    }

    DEBUG_FILTER_LOG(LOG_FILTER_SPELL_CAST, "Sending SMSG_SPELL_START id=%u", m_spellInfo->ID);

    uint32 castFlags = CAST_FLAG_HAS_TRAJECTORY;
    if (m_spellInfo->RuneCostID)
    {
        castFlags |= CAST_FLAG_UNKNOWN19;
    }

    if ((m_caster->GetTypeId() == TYPEID_PLAYER ||
        m_caster->GetTypeId() == TYPEID_UNIT && ((Creature*)m_caster)->IsPet()) &&
        m_powerType != POWER_HEALTH)
        castFlags |= CAST_FLAG_PREDICTED_POWER;

    if (m_casttime && (IsSpellHaveEffect(m_spellInfo, SPELL_EFFECT_HEAL) || IsSpellHaveEffect(m_spellInfo, SPELL_EFFECT_HEAL_PCT)) ||
        IsSpellHaveAura(m_spellInfo, SPELL_AURA_PERIODIC_HEAL))
        {
            castFlags |= CAST_FLAG_HEAL_PREDICTION;
        }

    MopSpellPackets::SpellStartPacket spell;
    spell.casterGuid = m_CastItem ? m_CastItem->GetObjectGuid() : m_caster->GetObjectGuid();
    spell.casterUnitGuid = m_caster->GetObjectGuid();
    spell.targetGuid = m_targets.getObjectTargetGuid();
    spell.itemTargetGuid = m_targets.getItemTargetGuid();
    spell.hasSourceLocation = (m_targets.m_targetMask & TARGET_FLAG_SOURCE_LOCATION) != 0;
    spell.sourceTransportGuid = m_targets.getSourceTransportGuid();
    m_targets.getSource(spell.sourceX, spell.sourceY, spell.sourceZ);
    spell.hasDestinationLocation = (m_targets.m_targetMask & TARGET_FLAG_DEST_LOCATION) != 0;
    spell.destinationTransportGuid = m_targets.getDestinationTransportGuid();
    m_targets.getDestination(spell.destinationX, spell.destinationY, spell.destinationZ);
    spell.targetMask = m_targets.m_targetMask;
    if (m_targets.m_targetMask & TARGET_FLAG_STRING)
    {
        spell.hasTargetString = true;
        spell.targetString = m_targets.m_strTarget;
    }
    spell.castTime = m_casttime;
    spell.castFlags = castFlags;
    spell.castCount = m_cast_count;
    spell.spellId = m_spellInfo->ID;

    spell.hasPredictedPower = (castFlags & CAST_FLAG_PREDICTED_POWER) != 0;
    if (spell.hasPredictedPower)
    {
        spell.predictedPower = m_caster->GetPower(Powers(m_powerType));
        spell.predictedPowerType = uint8(m_powerType);
    }

    if ((castFlags & CAST_FLAG_PREDICTED_RUNES) && m_caster->GetTypeId() == TYPEID_PLAYER)
    {
        Player* player = static_cast<Player*>(m_caster);
        spell.runeCooldownCount = uint8(std::min<uint32>(MAX_RUNES, 7));
        for (uint8 i = 0; i < spell.runeCooldownCount; ++i)
            spell.runeCooldowns[i] = player->GetRuneCooldownFraction(i);
    }

    spell.hasCastSchoolImmunities = (castFlags & CAST_FLAG_IMMUNITY) != 0;
    spell.hasCastImmunities = (castFlags & CAST_FLAG_IMMUNITY) != 0;
    spell.hasVisualChain = (castFlags & CAST_FLAG_VISUAL_CHAIN) != 0;
    spell.hasElevation = (castFlags & CAST_FLAG_ADJUST_MISSILE) != 0;
    spell.elevation = m_targets.GetElevation();

    if (castFlags & CAST_FLAG_HEAL_PREDICTION)
    {
        uint8 type = DOT;
        int32 amt = 0;
        for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (m_spellInfo->GetSpellEffectIdByIndex(SpellEffectIndex(i)) == SPELL_EFFECT_HEAL || m_spellInfo->GetSpellEffectIdByIndex(SpellEffectIndex(i)) == SPELL_EFFECT_HEAL_PCT)
            {
                type = 0;
                Unit* target = m_targets.getUnitTarget() ? m_targets.getUnitTarget() : m_caster;
                amt = CalculateDamage(SpellEffectIndex(i), target);
                amt = m_caster->SpellHealingBonusDone(target, m_spellInfo, amt, HEAL);
                break;
            }
        }

        spell.hasPredictedHeal = true;
        spell.predictedHeal = uint32(amt);
        spell.hasPredictedType = true;
        spell.predictedType = type;
    }

    WorldPacket data;
    if (!MopSpellPackets::BuildSpellStart(data, spell))
        return;
    m_caster->SendMessageToSet(&data, true);
}

/**
 * @brief Sends the spell go packet for visible casts.
 */
void Spell::SendSpellGo()
{
    if (!IsNeedSendToClient())
        return;

    DEBUG_FILTER_LOG(LOG_FILTER_SPELL_CAST, "Sending SMSG_SPELL_GO id=%u", m_spellInfo->ID);

    uint32 castFlags = CAST_FLAG_UNKNOWN9;

    if ((m_caster->GetTypeId() == TYPEID_PLAYER ||
        m_caster->GetTypeId() == TYPEID_UNIT && ((Creature*)m_caster)->IsPet()) &&
        m_powerType != POWER_HEALTH)
        castFlags |= CAST_FLAG_PREDICTED_POWER;

    if (m_caster->GetTypeId() == TYPEID_PLAYER && m_caster->getClass() == CLASS_DEATH_KNIGHT && m_spellInfo->RuneCostID)
    {
        castFlags |= CAST_FLAG_UNKNOWN19;                   // same as in SMSG_SPELL_START
        castFlags |= CAST_FLAG_PREDICTED_RUNES;             // rune cooldowns list
    }

    if (m_targets.GetSpeed() > 0.0f)
        castFlags |= CAST_FLAG_ADJUST_MISSILE;

    MopSpellPackets::SpellGoPacket spell;
    spell.casterGuid = m_CastItem ? m_CastItem->GetObjectGuid() : m_caster->GetObjectGuid();
    spell.casterUnitGuid = m_caster->GetObjectGuid();
    spell.targetGuid = m_targets.getObjectTargetGuid();
    spell.itemTargetGuid = m_targets.getItemTargetGuid();
    spell.hasSourceLocation = (m_targets.m_targetMask & TARGET_FLAG_SOURCE_LOCATION) != 0;
    spell.sourceTransportGuid = m_targets.getSourceTransportGuid();
    m_targets.getSource(spell.sourceX, spell.sourceY, spell.sourceZ);
    spell.hasDestinationLocation = (m_targets.m_targetMask & TARGET_FLAG_DEST_LOCATION) != 0;
    spell.destinationTransportGuid = m_targets.getDestinationTransportGuid();
    m_targets.getDestination(spell.destinationX, spell.destinationY, spell.destinationZ);
    spell.hasDestinationTrailingByte = spell.hasDestinationLocation;
    spell.targetMask = m_targets.m_targetMask;
    if (m_targets.m_targetMask & TARGET_FLAG_STRING)
    {
        spell.hasTargetString = true;
        spell.targetString = m_targets.m_strTarget;
    }
    spell.hasDelay = (castFlags & CAST_FLAG_ADJUST_MISSILE) != 0;
    spell.delay = m_delayMoment;
    spell.timestamp = GameTime::GetGameTimeMS();
    spell.castFlags = castFlags;
    spell.castCount = m_cast_count;
    spell.spellId = m_spellInfo->ID;
    spell.hasPredictedPower = (castFlags & CAST_FLAG_PREDICTED_POWER) != 0;
    if (spell.hasPredictedPower)
    {
        spell.predictedPowerType = uint8(m_powerType);
        spell.predictedPower = m_caster->GetPower(Powers(m_powerType));
    }
    spell.hasElevation = (castFlags & CAST_FLAG_ADJUST_MISSILE) != 0;
    spell.elevation = m_targets.GetElevation();
    spell.hasCastSchoolImmunities = (castFlags & CAST_FLAG_IMMUNITY) != 0;
    spell.hasCastImmunities = (castFlags & CAST_FLAG_IMMUNITY) != 0;
    spell.hasVisualChain = (castFlags & CAST_FLAG_VISUAL_CHAIN) != 0;

    if ((castFlags & CAST_FLAG_PREDICTED_RUNES) && m_caster->GetTypeId() == TYPEID_PLAYER)
    {
        Player* player = static_cast<Player*>(m_caster);
        spell.hasRuneStateBefore = true;
        spell.runeStateBefore = m_runesState;
        spell.hasRuneStateAfter = true;
        spell.runeStateAfter = player->GetRunesState();
        spell.runeCooldownCount = uint8(std::min<uint32>(MAX_RUNES, 7));
        for (uint8 i = 0; i < spell.runeCooldownCount; ++i)
            spell.runeCooldowns[i] = player->GetRuneCooldownFraction(i);
    }

    for (TargetInfo& target : m_UniqueTargetInfo)
    {
        if (target.effectMask == 0)
            target.missCondition = SPELL_MISS_IMMUNE2;

        if (target.missCondition == SPELL_MISS_NONE)
        {
            spell.hitGuids.push_back(target.targetGUID);
            m_needAliveTargetMask |= target.effectMask;
        }
        else
        {
            MopSpellPackets::SpellGoMiss miss;
            miss.guid = target.targetGUID;
            miss.reason = uint8(target.missCondition);
            miss.reflectResult = uint8(target.reflectResult);
            spell.misses.push_back(miss);
        }
    }

    for (GOTargetInfo const& target : m_UniqueGOTargetInfo)
        spell.hitGuids.push_back(target.targetGUID);

    if (!IsChanneledSpell(m_spellInfo))
        m_needAliveTargetMask = 0;

    WorldPacket data;
    if (!MopSpellPackets::BuildSpellGo(data, spell))
        return;
    m_caster->SendMessageToSet(&data, true);
}

/**
 * @brief Writes projectile display and inventory type data into a packet.
 *
 * @param data The packet being populated.
 */
void Spell::WriteAmmoToPacket(WorldPacket* data)
{
    uint32 ammoInventoryType = 0;
    uint32 ammoDisplayID = 0;

    if (m_caster->GetTypeId() == TYPEID_PLAYER)
    {
        Item* pItem = ((Player*)m_caster)->GetWeaponForAttack(RANGED_ATTACK);
        if (pItem)
        {
            ammoInventoryType = pItem->GetProto()->InventoryType;
            if (ammoInventoryType == INVTYPE_THROWN)
            {
                ammoDisplayID = pItem->GetProto()->DisplayInfoID;
            }
            else
            {
                if (m_caster->GetDummyAura(46699))      // Requires No Ammo
                {
                    ammoDisplayID = 5996;                   // normal arrow
                    ammoInventoryType = INVTYPE_AMMO;
                }
            }
        }
    }
    else
    {
        for (uint8 i = 0; i < MAX_VIRTUAL_ITEM_SLOT; ++i)
        {
            if (uint32 item_id = m_caster->GetUInt32Value(UNIT_VIRTUAL_ITEM_SLOT_ID + i))
            {
                if (ItemPrototype const* itemEntry = sItemStorage.LookupEntry<ItemPrototype>(item_id))
                //if (ItemEntry const * itemEntry = sItemStore.LookupEntry(item_id))
                {
                    if (itemEntry->Class == ITEM_CLASS_WEAPON)
                    {
                        switch (itemEntry->SubClass)
                        {
                            case ITEM_SUBCLASS_WEAPON_THROWN:
                                ammoDisplayID = itemEntry->DisplayInfoID;
                                ammoInventoryType = itemEntry->InventoryType;
                                break;
                            case ITEM_SUBCLASS_WEAPON_BOW:
                            case ITEM_SUBCLASS_WEAPON_CROSSBOW:
                                ammoDisplayID = 5996;       // is this need fixing?
                                ammoInventoryType = INVTYPE_AMMO;
                                break;
                            case ITEM_SUBCLASS_WEAPON_GUN:
                                ammoDisplayID = 5998;       // is this need fixing?
                                ammoInventoryType = INVTYPE_AMMO;
                                break;
                        }

                        if (ammoDisplayID)
                        {
                            break;
                        }
                    }
                }
            }
        }
    }

    *data << uint32(ammoDisplayID);
    *data << uint32(ammoInventoryType);
}

/**
 * @brief Sends the spell log execute packet for special client-side effect logging.
 */
void Spell::SendLogExecute()
{
    Unit* target = m_targets.getUnitTarget() ? m_targets.getUnitTarget() : m_caster;
    SpellEffectEntry const* spellEffect = m_spellInfo->GetSpellEffect(EFFECT_INDEX_0);
    if (!spellEffect)
        return;

    MopCombatLogPackets::SpellExecuteLog log = {};
    log.casterGuid = (m_caster->GetTypeId() == TYPEID_PLAYER ? m_caster : target)->GetObjectGuid().GetRawValue();
    log.spellId = m_spellInfo->ID;
    log.effectId = spellEffect->Effect;

    switch (spellEffect->Effect)
    {
        case SPELL_EFFECT_POWER_DRAIN:
        case SPELL_EFFECT_POWER_BURN:
            log.kind = MopCombatLogPackets::ExecuteKind::PowerChange;
            if (Unit* unit = m_targets.getUnitTarget())
                log.targetGuid = unit->GetObjectGuid().GetRawValue();
            break;
        case SPELL_EFFECT_ADD_EXTRA_ATTACKS:
            log.kind = MopCombatLogPackets::ExecuteKind::ExtraAttacks;
            if (Unit* unit = m_targets.getUnitTarget())
                log.targetGuid = unit->GetObjectGuid().GetRawValue();
            break;
        case SPELL_EFFECT_INTERRUPT_CAST:
        case SPELL_EFFECT_DURABILITY_DAMAGE:
            // The 18414 execute reader has no proven vector for these legacy bodies.
            return;
        case SPELL_EFFECT_OPEN_LOCK:
            log.kind = MopCombatLogPackets::ExecuteKind::Target;
            if (Item* item = m_targets.getItemTarget())
                log.targetGuid = item->GetObjectGuid().GetRawValue();
            break;
        case SPELL_EFFECT_CREATE_ITEM:
        case SPELL_EFFECT_CREATE_RANDOM_ITEM:
        case SPELL_EFFECT_CREATE_ITEM_2:
            log.kind = MopCombatLogPackets::ExecuteKind::CreatedItem;
            log.itemEntry = spellEffect->EffectItemType;
            break;
        case SPELL_EFFECT_SUMMON:
        case SPELL_EFFECT_TRANS_DOOR:
        case SPELL_EFFECT_SUMMON_PET:
        case SPELL_EFFECT_SUMMON_OBJECT_WILD:
        case SPELL_EFFECT_CREATE_HOUSE:
        case SPELL_EFFECT_DUEL:
        case SPELL_EFFECT_SUMMON_OBJECT_SLOT:
        case SPELL_EFFECT_171:
            log.kind = MopCombatLogPackets::ExecuteKind::Target;
            if (Unit* unit = m_targets.getUnitTarget())
                log.targetGuid = unit->GetObjectGuid().GetRawValue();
            else if (m_targets.getItemTargetGuid())
                log.targetGuid = m_targets.getItemTargetGuid().GetRawValue();
            else if (GameObject* go = m_targets.getGOTarget())
                log.targetGuid = go->GetObjectGuid().GetRawValue();
            break;
        case SPELL_EFFECT_FEED_PET:
            log.kind = MopCombatLogPackets::ExecuteKind::PetFeedItem;
            log.itemEntry = m_targets.getItemTargetEntry();
            break;
        case SPELL_EFFECT_DISMISS_PET:
        case SPELL_EFFECT_RESURRECT:
        case SPELL_EFFECT_RESURRECT_NEW:
        case SPELL_EFFECT_MASS_RESSURECTION:
            log.kind = MopCombatLogPackets::ExecuteKind::Target;
            if (Unit* unit = m_targets.getUnitTarget())
                log.targetGuid = unit->GetObjectGuid().GetRawValue();
            break;
        default:
            return;
    }

    WorldPacket data(SMSG_SPELL_EXECUTE_LOG, 64);
    if (MopCombatLogPackets::BuildSpellExecuteLog(data, log))
        m_caster->SendMessageToSet(&data, true);
}

/**
 * @brief Sends interruption packets for the current spell cast.
 *
 * @param result The interruption result code.
 */
void Spell::SendInterrupted(uint8 result)
{
    WorldPacket data(SMSG_SPELL_FAILURE, (8 + 4 + 1));
    data << m_caster->GetPackGUID();
    data << uint8(m_cast_count);
    data << uint32(m_spellInfo->ID);
    data << uint8(result);
    m_caster->SendMessageToSet(&data, true);

    data.Initialize(SMSG_SPELL_FAILED_OTHER, (8 + 4));
    data << m_caster->GetPackGUID();
    data << uint8(m_cast_count);
    data << uint32(m_spellInfo->ID);
    data << uint8(result);
    m_caster->SendMessageToSet(&data, true);
}

/**
 * @brief Sends channel progress updates and clears channel state when ending.
 *
 * @param time The remaining channel time.
 */
void Spell::SendChannelUpdate(uint32 time)
{
    if (time == 0)
    {
        // Reset farsight for some possessing auras of possessed summoned (as they might work with different aura types)
        if (m_spellInfo->HasAttribute(SPELL_ATTR_EX_FARSIGHT) && m_caster->GetTypeId() == TYPEID_PLAYER && m_caster->GetCharmGuid()
            && !IsSpellHaveAura(m_spellInfo, SPELL_AURA_MOD_POSSESS) && !IsSpellHaveAura(m_spellInfo, SPELL_AURA_MOD_POSSESS_PET))
        {
            Player* player = (Player*)m_caster;
            // These Auras are applied to self, so get the possessed first
            Unit* possessed = player->GetCharm();

            player->SetCharm(NULL);
            if (possessed)
            {
                player->SetClientControl(possessed, 0);
            }
            player->SetMover(NULL);
            player->GetCamera().ResetView();
            player->RemovePetActionBar();

            if (possessed)
            {
                possessed->clearUnitState(UNIT_STAT_CONTROLLED);
                possessed->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_PLAYER_CONTROLLED);
                possessed->SetCharmerGuid(ObjectGuid());
                // TODO - Requires more specials for target?

                // Some possessed might want to despawn?
                if (possessed->GetUInt32Value(UNIT_CREATED_BY_SPELL) == m_spellInfo->ID && possessed->GetTypeId() == TYPEID_UNIT)
                {
                    ((Creature*)possessed)->ForcedDespawn();
                }
            }
        }

        m_caster->RemoveAurasByCasterSpell(m_spellInfo->ID, m_caster->GetObjectGuid());

        ObjectGuid target_guid = m_caster->GetChannelObjectGuid();
        if (target_guid != m_caster->GetObjectGuid() && target_guid.IsUnit())
            if (Unit* target = sObjectAccessor.GetUnit(*m_caster, target_guid))
            {
                target->RemoveAurasByCasterSpell(m_spellInfo->ID, m_caster->GetObjectGuid());
            }

        // Only finish channeling when latest channeled spell finishes
        if (m_caster->GetUInt32Value(UNIT_CHANNEL_SPELL) != m_spellInfo->ID)
        {
            return;
        }

        m_caster->SetChannelObjectGuid(ObjectGuid());
        m_caster->SetUInt32Value(UNIT_CHANNEL_SPELL, 0);
    }

    WorldPacket data;
    MopSpellPackets::BuildChannelUpdate(
        data, m_caster->GetObjectGuid(), uint32(time));
    m_caster->SendMessageToSet(&data, true);
}

/**
 * @brief Starts channeling visuals and channel state for the spell.
 *
 * @param duration The channel duration in milliseconds.
 */
void Spell::SendChannelStart(uint32 duration)
{
    WorldObject* target = NULL;

    // select dynobject created by first effect if any
    if (m_spellInfo->GetSpellEffectIdByIndex(EFFECT_INDEX_0) == SPELL_EFFECT_PERSISTENT_AREA_AURA)
    {
        target = m_caster->GetDynObject(m_spellInfo->ID, EFFECT_INDEX_0);
    }
    // select first not resisted target from target list for _0_ effect
    else if (!m_UniqueTargetInfo.empty())
    {
        for (TargetList::const_iterator itr = m_UniqueTargetInfo.begin(); itr != m_UniqueTargetInfo.end(); ++itr)
        {
            if ((itr->effectMask & (1 << EFFECT_INDEX_0)) && itr->reflectResult == SPELL_MISS_NONE &&
                itr->targetGUID != m_caster->GetObjectGuid())
            {
                target = sObjectAccessor.GetUnit(*m_caster, itr->targetGUID);
                break;
            }
        }
    }
    else if (!m_UniqueGOTargetInfo.empty())
    {
        for (GOTargetList::const_iterator itr = m_UniqueGOTargetInfo.begin(); itr != m_UniqueGOTargetInfo.end(); ++itr)
        {
            if (itr->effectMask & (1 << EFFECT_INDEX_0))
            {
                target = m_caster->GetMap()->GetGameObject(itr->targetGUID);
                break;
            }
        }
    }

    WorldPacket data;
    MopSpellPackets::BuildChannelStart(
        data, m_caster->GetObjectGuid(), m_spellInfo->ID, duration);

    m_caster->SendMessageToSet(&data, true);

    m_timer = duration;

    if (target)
    {
        m_caster->SetChannelObjectGuid(target->GetObjectGuid());
    }

    m_caster->SetUInt32Value(UNIT_CHANNEL_SPELL, m_spellInfo->ID);
}

/**
 * @brief Sends a resurrection request to the target player.
 *
 * @param target The player being offered resurrection.
 */
void Spell::SendResurrectRequest(Player* target)
{
    // Both players and NPCs can resurrect using spells - have a look at creature 28487 for example
    // However, the packet structure differs slightly

    bool const isPlayer = m_caster->GetTypeId() == TYPEID_PLAYER;
    std::string const sentName = isPlayer ? "" :
        m_caster->GetNameForLocaleIdx(target->GetSession()->GetSessionDbLocaleIndex());

    WorldPacket data;
    if (!MopDeathPackets::BuildResurrectRequest(data,
            m_caster->GetObjectGuid(), m_spellInfo->ID, sentName,
            false, !isPlayer, 0, isPlayer ? realmID : 0))
    {
        DEBUG_LOG("WORLD: Resurrect offerer name is too long for SMSG_RESURRECT_REQUEST");
        return;
    }

    target->GetSession()->SendPacket(&data);
}

void Spell::SendPlaySpellVisual(uint32 SpellID)
{
    if (m_caster->GetTypeId() != TYPEID_PLAYER)
    {
        return;
    }

    WorldPacket data;
    m_caster->BuildSendPlayVisualPacket(&data, SpellID, false);

    ((Player*)m_caster)->GetSession()->SendPacket(&data);
}
