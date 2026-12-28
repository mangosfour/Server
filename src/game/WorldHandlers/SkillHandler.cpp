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
 * @file SkillHandler.cpp
 * @brief Character talent and skill management handlers
 *
 * This file handles player-initiated talent and skill operations:
 * - SetPrimaryTalentTree: Choosing a specialization
 * - LearnTalent: Choosing talents
 * - TalentWipeConfirm: Resetting all talents or the specialization (via trainer)
 * - UnlearnSkill: Abandoning a profession skill
 *
 * These are distinct from automatic skill gains from crafting/usage,
 * which are handled elsewhere.
 *
 * @note Talent wipes require interaction with a class trainer NPC
 */

#include "Common.h"
#include "Database/DatabaseEnv.h"
#include "DBCStores.h"
#include "Opcodes.h"
#include "Log.h"
#include "Player.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "UpdateMask.h"

/**
 * @brief Handle the choice of a specialization (CMSG_SET_PRIMARY_TALENT_TREE)
 * @param recv_data World packet containing the place of the specialization in the window, from 0
 *
 * Validation is handled by Player::ChooseSpecialization(). The client
 * offers the choice only outside of combat.
 */
void WorldSession::HandleSetPrimaryTalentTreeOpcode(WorldPacket& recv_data)
{
    uint32 index;
    recv_data >> index;

    if (_player->IsInCombat() || !_player->ChooseSpecialization(index))
    {
        DEBUG_LOG("WORLD: HandleSetPrimaryTalentTreeOpcode - %s can't choose specialization %u", _player->GetGuidStr().c_str(), index);
        return;
    }

    _player->SendTalentsInfoData(false);
}

/**
 * @brief Handle talent learning (CMSG_LEARN_TALENT)
 * @param recv_data World packet containing the talents (Talent.dbc), one for each row at most
 *
 * Validation is handled by Player::LearnTalent(). The client
 * offers the choice only outside of combat.
 */
void WorldSession::HandleLearnTalentOpcode(WorldPacket& recv_data)
{
    std::vector<uint16> talents;
    if (!MopTalentPackets::ReadLearnTalents(recv_data, talents))
    {
        recv_data.rfinish();
        sLog.outError("WorldSession::HandleLearnTalentOpcode: malformed request of %s (account %u)", GetPlayerName(), GetAccountId());
        return;
    }

    if (_player->IsInCombat())
    {
        return;
    }

    bool learned = false;
    for (uint16 talent : talents)
    {
        if (_player->LearnTalent(talent))
        {
            learned = true;
        }
        else
        {
            sLog.outError("WorldSession::HandleLearnTalentOpcode: learn talent %u failed for %s (account %u)", talent, GetPlayerName(), GetAccountId());
        }
    }

    if (learned)
    {
        _player->SendTalentsInfoData(false);
    }
}

/**
 * @brief Handle talent wipe confirmation (CMSG_CONFIRM_RESPEC_WIPE)
 * @param recv_data World packet containing respec type and trainer GUID
 *
 * Player confirms the reset of the talents or the specialization at a class trainer. Requirements:
 * - Target must be a trainer NPC
 * - NPC can train and reset talents for player's class
 * - Costs money (handled by resetTalents() and resetSpecialization())
 *
 * Visual effect (spell 14867) is cast by the trainer on the player.
 *
 * @note Player cannot be feign death during the interaction
 */
void WorldSession::HandleTalentWipeConfirmOpcode(WorldPacket& recv_data)
{
    DETAIL_LOG("CMSG_CONFIRM_RESPEC_WIPE");
    MopRespecPackets::ConfirmRespecWipe const confirm = MopRespecPackets::ReadConfirmRespecWipe(recv_data);
    if (confirm.discriminator > MopRespecPackets::RESPEC_SPECIALIZATION)
    {
        return;
    }
    ObjectGuid guid(confirm.trainerGuid);

    Creature* unit = GetPlayer()->GetNPCIfCanInteractWith(guid, UNIT_NPC_FLAG_TRAINER);
    if (!unit)
    {
        DEBUG_LOG("WORLD: HandleTalentWipeConfirmOpcode - %s not found or you can't interact with him.", guid.GetString().c_str());
        return;
    }

    if (!unit->CanTrainAndResetTalentsOf(_player))
    {
        return;
    }

    bool const isSpecialization = confirm.discriminator == MopRespecPackets::RESPEC_SPECIALIZATION;
    if (!(isSpecialization ? _player->resetSpecialization() : _player->resetTalents()))
    {
        WorldPacket data(SMSG_RESPEC_WIPE_CONFIRM, 6);      // Nothing to reset
        MopRespecPackets::BuildRespecWipeConfirm(data, 0, confirm.discriminator, 0);
        SendPacket(&data);
        return;
    }

    _player->SendTalentsInfoData(false);
    unit->CastSpell(_player, 14867, true);                  // spell: "Untalent Visual Effect"
}

/**
 * @brief Handle skill unlearning (CMSG_UNLEARN_SKILL)
 * @param recv_data World packet containing skill_id
 *
 * Player abandons a profession or secondary skill.
 * Sets skill level and maximum to 0, effectively removing it.
 *
 * @warning This action is permanent and removes all skill progress
 * @note Does not refund any costs or recipe purchases
 */
void WorldSession::HandleUnlearnSkillOpcode(WorldPacket& recv_data)
{
    uint32 skill_id;
    recv_data >> skill_id;
    GetPlayer()->SetSkill(skill_id, 0, 0);
}
