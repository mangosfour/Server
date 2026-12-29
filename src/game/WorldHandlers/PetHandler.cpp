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
 * @file PetHandler.cpp
 * @brief Pet interaction opcode handlers
 *
 * This file handles pet-related opcodes including:
 * - CMSG_PET_ACTION: Pet action (attack, follow, stay, etc.)
 * - CMSG_PET_NAME_QUERY: Query pet name
 * - CMSG_PET_ABANDON: Abandon pet
 * - CMSG_PET_RENAME: Rename pet
 * - CMSG_PET_SPELL_AUTOCAST: Toggle autocast
 * - CMSG_PET_CANCEL_AURA: Cancel pet aura
 * - CMSG_PET_STOP_ATTACK: Stop pet attack
 * - CMSG_PET_SET_ACTION: Set pet action bar slot
 *
 * Pets include hunter pets, warlock minions, and temporary summons.
 * Pet actions are validated and synchronized with the owner.
 */

#include "Common.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "ObjectMgr.h"
#include "SpellMgr.h"
#include "Log.h"
#include "Opcodes.h"
#include "Spell.h"
#include "CreatureAI.h"
#include "Util.h"
#include "Pet.h"
#include "SpellAuras.h"
#include "TemporarySummon.h"
#include "Player.h"

/**
 * @brief Completes the 18414 Battle Pet journal initialization with an empty,
 * writable journal while collection persistence is not implemented.
 */
void WorldSession::HandleBattlePetRequestJournal(WorldPacket& /*recv_data*/)
{
    WorldPacket data;
    MopBattlePetPackets::BuildEmptyJournal(data);
    SendPacket(&data);
}

/**
 * @brief Handles the choice of a specialization for the pet of a hunter.
 *
 * @param recv_data The packet.
 */
void WorldSession::HandleSetPetSpecializationOpcode(WorldPacket& recv_data)
{
    ObjectGuid petGuid;
    uint32 const index = MopPetPackets::ReadSetSpecialization(recv_data, petGuid);

    Pet* pet = _player->GetPet();
    if (!pet || pet->GetObjectGuid() != petGuid || !pet->IsAlive() || pet->IsInCombat() || _player->IsInCombat() ||
        _player->getLevel() < MIN_SPECIALIZATION_LEVEL)
    {
        return;
    }

    ChrSpecializationEntry const* specialization = GetClassSpecialization(0, index);
    if (specialization && pet->SetSpecialization(specialization->ID))
    {
        pet->CleanupActionBar();
        _player->PetSpellInitialize();
    }
}

/**
 * @brief Handles pet action bar commands, reactions, and spell casts.
 *
 * @param recv_data The incoming pet action packet.
 */
void WorldSession::HandlePetAction(WorldPacket& recv_data)
{
    // The pre-MoP body read here was petGuid, data, targetGuid and three floats
    // as 32 fixed bytes with raw GUIDs. The 18414 body is variable, 18 to 34
    // bytes, puts the action FIRST, and packs both GUIDs behind sixteen
    // interleaved presence bits. See MopCompactPackets::ReadPetAction for the
    // corpus evidence. The position is read but, as before, is not used.
    ObjectGuid petGuid;
    ObjectGuid targetGuid;
    uint32 data;
    float posY, posZ, posX;
    if (!MopCompactPackets::ReadPetAction(recv_data, data, posY, posZ, posX, petGuid, targetGuid))
        return;

    uint32 spellid = UNIT_ACTION_BUTTON_ACTION(data);
    uint8 flag = UNIT_ACTION_BUTTON_TYPE(data);             // delete = 0x07 CastSpell = C1

    DETAIL_LOG("HandlePetAction: %s flag is %u, spellid is %u, target %s.", petGuid.GetString().c_str(), uint32(flag), spellid, targetGuid.GetString().c_str());

    // used also for charmed creature/player
    Unit* pet = _player->GetMap()->GetUnit(petGuid);
    if (!pet)
    {
        DEBUG_LOG("PET_CONTROL_REJECT opcode=CMSG_PET_ACTION reason=not_found account=%u player=%s pet=%s",
            GetAccountId(), _player->GetGuidStr().c_str(), petGuid.GetString().c_str());
        return;
    }

    if ((petGuid != _player->GetPetGuid() &&
            petGuid != _player->GetCharmGuid()) ||
        _player->GetObjectGuid() != pet->GetCharmerOrOwnerGuid())
    {
        DEBUG_LOG("PET_CONTROL_REJECT opcode=CMSG_PET_ACTION reason=not_controlled account=%u player=%s pet=%s",
            GetAccountId(), _player->GetGuidStr().c_str(), petGuid.GetString().c_str());
        return;
    }

    if (!pet->IsAlive())
    {
        if (spellid == 55709 && flag != ACT_COMMAND && flag != ACT_REACTION && pet->GetObjectGuid().IsPet())
        {
            ((Pet*)pet)->UseHeartOfThePhoenix();
        }
        return;
    }

    if (pet->GetTypeId() == TYPEID_PLAYER)
    {
        // controller player can only do melee attack
        if (!(flag == ACT_COMMAND && spellid == COMMAND_ATTACK))
        {
            return;
        }
    }
    else if (((Creature*)pet)->IsPet())
    {
        // pet can have action bar disabled
        if (((Pet*)pet)->GetModeFlags() & PET_MODE_DISABLE_ACTIONS)
        {
            return;
        }
    }

    CharmInfo* charmInfo = pet->GetCharmInfo();
    if (!charmInfo)
    {
        sLog.outError("WorldSession::HandlePetAction: object (GUID: %u TypeId: %u) is considered pet-like but doesn't have a charminfo!", pet->GetGUIDLow(), pet->GetTypeId());
        return;
    }

    // Registering this opcode made everything below reachable from the wire, and
    // it is not only pets that reach it. The filter above constrains players and
    // real pets; a charmed creature or a vehicle falls through both arms. Real
    // traffic does exactly that -- bodies carrying a HIGHGUID_VEHICLE mover with
    // ACT_COMMAND exist. Pet declares members past the end of a Creature, so
    // ((Pet*)pet)->SetSpellOpener() on a vehicle is an out-of-bounds write driven
    // by a client packet. Resolve the type once and guard every Pet-only call.
    Pet* ownedPet = (pet->GetTypeId() == TYPEID_UNIT && ((Creature*)pet)->IsPet())
                    ? static_cast<Pet*>(pet)
                    : NULL;

    // The same reasoning one level up. A charmed PLAYER reaches the attack
    // command by design -- the filter above admits exactly that case -- and
    // ((Creature*)pet)->AI() would then read a CreatureAI pointer from a Player
    // object and call through whatever it found.
    Creature* controlledCreature = pet->GetTypeId() == TYPEID_UNIT
                                   ? static_cast<Creature*>(pet)
                                   : NULL;

    switch (flag)
    {
        case ACT_COMMAND:                                   // 0x07
            switch (spellid)
            {
                case COMMAND_STAY:                          // flat=1792  // STAY
                {
                    pet->StopMoving();
                    pet->AttackStop(true);
                    pet->GetMotionMaster()->Clear();
                    if (ownedPet)
                    {
                        ownedPet->SetStayPosition(true);
                        ownedPet->SetIsRetreating();
                        ownedPet->SetSpellOpener();
                    }
                    charmInfo->SetCommandState(COMMAND_STAY);
                    break;
                }
                case COMMAND_FOLLOW:                        // spellid=1792  // FOLLOW
                {
                    pet->StopMoving();
                    pet->AttackStop(true);
                    pet->GetMotionMaster()->Clear();
                    if (ownedPet)
                    {
                        ownedPet->SetStayPosition();
                        ownedPet->SetIsRetreating(true);
                        ownedPet->SetSpellOpener();
                    }
                    charmInfo->SetCommandState(COMMAND_FOLLOW);
                    break;
                }
                case COMMAND_ATTACK:                        // spellid=1792  // ATTACK
                {
                    if (ownedPet)
                    {
                        ownedPet->SetIsRetreating();
                        ownedPet->SetSpellOpener();
                    }

                    Unit* targetUnit = targetGuid ? _player->GetMap()->GetUnit(targetGuid) : NULL;

                    // The accessibility test asks whether a CREATURE can reach the
                    // target, reading its locomotion flags, so it is meaningless
                    // for a charmed player and must not be asked of one.
                    if (targetUnit && targetUnit != pet && targetUnit->IsTargetableForAttack() &&
                        (!controlledCreature || targetUnit->isInAccessablePlaceFor(controlledCreature)))
                    {
                        _player->SetInCombatState(true, targetUnit);

                        // This is true if pet has no target or has target but targets differs.
                        if (pet->getVictim() != targetUnit)
                        {
                            pet->AttackStop();
                            pet->GetMotionMaster()->Clear();

                            if (controlledCreature && controlledCreature->AI())
                            {
                                controlledCreature->AI()->AttackStart(targetUnit);
                                 // 10% chance to play special warlock pet attack talk, else growl
                                if (((Creature*)pet)->IsPet() && ((Pet*)pet)->getPetType() == SUMMON_PET && roll_chance_i(10))
                                {
                                    pet->SendPetTalk((uint32)PET_TALK_ATTACK);
                                }

                                pet->SendPetAIReaction();
                            }
                            else
                            {
                                pet->Attack(targetUnit, true);
                            }
                        }
                    }

                    break;
                }
                case COMMAND_ABANDON:                       // abandon (hunter pet) or dismiss (summoned pet)
                {
                    Creature* petC = (Creature*)pet;
                    if (petC->IsPet())
                    {
                        Pet* p = (Pet*)petC;
                        if (p->getPetType() == HUNTER_PET)
                        {
                            p->Unsummon(PET_SAVE_AS_DELETED, _player);
                            return;
                        }
                        else
                        {
                            // dismissing a summoned pet is like killing them (this prevents returning a soulshard...)
                            p->SetDeathState(CORPSE);
                        }
                    }
                    else                                    // charmed
                    {
                        _player->Uncharm();
                    }

                    if (petC->IsTemporarySummon()) // special case when pet was temporary summon through DoSummonPossesed
                    {
                        petC->ForcedDespawn();
                        return;
                    }

                    if (ownedPet)
                    {
                        ownedPet->SetStayPosition();
                    }
                    break;
                }
                case COMMAND_MOVE_TO:                       // 0x04
                {
                    // A ground-targeted pet move. This tree has no move-to
                    // behaviour, so accept and ignore it: it is ordinary player
                    // input and does not belong in the error log. The position
                    // that would drive it is read as y, z, x, which the client's
                    // writer establishes; the corpus alone could not.
                    break;
                }
                default:
                    DEBUG_LOG("PET_CONTROL_REJECT opcode=CMSG_PET_ACTION reason=unknown_command account=%u player=%s pet=%s action_type=%u action=%u",
                            GetAccountId(), _player->GetGuidStr().c_str(), petGuid.GetString().c_str(),
                            uint32(flag), spellid);
            }
            break;
        case ACT_REACTION:                                  // 0x6
            switch (spellid)
            {
                case REACT_PASSIVE:                         // passive
                {
                    pet->AttackStop(true);
                    if (ownedPet)
                    {
                        ownedPet->SetSpellOpener();
                    }
                }
                // fall through
                case REACT_DEFENSIVE:                       // recovery
                case REACT_AGGRESSIVE:                      // activete
                {
                    charmInfo->SetReactState(ReactStates(spellid));
                    break;
                }
            }
            break;
        case ACT_DISABLED:                                  // 0x81    spell (disabled), ignore
        case ACT_PASSIVE:                                   // 0x01
        case ACT_ENABLED:                                   // 0xC1    spell
        {
            if (ownedPet)
            {
                ownedPet->SetIsRetreating();
                ownedPet->SetSpellOpener();
            }

            Unit* unit_target = targetGuid ? _player->GetMap()->GetUnit(targetGuid) : NULL;

            // do not cast unknown spells
            SpellEntry const* spellInfo = sSpellStore.LookupEntry(spellid);
            if (!spellInfo)
            {
                DEBUG_LOG("PET_CONTROL_REJECT opcode=CMSG_PET_ACTION reason=unknown_spell account=%u player=%s pet=%s spell=%u",
                    GetAccountId(), _player->GetGuidStr().c_str(), petGuid.GetString().c_str(), spellid);
                return;
            }

            if (pet->GetCharmInfo() && pet->GetCharmInfo()->GetGlobalCooldownMgr().HasGlobalCooldown(spellInfo))
            {
                return;
            }

            for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
            {
                SpellEffectEntry const* spellEffect = spellInfo->GetSpellEffect(SpellEffectIndex(i));
                if (!spellEffect)
                {
                    continue;
                }

                if (spellEffect->EffectImplicitTargetA == TARGET_ALL_ENEMY_IN_AREA
                    || spellEffect->EffectImplicitTargetA == TARGET_ALL_ENEMY_IN_AREA_INSTANT
                    || spellEffect->EffectImplicitTargetA == TARGET_ALL_ENEMY_IN_AREA_CHANNELED)
                    return;
            }

            // do not cast not learned spells
            if (!pet->HasSpell(spellid) || IsPassiveSpell(spellInfo))
            {
                return;
            }

            _player->SetInCombatState(true, unit_target);

            pet->clearUnitState(UNIT_STAT_MOVING);

            Spell* spell = new Spell(pet, spellInfo, false);

            SpellCastResult result = spell->CheckPetCast(unit_target);

            const SpellRangeEntry* sRange = sSpellRangeStore.LookupEntry(spellInfo->GetRangeIndex());

            if (unit_target && !(pet->IsWithinDistInMap(unit_target, sRange->maxRange) && pet->IsWithinLOSInMap(unit_target, world::terrain::ModelIgnoreFlags::M2))
                && !(GetPlayer()->IsFriendlyTo(unit_target) || pet->HasAuraType(SPELL_AURA_MOD_POSSESS)))
            {
                if (ownedPet)
                {
                    ownedPet->SetSpellOpener(spellid, sRange->minRange, sRange->maxRange);
                }
                spell->finish(false);
                delete spell;

                pet->AttackStop();
                pet->GetMotionMaster()->Clear();

                if (controlledCreature && controlledCreature->AI())
                {
                    controlledCreature->AI()->AttackStart(unit_target);
                }
                 // 10% chance to play special warlock pet attack talk, else growl
                if (((Creature*)pet)->IsPet() && ((Pet*)pet)->getPetType() == SUMMON_PET && pet != unit_target && roll_chance_i(10))
                {
                    pet->SendPetTalk((uint32)PET_TALK_ATTACK);
                }

                pet->SendPetAIReaction();

                return;
            }

            // auto turn to target unless possessed
            if (result == SPELL_FAILED_UNIT_NOT_INFRONT && !pet->HasAuraType(SPELL_AURA_MOD_POSSESS))
            {
                if (unit_target)
                {
                    pet->SetInFront(unit_target);
                    if (unit_target->GetTypeId() == TYPEID_PLAYER)
                    {
                        pet->SendCreateUpdateToPlayer((Player*)unit_target);
                    }
                }
                else if (Unit* unit_target2 = spell->m_targets.getUnitTarget())
                {
                    pet->SetInFront(unit_target2);
                    if (unit_target2->GetTypeId() == TYPEID_PLAYER)
                    {
                        pet->SendCreateUpdateToPlayer((Player*)unit_target2);
                    }
                }
                if (Unit* powner = pet->GetCharmerOrOwner())
                    if (powner->GetTypeId() == TYPEID_PLAYER)
                    {
                        pet->SendCreateUpdateToPlayer((Player*)powner);
                    }
                result = SPELL_CAST_OK;
            }

            if (result == SPELL_CAST_OK)
            {
                ((Creature*)pet)->AddCreatureSpellCooldown(spellid);

                unit_target = spell->m_targets.getUnitTarget();

                if (ownedPet)
                {
                    ownedPet->SetSpellOpener();
                }
                spell->SpellStart(&(spell->m_targets));
            }
            else
            {
                if (pet->HasAuraType(SPELL_AURA_MOD_POSSESS))
                {
                    Spell::SendCastResult(GetPlayer(), spellInfo, 0, result);
                }
                else
                {
                    Unit* owner = pet->GetCharmerOrOwner();
                    if (owner && owner->GetTypeId() == TYPEID_PLAYER)
                    {
                        Spell::SendCastResult((Player*)owner, spellInfo, 0, result, true);
                    }
                }

                if (!((Creature*)pet)->HasSpellCooldown(spellid))
                {
                    GetPlayer()->SendClearCooldown(spellid, pet);
                }

                if (ownedPet)
                {
                    ownedPet->SetSpellOpener();
                }
                spell->finish(false);
                delete spell;
            }
            break;
        }
        default:
            DEBUG_LOG("PET_CONTROL_REJECT opcode=CMSG_PET_ACTION reason=unknown_action account=%u player=%s pet=%s action_type=%u action=%u",
                    GetAccountId(), _player->GetGuidStr().c_str(), petGuid.GetString().c_str(),
                    uint32(flag), spellid);
    }
}

/**
 * @brief Handles a request to stop the active pet attack.
 *
 * @param recv_data The incoming stop-attack packet.
 */
void WorldSession::HandlePetStopAttack(WorldPacket& recv_data)
{
    DEBUG_LOG("WORLD: Received opcode CMSG_PET_STOP_ATTACK");

    ObjectGuid petGuid;
    if (!MopCompactPackets::ReadPetStopAttack(recv_data, petGuid))
    {
        DEBUG_LOG("PET_CONTROL_REJECT opcode=CMSG_PET_STOP_ATTACK reason=malformed account=%u player=%s",
            GetAccountId(), GetPlayer()->GetGuidStr().c_str());
        return;
    }

    Unit* pet = GetPlayer()->GetMap()->GetUnit(petGuid);    // pet or controlled creature/player
    if (!pet)
    {
        DEBUG_LOG("PET_CONTROL_REJECT opcode=CMSG_PET_STOP_ATTACK reason=not_found account=%u player=%s pet=%s",
            GetAccountId(), GetPlayer()->GetGuidStr().c_str(),
            petGuid.GetString().c_str());
        return;
    }

    if ((petGuid != GetPlayer()->GetPetGuid() &&
            petGuid != GetPlayer()->GetCharmGuid()) ||
        GetPlayer()->GetObjectGuid() != pet->GetCharmerOrOwnerGuid())
    {
        DEBUG_LOG("PET_CONTROL_REJECT opcode=CMSG_PET_STOP_ATTACK reason=not_controlled account=%u player=%s pet=%s",
            GetAccountId(), GetPlayer()->GetGuidStr().c_str(),
            petGuid.GetString().c_str());
        return;
    }

    if (!pet->IsAlive())
    {
        return;
    }

    pet->AttackStop();
}

/**
 * @brief Handles a client request for a pet name query.
 *
 * @param recv_data The incoming pet name query packet.
 */
void WorldSession::HandlePetNameQueryOpcode(WorldPacket& recv_data)
{
    DETAIL_LOG("HandlePetNameQuery. CMSG_PET_NAME_QUERY");

    // The pre-MoP body was a raw uint32 then a raw GUID. At 18414 both are
    // packed behind sixteen interleaved presence bits, and the pet number is
    // carried as eight bytes. See MopCompactPackets::ReadPetNameQuery.
    ObjectGuid petguid;
    uint64 petnumber = 0;
    MopCompactPackets::ReadPetNameQuery(recv_data, petguid, petnumber);

    SendPetNameQuery(petguid, petnumber);
}

/**
 * @brief Sends pet name data for a specific pet number and guid.
 *
 * @param petguid The pet guid.
 * @param petnumber The pet number.
 */
void WorldSession::SendPetNameQuery(ObjectGuid petguid, uint64 petnumber)
{
    Creature* pet = _player->GetMap()->GetAnyTypeCreature(petguid);
    if (!pet || !pet->GetCharmInfo() ||
        uint64(pet->GetCharmInfo()->GetPetNumber()) != petnumber)
    {
        // Not found. One bit clear, then the number echoed back, so the client
        // can retire the request rather than wait on it.
        WorldPacket data(SMSG_PET_NAME_QUERY_RESPONSE, 1 + 8);
        MopCompactPackets::BuildPetNameQueryResponse(data, petnumber, NULL, 0, NULL);
        _player->GetSession()->SendPacket(&data);
        return;
    }

    char const* name = pet->GetName();

    // creature pets have localization like other creatures
    if (!pet->GetOwnerGuid().IsPlayer())
    {
        int loc_idx = GetSessionDbLocaleIndex();
        sObjectMgr.GetCreatureLocaleStrings(pet->GetEntry(), loc_idx, &name);
    }

    std::string petName = name ? name : "";

    // Declined names are deliberately NOT sent. Every observed response had all
    // five length fields zero, which pins the 36-bit run before the name length
    // but not its division into five 7-bit fields and a spare -- that split is a
    // hypothesis. Feeding real declined names through an unproven grammar would
    // put a guess on the wire for the locales that have them, so the extension
    // stays suppressed until a body or the client's reader proves the layout.
    // The zero-declined path below is the proven one and is what every observed
    // response used.
    std::string const* declined = NULL;

    WorldPacket data(SMSG_PET_NAME_QUERY_RESPONSE, 6 + petName.size() + 4 + 8);
    MopCompactPackets::BuildPetNameQueryResponse(data, petnumber, &petName,
        pet->GetUInt32Value(UNIT_FIELD_PET_NAME_TIMESTAMP), declined);
    _player->GetSession()->SendPacket(&data);
}

/**
 * @brief Handles updates to the pet action bar layout and autocast states.
 *
 * @param recv_data The incoming pet set-action packet.
 */
void WorldSession::HandlePetSetAction(WorldPacket& recv_data)
{
    uint32 position = 0;
    uint32 actionData = 0;
    ObjectGuid petGuid;
    if (!MopCompactPackets::ReadPetSetAction(recv_data, position, actionData, petGuid))
        return;
    if (position >= MAX_UNIT_ACTION_BAR_INDEX)
        return;
    if (petGuid != _player->GetPetGuid() && petGuid != _player->GetCharmGuid())
        return;

    Creature* controlled = _player->GetMap()->GetAnyTypeCreature(petGuid);
    if (!controlled || controlled->GetObjectGuid() != petGuid ||
        controlled->GetCharmerOrOwnerGuid() != _player->GetObjectGuid())
        return;

    Pet* pet = controlled->IsPet() ? static_cast<Pet*>(controlled) : nullptr;
    bool const eligibleCharm = !pet && petGuid == _player->GetCharmGuid() &&
        controlled->IsCharmed() && !controlled->IsVehicle();
    if (!pet && !eligibleCharm)
        return;
    if (pet && (pet->GetModeFlags() & PET_MODE_DISABLE_ACTIONS))
        return;

    CharmInfo* charmInfo = controlled->GetCharmInfo();
    if (!charmInfo)
        return;

    uint32 const spellId = UNIT_ACTION_BUTTON_ACTION(actionData);
    uint8 const requestedType = UNIT_ACTION_BUTTON_TYPE(actionData);
    if (!spellId || (requestedType != ACT_DISABLED && requestedType != ACT_ENABLED))
        return;

    SpellEntry const* spellInfo = sSpellStore.LookupEntry(spellId);
    if (!spellInfo || !controlled->HasSpell(spellId) || IsPassiveSpell(spellInfo))
        return;

    UnitActionBarEntry const* current = charmInfo->GetActionBarEntry(uint8(position));
    if (!current || current->GetAction() != spellId ||
        (current->GetType() != ACT_DISABLED && current->GetType() != ACT_ENABLED))
        return;

    if ((pet && !pet->CanToggleAutocast(spellId)) ||
        (eligibleCharm && !charmInfo->CanToggleCreatureAutocast(spellId)))
        return;

    bool const enabled = requestedType == ACT_ENABLED;
    if (pet)
        pet->ToggleAutocast(spellId, enabled);
    else
        charmInfo->ToggleCreatureAutocast(spellId, enabled);

    charmInfo->SetActionBar(uint8(position), spellId, ActiveStates(requestedType));
}

/**
 * @brief Handles hunter pet renaming and persists the new name.
 *
 * @param recv_data The incoming pet rename packet.
 */
void WorldSession::HandlePetRename(WorldPacket& recv_data)
{
    DETAIL_LOG("HandlePetRename. CMSG_PET_RENAME");

    ObjectGuid petGuid;
    uint8 isdeclined;

    std::string name;
    DeclinedName declinedname;

    recv_data >> petGuid;
    recv_data >> name;
    recv_data >> isdeclined;

    Pet* pet = _player->GetMap()->GetPet(petGuid);
    // check it!
    if (!pet || pet->getPetType() != HUNTER_PET ||
            !pet->HasByteFlag(UNIT_FIELD_BYTES_2, 2, UNIT_CAN_BE_RENAMED) ||
            pet->GetOwnerGuid() != _player->GetObjectGuid() || !pet->GetCharmInfo())
        return;

    PetNameInvalidReason res = ObjectMgr::CheckPetName(name);
    if (res != PET_NAME_SUCCESS)
    {
        SendPetNameInvalid(res, name, NULL);
        return;
    }

    if (sObjectMgr.IsReservedName(name))
    {
        SendPetNameInvalid(PET_NAME_RESERVED, name, NULL);
        return;
    }

    pet->SetName(name);

    if (_player->GetGroup())
    {
        _player->SetGroupUpdateFlag(GROUP_UPDATE_FLAG_PET_NAME);
    }

    pet->RemoveByteFlag(UNIT_FIELD_BYTES_2, 2, UNIT_CAN_BE_RENAMED);

    if (isdeclined)
    {
        for (int i = 0; i < MAX_DECLINED_NAME_CASES; ++i)
        {
            recv_data >> declinedname.name[i];
        }

        std::wstring wname;
        Utf8toWStr(name, wname);
        if (!ObjectMgr::CheckDeclinedNames(GetMainPartOfName(wname, 0), declinedname))
        {
            SendPetNameInvalid(PET_NAME_DECLENSION_DOESNT_MATCH_BASE_NAME, name, &declinedname);
            return;
        }
    }

    CharacterDatabase.BeginTransaction();
    if (isdeclined)
    {
        for (int i = 0; i < MAX_DECLINED_NAME_CASES; ++i)
        {
            CharacterDatabase.escape_string(declinedname.name[i]);
        }
        CharacterDatabase.PExecute("DELETE FROM `character_pet_declinedname` WHERE `owner` = '%u' AND `id` = '%u'", _player->GetGUIDLow(), pet->GetCharmInfo()->GetPetNumber());
        CharacterDatabase.PExecute("INSERT INTO `character_pet_declinedname` (`id`, `owner`, `genitive`, `dative`, `accusative`, `instrumental`, `prepositional`) VALUES ('%u','%u','%s','%s','%s','%s','%s')",
                                   pet->GetCharmInfo()->GetPetNumber(), _player->GetGUIDLow(), declinedname.name[0].c_str(), declinedname.name[1].c_str(), declinedname.name[2].c_str(), declinedname.name[3].c_str(), declinedname.name[4].c_str());
    }

    CharacterDatabase.escape_string(name);
    CharacterDatabase.PExecute("UPDATE `character_pet` SET `name` = '%s', `renamed` = '1' WHERE `owner` = '%u' AND `id` = '%u'", name.c_str(), _player->GetGUIDLow(), pet->GetCharmInfo()->GetPetNumber());
    CharacterDatabase.CommitTransaction();

    pet->SetUInt32Value(UNIT_FIELD_PET_NAME_TIMESTAMP, uint32(time(NULL)));
}

/**
 * @brief Handles abandoning or dismissing a pet or charm.
 *
 * @param recv_data The incoming pet abandon packet.
 */
void WorldSession::HandlePetAbandon(WorldPacket& recv_data)
{
    ObjectGuid guid;
    recv_data >> guid;                                      // pet guid

    DETAIL_LOG("HandlePetAbandon. CMSG_PET_ABANDON pet guid is %s", guid.GetString().c_str());

    if (!_player->IsInWorld())
    {
        return;
    }

    // pet/charmed
    if (Creature* pet = _player->GetMap()->GetAnyTypeCreature(guid))
    {
        if (pet->IsPet())
        {
            ((Pet*)pet)->Unsummon(PET_SAVE_AS_DELETED, _player);
        }
        else if (pet->GetObjectGuid() == _player->GetCharmGuid())
        {
            _player->Uncharm();
        }
    }
}

/**
 * @brief Handles pet spell autocast toggles.
 *
 * @param recvPacket The incoming pet autocast packet.
 */
void WorldSession::HandlePetSpellAutocastOpcode(WorldPacket& recvPacket)
{
    DETAIL_LOG("CMSG_PET_SPELL_AUTOCAST");

    ObjectGuid guid;
    uint32 spellid;
    uint8  state;                                           // 1 for on, 0 for off
    recvPacket >> guid >> spellid >> state;

    Creature* pet = _player->GetMap()->GetAnyTypeCreature(guid);
    if (!pet || (guid != _player->GetPetGuid() && guid != _player->GetCharmGuid()))
    {
        sLog.outError("HandlePetSpellAutocastOpcode. %s isn't pet of %s .", guid.GetString().c_str(), GetPlayer()->GetGuidStr().c_str());
        return;
    }

    // do not add not learned spells/ passive spells
    if (!pet->HasSpell(spellid) || IsPassiveSpell(spellid))
    {
        return;
    }

    CharmInfo* charmInfo = pet->GetCharmInfo();
    if (!charmInfo)
    {
        sLog.outError("WorldSession::HandlePetSpellAutocastOpcod: %s is considered pet-like but doesn't have a charminfo!", guid.GetString().c_str());
        return;
    }

    if (pet->IsCharmed())
        // state can be used as boolean
        pet->GetCharmInfo()->ToggleCreatureAutocast(spellid, state);
    else
    {
        ((Pet*)pet)->ToggleAutocast(spellid, state);
    }

    charmInfo->SetSpellAutocast(spellid, state);
}

/**
 * @brief Handles an explicit pet spell cast request.
 *
 * @param recvPacket The incoming pet cast-spell packet.
 */
void WorldSession::HandlePetCastSpellOpcode(WorldPacket& recvPacket)
{
    DETAIL_LOG("WORLD: CMSG_PET_CAST_SPELL");

    ObjectGuid guid;
    uint32 spellid;
    uint8  cast_count;
    uint8  cast_flags;                                      // flags (if 0x02 - some additional data are received)

    recvPacket >> guid >> cast_count >> spellid >> cast_flags;

    DEBUG_LOG("WORLD: CMSG_PET_CAST_SPELL, %s, cast_count: %u, spellid %u, cast_flags %u", guid.GetString().c_str(), cast_count, spellid, cast_flags);

    Creature* pet = _player->GetMap()->GetAnyTypeCreature(guid);

    if (!pet || (guid != _player->GetPetGuid() && guid != _player->GetCharmGuid()))
    {
        sLog.outError("HandlePetCastSpellOpcode: %s isn't pet of %s .", guid.GetString().c_str(), GetPlayer()->GetGuidStr().c_str());
        return;
    }

    SpellEntry const* spellInfo = sSpellStore.LookupEntry(spellid);
    if (!spellInfo)
    {
        sLog.outError("WORLD: unknown PET spell id %i", spellid);
        return;
    }

    if (pet->GetCharmInfo() && pet->GetCharmInfo()->GetGlobalCooldownMgr().HasGlobalCooldown(spellInfo))
    {
        return;
    }

    Aura* triggeredByAura = pet->GetTriggeredByClientAura(spellid);

    // do not cast not learned spells
    if ((!triggeredByAura && !pet->HasSpell(spellid)) || IsPassiveSpell(spellInfo))
    {
        return;
    }

    SpellCastTargets targets;

    recvPacket >> targets.ReadForCaster(pet);

    targets.ReadAdditionalData(recvPacket, cast_flags);

    pet->clearUnitState(UNIT_STAT_MOVING);

    Spell* spell = new Spell(pet, spellInfo, triggeredByAura ? true : false, pet->GetObjectGuid(), triggeredByAura ? triggeredByAura->GetSpellProto() : NULL);
    spell->m_cast_count = cast_count;                       // probably pending spell cast
    spell->m_targets = targets;

    SpellCastResult result = triggeredByAura ? SPELL_CAST_OK : spell->CheckPetCast(NULL);
    if (result == SPELL_CAST_OK)
    {
        pet->AddCreatureSpellCooldown(spellid);
        spell->SpellStart(&(spell->m_targets), triggeredByAura);
    }
    else
    {
        Unit* owner = pet->GetCharmerOrOwner();
        if (owner && owner->GetTypeId() == TYPEID_PLAYER && !triggeredByAura)
        {
            Spell::SendCastResult((Player*)owner, spellInfo, 0, result, true);
        }

        if (!pet->HasSpellCooldown(spellid) && !triggeredByAura)
        {
            GetPlayer()->SendClearCooldown(spellid, pet);
        }

        spell->finish(false);
        delete spell;
    }
}

/**
 * @brief Sends a pet-name-invalid response to the client.
 *
 * @param error The invalid-name error code.
 * @param name The rejected name.
 */
void WorldSession::SendPetNameInvalid(uint32 error, const std::string& name, DeclinedName* declinedName)
{
    WorldPacket data(SMSG_PET_NAME_INVALID, 4 + name.size() + 1 + 1);
    data << uint32(error);
    data << name;
    if (declinedName)
    {
        data << uint8(1);
        for (uint32 i = 0; i < MAX_DECLINED_NAME_CASES; ++i)
        {
            data << declinedName->name[i];
        }
    }
    else
    {
        data << uint8(0);
    }
    SendPacket(&data);
}

void WorldSession::HandleDismissCritter(WorldPacket& recvData)
{
    ObjectGuid guid;
    recvData >> guid;

    DEBUG_LOG("WORLD: Received CMSG_DISMISS_CRITTER for %s", guid.GetString().c_str());
    Unit* pet = _player->GetMap()->GetAnyTypeCreature(guid);
    if (!pet)
    {
        DEBUG_LOG("Vanitypet %s does not exist - Player %s (guid %u, account: %u) attempted to dismiss it (possibly lagged out)",
        guid.GetString().c_str(), GetPlayer()->GetName(), GetPlayer()->GetGUIDLow(), GetAccountId());
        return;
    }

    if (_player->GetCritterGuid() == guid)
    {
        if (pet->GetTypeId() == TYPEID_UNIT && ((Creature*)pet)->IsTemporarySummon())
        {
            ((TemporarySummon*)pet)->UnSummon();
        }
    }
}
