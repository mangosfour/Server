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

#include "Player.h"
#include "Language.h"
#include "Database/DatabaseEnv.h"
#include "Log.h"
#include "Opcodes.h"
#include "SpellMgr.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "UpdateMask.h"
#include "SkillDiscovery.h"
#include "QuestDef.h"
#include "GossipDef.h"
#include "UpdateData.h"
#include "Channel.h"
#include "ChannelMgr.h"
#include "MapManager.h"
#include "MapPersistentStateMgr.h"
#include "InstanceData.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "CellImpl.h"
#include "ObjectMgr.h"
#include "ObjectAccessor.h"
#include "CreatureAI.h"
#include "Formulas.h"
#include "Group.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Pet.h"
#include "Util.h"
#include "Transports.h"
#include "Weather.h"
#include "BattleGround/BattleGround.h"
#include "BattleGround/BattleGroundMgr.h"
#include "BattleGround/BattleGroundAV.h"
#include "OutdoorPvP/OutdoorPvP.h"
#include "Chat.h"
#include "revision_data.h"
#include "Database/DatabaseImpl.h"
#include "Spell.h"
#include "ScriptMgr.h"
#include "SocialMgr.h"
#include "AchievementMgr.h"
#include "Mail.h"
#include "SpellAuras.h"
#include "DBCStores.h"
#include "DB2Stores.h"
#include "SQLStorages.h"
#include "Vehicle.h"
#include "Calendar.h"
#include "DisableMgr.h"
#ifdef ENABLE_ELUNA
#include "LuaEngine.h"
#endif /* ENABLE_ELUNA */

#include <cmath>

/**
 * @brief Gets the talent that a spell belongs to, if it is one of the player's own class.
 *
 * @param spellId The spell identifier.
 * @return The talent, or NULL.
 */
TalentEntry const* Player::GetOwnTalentBySpell(uint32 spellId) const
{
    TalentEntry const* talentInfo = GetTalentBySpell(spellId);
    return talentInfo && talentInfo->ClassID == getClass() ? talentInfo : NULL;
}

/**
 * @brief Gets how many rows of talents the player's level opens.
 *
 * @return The number of rows, 0 to MAX_TALENT_TIERS.
 */
uint32 Player::GetMaxTalentTiers() const
{
    // death knights start at level 55 and catch up until level 60
    static uint32 const levels[MAX_TALENT_TIERS]            = { 15, 30, 45, 60, 75, 90 };
    static uint32 const deathKnightLevels[MAX_TALENT_TIERS] = { 56, 57, 58, 60, 75, 90 };

    uint32 const* tierLevels = getClass() == CLASS_DEATH_KNIGHT ? deathKnightLevels : levels;

    uint32 tiers = 0;
    while (tiers < MAX_TALENT_TIERS && getLevel() >= tierLevels[tiers])
    {
        ++tiers;
    }

    return tiers;
}

/**
 * @brief Learns a talent if its row is open and holds no other talent yet.
 *
 * @param talentId The talent identifier (Talent.dbc).
 * @param talentRank Not used, talents have no ranks. Eluna still passes it.
 * @return True if the talent was learned.
 */
bool Player::LearnTalent(uint32 talentId, uint32 /*talentRank*/)
{
    TalentEntry const* talentInfo = sTalentStore.LookupEntry(talentId);
    if (!talentInfo || talentInfo->ClassID != getClass() || talentInfo->Row >= GetMaxTalentTiers())
    {
        return false;
    }

    PlayerTalentMap const& talents = m_talents[m_activeSpec];
    for (PlayerTalentMap::const_iterator itr = talents.begin(); itr != talents.end(); ++itr)
    {
        if (itr->second.state != PLAYERSPELL_REMOVED && itr->second.talentEntry->Row == talentInfo->Row)
        {
            return false;
        }
    }

    if (!sSpellStore.LookupEntry(talentInfo->SpellID) || HasSpell(talentInfo->SpellID))
    {
        return false;
    }

    learnSpell(talentInfo->SpellID, false);
    DETAIL_LOG("TalentID: %u Spell: %u", talentId, talentInfo->SpellID);

#ifdef ENABLE_ELUNA
    if (Eluna* e = GetEluna())
    {
        e->OnLearnTalents(this, talentId, 0, talentInfo->SpellID);
    }
#endif /*ENABLE_ELUNA*/
    return true;
}

/**
 * @brief Sets the specialization of a talent group without teaching its spells.
 *
 * @param spec The talent group.
 * @param specialization The specialization (ChrSpecialization.dbc), 0 for none.
 */
void Player::SetSpecialization(uint8 spec, uint32 specialization)
{
    m_specializations[spec] = specialization;
    if (spec == m_activeSpec)
    {
        SetUInt32Value(PLAYER_FIELD_CURRENT_SPEC_ID, specialization);
    }
}

/**
 * @brief Chooses a specialization for the active talent group, which must have none yet.
 *
 * @param index The place of the specialization in the window of the client, from 0.
 * @return True if the specialization was chosen.
 */
bool Player::ChooseSpecialization(uint32 index)
{
    if (getLevel() < MIN_SPECIALIZATION_LEVEL || m_specializations[m_activeSpec])
    {
        return false;
    }

    ChrSpecializationEntry const* specialization = GetClassSpecialization(getClass(), index);
    if (!specialization)
    {
        return false;
    }

    SetSpecialization(m_activeSpec, specialization->ID);
    learnSpecializationSpells();
    return true;
}

/**
 * @brief Learns the spells that the active specialization gives at the player's level.
 *
 * @param suppressMessage True to keep the client from announcing the spells.
 */
void Player::learnSpecializationSpells(bool suppressMessage)
{
    SpecializationSpellList const* spells = GetSpecializationSpells(m_specializations[m_activeSpec]);
    if (!spells)
    {
        return;
    }

    for (SpecializationSpellList::const_iterator itr = spells->begin(); itr != spells->end(); ++itr)
    {
        SpellEntry const* spellInfo = sSpellStore.LookupEntry((*itr)->SpellID);
        if (getLevel() < std::max(spellInfo->GetSpellLevel(), spellInfo->GetBaseLevel()) || HasSpell(spellInfo->ID))
        {
            continue;
        }

        // dependent: known by the specialization, so not saved with the character
        learnSpell(spellInfo->ID, true, suppressMessage);
    }
}

/**
 * @brief Unlearns the spells of the active specialization.
 */
void Player::_RemoveSpecializationSpells()
{
    SpecializationSpellList const* spells = GetSpecializationSpells(m_specializations[m_activeSpec]);
    if (!spells)
    {
        return;
    }

    for (SpecializationSpellList::const_iterator itr = spells->begin(); itr != spells->end(); ++itr)
    {
        removeSpell((*itr)->SpellID, false, false);
    }
}

/**
 * @brief Refreshes stored fall tracking data when movement indicates a new fall state.
 *
 * @param minfo The current movement information.
 * @param opcode The movement opcode being processed.
 */
void Player::UpdateFallInformationIfNeed(MovementInfo const& minfo, uint16 opcode)
{
    if (m_lastFallTime >= minfo.GetFallTime() || m_lastFallZ <= minfo.GetPos()->z || opcode == CMSG_MOVE_FALL_LAND)
    {
        SetFallInformation(minfo.GetFallTime(), minfo.GetPos()->z);
    }
}

/**
 * @brief Checks whether the player can currently see spell-click interaction on a creature.
 *
 * @param c The creature to evaluate.
 * @return True if spell-click should be visible; otherwise, false.
 */
bool Player::canSeeSpellClickOn(Creature const* c) const
{
    if (!c->HasFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_SPELLCLICK))
    {
        return false;
    }

    SpellClickInfoMapBounds clickPair = sObjectMgr.GetSpellClickInfoMapBounds(c->GetEntry());
    for (SpellClickInfoMap::const_iterator itr = clickPair.first; itr != clickPair.second; ++itr)
        if (itr->second.IsFitToRequirements(this, c))
        {
            return true;
        }

    return false;
}

/**
 * @brief Sends the talents, glyphs and specialization of every talent group to the client.
 *
 * @param pet True for the talents of the pet, which 5.x no longer has: nothing is sent.
 */
void Player::SendTalentsInfoData(bool pet)
{
    // Only the session's active in-world player should push client state (see Player::SendProficiency):
    // a char-create temp Player must not emit this SMSG at the character screen on its pre-MoP value.
    if (pet || GetSession()->GetPlayer() != this)
    {
        return;
    }

    MopTalentPackets::TalentUpdate update;
    update.activeGroup = m_activeSpec;
    update.groups.resize(std::min<uint8>(m_specsCount, MAX_TALENT_SPEC_COUNT));
    for (uint8 spec = 0; spec < update.groups.size(); ++spec)
    {
        MopTalentPackets::TalentGroup& group = update.groups[spec];
        group.specialization = m_specializations[spec];

        for (uint8 slot = 0; slot < MAX_GLYPH_SLOT_INDEX; ++slot)
        {
            group.glyphs[slot] = uint16(m_glyphMgr.GetGlyph(spec, slot));
        }

        for (PlayerTalentMap::const_iterator itr = m_talents[spec].begin(); itr != m_talents[spec].end(); ++itr)
        {
            if (itr->second.state != PLAYERSPELL_REMOVED)
            {
                group.talents.push_back(uint16(itr->first));
            }
        }
        std::sort(group.talents.begin(), group.talents.end());
    }

    WorldPacket data(SMSG_TALENT_UPDATE, 50);
    MopTalentPackets::BuildTalentUpdate(data, update);
    GetSession()->SendPacket(&data);
}

void Player::BuildEnchantmentsInfoData(WorldPacket* data)
{
    uint32 slotUsedMask = 0;
    size_t slotUsedMaskPos = data->wpos();
    *data << uint32(slotUsedMask);                          // slotUsedMask < 0x80000

    for (uint32 i = 0; i < EQUIPMENT_SLOT_END; ++i)
    {
        Item* item = GetItemByPos(INVENTORY_SLOT_BAG_0, i);

        if (!item)
        {
            continue;
        }

        slotUsedMask |= (1 << i);

        *data << uint32(item->GetEntry());                  // item entry

        uint16 enchantmentMask = 0;
        size_t enchantmentMaskPos = data->wpos();
        *data << uint16(enchantmentMask);                   // enchantmentMask < 0x1000

        for (uint32 j = 0; j < MAX_ENCHANTMENT_SLOT; ++j)
        {
            uint32 enchId = item->GetEnchantmentId(EnchantmentSlot(j));

            if (!enchId)
            {
                continue;
            }

            enchantmentMask |= (1 << j);

            *data << uint16(enchId);                        // enchantmentId?
        }

        data->put<uint16>(enchantmentMaskPos, enchantmentMask);

        *data << uint16(item->GetItemRandomPropertyId());
        *data << item->GetGuidValue(ITEM_FIELD_CREATOR).WriteAsPacked();
        *data << uint32(item->GetItemSuffixFactor());
    }

    data->put<uint32>(slotUsedMaskPos, slotUsedMask);
}

void Player::SendEquipmentSetList()
{
    uint32 count = 0;
    WorldPacket data(SMSG_LOAD_EQUIPMENT_SET, 4);
    size_t count_pos = data.wpos();
    data << uint32(count);                                  // count placeholder
    for (EquipmentSets::iterator itr = m_EquipmentSets.begin(); itr != m_EquipmentSets.end(); ++itr)
    {
        if (itr->second.state == EQUIPMENT_SET_DELETED)
        {
            continue;
        }
        data.appendPackGUID(itr->second.Guid);
        data << uint32(itr->first);
        data << itr->second.Name;
        data << itr->second.IconName;
        for (uint32 i = 0; i < EQUIPMENT_SLOT_END; ++i)
        {
            // ignored slots stored in IgnoreMask, client wants "1" as raw GUID, so no HIGHGUID_ITEM
            if (itr->second.IgnoreMask & (1 << i))
            {
                data << ObjectGuid(uint64(1)).WriteAsPacked();
            }
            else
            {
                data << ObjectGuid(HIGHGUID_ITEM, itr->second.Items[i]).WriteAsPacked();
            }
        }

        ++count;                                            // client have limit but it checked at loading and set
    }
    data.put<uint32>(count_pos, count);
    GetSession()->SendPacket(&data);
}

void Player::SetEquipmentSet(uint32 index, EquipmentSet eqset)
{
    if (eqset.Guid != 0)
    {
        bool found = false;

        for (EquipmentSets::iterator itr = m_EquipmentSets.begin(); itr != m_EquipmentSets.end(); ++itr)
        {
            if ((itr->second.Guid == eqset.Guid) && (itr->first == index))
            {
                found = true;
                break;
            }
        }

        if (!found)                                         // something wrong...
        {
            sLog.outError("Player %s tried to save equipment set " UI64FMTD " (index %u), but that equipment set not found!", GetName(), eqset.Guid, index);
            return;
        }
    }

    EquipmentSet& eqslot = m_EquipmentSets[index];

    EquipmentSetUpdateState old_state = eqslot.state;

    eqslot = eqset;

    if (eqset.Guid == 0)
    {
        eqslot.Guid = sObjectMgr.GenerateEquipmentSetGuid();

        WorldPacket data(SMSG_EQUIPMENT_SET_ID, 4 + 1);
        data << uint32(index);
        data.appendPackGUID(eqslot.Guid);
        GetSession()->SendPacket(&data);
    }

    eqslot.state = old_state == EQUIPMENT_SET_NEW ? EQUIPMENT_SET_NEW : EQUIPMENT_SET_CHANGED;
}

void Player::DeleteEquipmentSet(uint64 setGuid)
{
    for (EquipmentSets::iterator itr = m_EquipmentSets.begin(); itr != m_EquipmentSets.end(); ++itr)
    {
        if (itr->second.Guid == setGuid)
        {
            if (itr->second.state == EQUIPMENT_SET_NEW)
            {
                m_EquipmentSets.erase(itr);
            }
            else
            {
                itr->second.state = EQUIPMENT_SET_DELETED;
            }
            break;
        }
    }
}

/**
 * @brief Switches to another talent group with its specialization, talents, glyphs and action bars.
 *
 * @param specNum The talent group, from 0.
 */
void Player::ActivateSpec(uint8 specNum)
{
    if (GetActiveSpec() == specNum || specNum >= GetSpecsCount())
    {
        return;
    }

    UnsummonPetTemporaryIfAny();

    // prevent deletion of action buttons by client at spell unlearn or by player while spec change in progress
    SendLockActionButtons();

    ApplyGlyphs(false);
    _RemoveSpecializationSpells();

    // unlearning a spell also takes the talent out of the group, which must keep it
    PlayerTalentMap const oldTalents = m_talents[m_activeSpec];
    for (PlayerTalentMap::const_iterator itr = oldTalents.begin(); itr != oldTalents.end(); ++itr)
    {
        if (itr->second.state != PLAYERSPELL_REMOVED)
        {
            removeSpell(itr->second.talentEntry->SpellID, false, false);
        }
    }
    m_talents[m_activeSpec] = oldTalents;

    SetActiveSpec(specNum);
    SetSpecialization(specNum, m_specializations[specNum]);

    learnSpecializationSpells(true);

    PlayerTalentMap const newTalents = m_talents[m_activeSpec];
    for (PlayerTalentMap::const_iterator itr = newTalents.begin(); itr != newTalents.end(); ++itr)
    {
        if (itr->second.state != PLAYERSPELL_REMOVED)
        {
            learnSpell(itr->second.talentEntry->SpellID, false, true);
        }
    }

    ApplyGlyphs(true);
    InitTalentForLevel();

    // recheck action buttons (not checked at loading/spec copy)
    ActionButtonList const& currentActionButtonList = m_actionButtons[m_activeSpec];
    for (ActionButtonList::const_iterator itr = currentActionButtonList.begin(); itr != currentActionButtonList.end();)
    {
        if (itr->second.uState != ACTIONBUTTON_DELETED)
        {
            // remove broken without any output (it can be not correct because talents not copied at spec creating)
            if (!IsActionButtonDataValid(itr->first, itr->second.GetAction(), itr->second.GetType(), this, false))
            {
                removeActionButton(m_activeSpec, itr->first);
                itr = currentActionButtonList.begin();
                continue;
            }
        }
        ++itr;
    }

    ResummonPetTemporaryUnSummonedIfAny();

    SendInitialActionButtons();

    Powers powerType = GetPowerType();
    if (powerType != POWER_MANA)
    {
        SetPower(POWER_MANA, 0);
    }

    SetPower(powerType, 0);
}

void Player::UpdateSpecCount(uint8 count)
{
    uint8 curCount = GetSpecsCount();
    if (curCount == count)
    {
        return;
    }

    // maybe current spec data must be copied to 0 spec?
    if (m_activeSpec >= count)
    {
        ActivateSpec(0);
    }

    // copy spec data from new specs
    if (count > curCount)
    {
        // copy action buttons from active spec (more easy in this case iterate first by button)
        ActionButtonList const& currentActionButtonList = m_actionButtons[m_activeSpec];

        for (ActionButtonList::const_iterator itr = currentActionButtonList.begin(); itr != currentActionButtonList.end(); ++itr)
        {
            if (itr->second.uState != ACTIONBUTTON_DELETED)
            {
                for (uint8 spec = curCount; spec < count; ++spec)
                {
                    addActionButton(spec, itr->first, itr->second.GetAction(), itr->second.GetType());
                }
            }
        }
    }
    // delete spec data for removed specs
    else if (count < curCount)
    {
        // delete action buttons for removed spec
        for (uint8 spec = count; spec < curCount; ++spec)
        {
            // delete action buttons for removed spec
            for (uint8 button = 0; button < MAX_ACTION_BUTTONS; ++button)
            {
                removeActionButton(spec, button);
            }
        }
    }

    SetSpecsCount(count);

    SendTalentsInfoData(false);
}
