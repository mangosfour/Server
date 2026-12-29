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
 * @file UnitMastery.cpp
 * @brief What the masteries do that is more than a number on an aura.
 *
 * The amounts come from Player::UpdateMasteryAuras. Stagger and the charges of
 * Tigereye Brew are here because the masteries of the monk build on them.
 */

#include "Unit.h"
#include "Player.h"
#include "SpellAuras.h"
#include "SpellMgr.h"
#include "Util.h"
#include "DBCStores.h"

enum MasterySpells
{
    SPELL_BLOOD_PRESENCE            = 48263,
    SPELL_BLOOD_SHIELD_MASTERY      = 77513,
    SPELL_BLOOD_SHIELD              = 77535,

    SPELL_ECHO_OF_LIGHT             = 77489,

    SPELL_MASTER_DEMONOLOGIST       = 77219,
    SPELL_METAMORPHOSIS             = 103958,
    SPELL_EMBERSTORM                = 77220,
    SPELL_FIRE_AND_BRIMSTONE        = 108683,
    SPELL_BURNING_EMBERS            = 108647,
    SPELL_DEMONIC_FURY              = 104315,
    SPELL_GAIN_DEMONIC_FURY         = 104314,
    SPELL_MASTER_GAINS_DEMONIC_FURY = 104330,               // only a number in the spells of the demons

    SPELL_FIRST_ICICLE              = 148012,               // five, each holds the damage of one icicle
    SPELL_FIRST_ICICLE_MISSILE      = 148017,               // five, without damage
    SPELL_ICICLE_DAMAGE             = 148022,
    SPELL_LAUNCH_ICICLES            = 148023,

    SPELL_ELUSIVE_BRAWLER           = 117906,
    SPELL_STANCE_OF_THE_STURDY_OX   = 115069,
    SPELL_BREWMASTER_TRAINING       = 117967,
    SPELL_FORTIFYING_BREW           = 120954,
    SPELL_SHUFFLE                   = 115307,
    SPELL_STAGGER                   = 124255,
    SPELL_HEAVY_STAGGER             = 124273,
    SPELL_MODERATE_STAGGER          = 124274,
    SPELL_LIGHT_STAGGER             = 124275,

    SPELL_BREWING_TIGEREYE_BREW     = 123980,
    SPELL_TIGEREYE_BREW_CHARGE      = 125195,
    SPELL_BOTTLED_FURY              = 115636
};

static uint32 const MAX_ICICLES = 5;
static int32 const STAGGER_TICKS = 10;                      // one per second

/**
 * @brief Gets the amount of an effect of an aura the unit has.
 *
 * @param spellId The spell of the aura.
 * @param effIndex The effect.
 * @return The amount, or 0 without the aura.
 */
int32 Unit::GetAuraAmount(uint32 spellId, SpellEffectIndex effIndex) const
{
    Aura const* aura = const_cast<Unit*>(this)->GetAura(spellId, effIndex);
    return aura ? aura->GetModifier()->m_amount : 0;
}

/**
 * @brief Gets the change of the damage of a spell or attack by the mastery of a warlock.
 *
 * @param spellProto The spell, or nullptr for an attack.
 * @return The factor for the damage.
 */
float Unit::GetMasteryDamageMod(SpellEntry const* spellProto) const
{
    Unit const* master = GetOwner() ? GetOwner() : this;
    float mod = 1.0f;

    // the demons, the warlock, and three times as much for the warlock as a demon
    if (int32 amount = master->GetAuraAmount(SPELL_MASTER_DEMONOLOGIST, EFFECT_INDEX_0))
    {
        mod += amount * (master == this && HasAura(SPELL_METAMORPHOSIS) ? 3 : 1) / 100.0f;
    }

    if (master != this || !spellProto)
    {
        return mod;
    }

    switch (spellProto->ID)
    {
        case 116858:                                        // Chaos Bolt
        case 17877:                                         // Shadowburn
            mod *= (100.0f + GetAuraAmount(SPELL_EMBERSTORM, EFFECT_INDEX_0)) / 100.0f;
            break;
        case 108685:                                        // Conflagrate, Immolate and Incinerate
        case 108686:                                        // with Fire and Brimstone
        case 114654:
        {
            SpellEntry const* fireAndBrimstone = sSpellStore.LookupEntry(SPELL_FIRE_AND_BRIMSTONE);
            if (fireAndBrimstone)
            {
                mod *= fireAndBrimstone->CalculateSimpleValue(SpellEffectIndex(5)) / 100.0f;
            }
            mod *= (100.0f + GetAuraAmount(SPELL_EMBERSTORM, EFFECT_INDEX_0)) / 100.0f;
            break;
        }
        default:
            break;
    }

    return mod;
}

/**
 * @brief Gives a warlock Demonic Fury or Burning Embers for the damage of a spell.
 *
 * @param spellProto The spell of the warlock or the demon.
 * @param crit True if it was critical.
 * @param firstTarget True for one of the targets the spell hit at once.
 */
void Unit::GainWarlockPower(SpellEntry const* spellProto, bool crit, bool firstTarget)
{
    Unit* master = GetOwner() ? GetOwner() : this;
    if (master->GetTypeId() != TYPEID_PLAYER || master->getClass() != CLASS_WARLOCK)
    {
        return;
    }

    if (master->HasAura(SPELL_DEMONIC_FURY))
    {
        int32 fury = 0;
        switch (spellProto->ID)
        {
            case 146739:                                    // Corruption
                fury = 4;
                break;
            case 47960:                                     // Shadowflame
                fury = 2;
                break;
            case 5857:                                      // Hellfire
                fury = firstTarget ? 10 : 3;
                break;
            default:
                for (uint32 i = 0; i < MAX_EFFECT_INDEX && firstTarget; ++i)
                {
                    SpellEffectEntry const* effect = spellProto->GetSpellEffect(SpellEffectIndex(i));
                    if (effect && effect->Effect == SPELL_EFFECT_TRIGGER_SPELL_WITH_VALUE &&
                        (effect->EffectTriggerSpell == SPELL_GAIN_DEMONIC_FURY || effect->EffectTriggerSpell == SPELL_MASTER_GAINS_DEMONIC_FURY))
                    {
                        fury += effect->CalculateSimpleValue();
                    }
                }
                break;
        }

        if (fury)
        {
            master->ModifyPower(POWER_DEMONIC_FURY, fury);
        }
    }
    else if (master == this && HasAura(SPELL_BURNING_EMBERS))
    {
        // ten of these are an ember
        switch (spellProto->ID)
        {
            case 29722:                                     // Incinerate
            case 114654:
            case 17962:                                     // Conflagrate
            case 108685:
            case 77799:                                     // Fel Flame
                ModifyPower(POWER_BURNING_EMBERS, crit ? 2 : 1);
                break;
            case 348:                                       // Immolate
            case 108686:
                if (crit)
                {
                    ModifyPower(POWER_BURNING_EMBERS, 1);
                }
                break;
            default:
                break;
        }
    }
}

/**
 * @brief Adds to the Echo of Light on a unit.
 *
 * @param target The unit that was healed.
 * @param amount What the echo is to heal in all.
 */
void Unit::AddEchoOfLight(Unit* target, int32 amount)
{
    SpellEntry const* echo = sSpellStore.LookupEntry(SPELL_ECHO_OF_LIGHT);
    if (!echo)
    {
        return;
    }

    // what is left of the last one is added to the new one
    if (SpellAuraHolder* holder = target->GetSpellAuraHolder(SPELL_ECHO_OF_LIGHT, GetObjectGuid()))
    {
        if (Aura* tick = holder->GetAuraByEffectIndex(EFFECT_INDEX_0))
        {
            amount += tick->GetModifier()->m_amount * std::max(int32(tick->GetAuraMaxTicks()) - int32(tick->GetAuraTicks()), 0);
        }
    }

    amount /= std::max<int32>(GetSpellAuraMaxTicks(echo), 1);
    if (amount > 0)
    {
        CastCustomSpell(target, SPELL_ECHO_OF_LIGHT, &amount, NULL, NULL, true);
    }
}

/**
 * @brief Turns a share of the healing of Death Strike into a shield against physical damage.
 *
 * @param healed The healing.
 */
void Unit::AddBloodShield(int32 healed)
{
    if (!HasAura(SPELL_BLOOD_PRESENCE))
    {
        return;
    }

    int32 amount = int32(int64(healed) * GetAuraAmount(SPELL_BLOOD_SHIELD_MASTERY, EFFECT_INDEX_0) / 100);
    if (amount <= 0)
    {
        return;
    }

    // it grows up to the health of the death knight
    amount = std::min<int32>(amount + GetAuraAmount(SPELL_BLOOD_SHIELD, EFFECT_INDEX_0), GetMaxHealth());
    CastCustomSpell(this, SPELL_BLOOD_SHIELD, &amount, NULL, NULL, true);
}

/**
 * @brief Puts off a part of the physical damage a brewmaster would take.
 *
 * @param damage The damage.
 * @return The part that comes over the next ten seconds instead.
 */
uint32 Unit::StaggerDamage(uint32 damage)
{
    if (!HasAura(SPELL_STANCE_OF_THE_STURDY_OX))
    {
        return 0;
    }

    SpellEntry const* stance = sSpellStore.LookupEntry(SPELL_STANCE_OF_THE_STURDY_OX);
    int32 percent = stance ? stance->CalculateSimpleValue(SpellEffectIndex(7)) : 0;
    percent += GetAuraAmount(SPELL_ELUSIVE_BRAWLER, EFFECT_INDEX_0);
    percent += GetAuraAmount(SPELL_SHUFFLE, EFFECT_INDEX_1);
    if (HasAura(SPELL_FORTIFYING_BREW))
    {
        percent += GetAuraAmount(SPELL_BREWMASTER_TRAINING, EFFECT_INDEX_1);
    }

    uint32 staggered = uint32(uint64(damage) * std::min(std::max(percent, 0), 100) / 100);
    if (!staggered)
    {
        return 0;
    }

    int32 left = int32(staggered);
    SpellAuraHolder* holder = GetSpellAuraHolder(SPELL_STAGGER, GetObjectGuid());
    Aura* tick = holder ? holder->GetAuraByEffectIndex(EFFECT_INDEX_0) : NULL;
    if (tick)
    {
        // the seconds go on, or somebody who is hit all the time would never pay
        left += tick->GetModifier()->m_amount * ((holder->GetAuraDuration() + IN_MILLISECONDS - 1) / IN_MILLISECONDS);
        tick->GetModifier()->m_amount = std::max(left / STAGGER_TICKS, 1);
    }
    else
    {
        int32 amount = std::max(left / STAGGER_TICKS, 1);
        CastCustomSpell(this, SPELL_STAGGER, &amount, NULL, NULL, true);
        holder = GetSpellAuraHolder(SPELL_STAGGER, GetObjectGuid());
    }

    if (!holder)
    {
        return 0;
    }

    holder->SetAuraMaxDuration(STAGGER_TICKS * IN_MILLISECONDS);
    holder->SetAuraDuration(STAGGER_TICKS * IN_MILLISECONDS);
    holder->SendAuraUpdate(false);
    ShowStagger(std::max(left / STAGGER_TICKS, 1), left);
    return staggered;
}

/**
 * @brief Shows how heavy the damage is that was put off.
 *
 * @param perSecond The damage of each second.
 * @param left The damage that is left in all, 0 to take the sign away.
 */
void Unit::ShowStagger(int32 perSecond, int32 left)
{
    uint32 sign = 0;
    if (left > 0)
    {
        float share = float(perSecond) * 100.0f / GetMaxHealth();
        sign = share > 6.0f ? SPELL_HEAVY_STAGGER : share > 3.0f ? SPELL_MODERATE_STAGGER : SPELL_LIGHT_STAGGER;
    }

    for (uint32 spellId = SPELL_HEAVY_STAGGER; spellId <= SPELL_LIGHT_STAGGER; ++spellId)
    {
        if (spellId != sign)
        {
            RemoveAurasDueToSpell(spellId);
        }
    }

    if (sign)
    {
        CastCustomSpell(this, sign, &perSecond, &left, NULL, true);
    }
}

/**
 * @brief Forgets all damage that was put off (Purifying Brew).
 */
void Unit::ClearStagger()
{
    RemoveAurasDueToSpell(SPELL_STAGGER);
    ShowStagger(0, 0);
}

/**
 * @brief Counts the Chi a monk spends: it brews Tigereye Brew.
 *
 * @param chi The Chi.
 */
void Player::SpendChi(uint32 chi)
{
    int32 perCharge = GetAuraAmount(SPELL_BREWING_TIGEREYE_BREW, EFFECT_INDEX_0);
    if (perCharge <= 0)
    {
        m_brewedChi = 0;
        return;
    }

    for (m_brewedChi += chi; m_brewedChi >= uint32(perCharge); m_brewedChi -= perCharge)
    {
        CastSpell(this, SPELL_TIGEREYE_BREW_CHARGE, true);
        if (roll_chance_i(GetAuraAmount(SPELL_BOTTLED_FURY, EFFECT_INDEX_0)))
        {
            CastSpell(this, SPELL_TIGEREYE_BREW_CHARGE, true);
        }
    }
}

/**
 * @brief Drinks Tigereye Brew.
 *
 * @param consume True to take the charges away.
 * @return How many charges one drink takes.
 */
uint32 Player::DrinkTigereyeBrew(bool consume)
{
    SpellAuraHolder* charges = GetSpellAuraHolder(SPELL_TIGEREYE_BREW_CHARGE);
    if (!charges)
    {
        return 0;
    }

    uint32 count = std::min<uint32>(charges->GetStackAmount(), std::max(GetAuraAmount(SPELL_BREWING_TIGEREYE_BREW, EFFECT_INDEX_1), 1));
    if (consume)
    {
        RemoveAuraHolderFromStack(SPELL_TIGEREYE_BREW_CHARGE, count);
    }

    return count;
}

/**
 * @brief Keeps an icicle for later. With five already there, the oldest flies at once.
 *
 * @param target The unit that was hit.
 * @param damage The damage the icicle will do.
 */
void Player::StoreIcicle(Unit* target, int32 damage)
{
    uint32 slot = 0;
    while (slot < MAX_ICICLES && HasAura(SPELL_FIRST_ICICLE + slot))
    {
        ++slot;
    }

    if (slot == MAX_ICICLES)
    {
        slot = LaunchIcicle(target);
    }

    CastCustomSpell(this, SPELL_FIRST_ICICLE + slot, &damage, NULL, NULL, true);
}

/**
 * @brief Lets the oldest icicle fly.
 *
 * @param target The unit it hits.
 * @return The number of the icicle, or MAX_ICICLES if there is none.
 */
uint32 Player::LaunchIcicle(Unit* target)
{
    uint32 oldest = MAX_ICICLES;
    int32 duration = 0;
    for (uint32 i = 0; i < MAX_ICICLES; ++i)
    {
        SpellAuraHolder* holder = GetSpellAuraHolder(SPELL_FIRST_ICICLE + i);
        if (holder && (oldest == MAX_ICICLES || holder->GetAuraDuration() < duration))
        {
            oldest = i;
            duration = holder->GetAuraDuration();
        }
    }

    if (oldest != MAX_ICICLES)
    {
        int32 damage = GetAuraAmount(SPELL_FIRST_ICICLE + oldest, EFFECT_INDEX_0);
        RemoveAurasDueToSpell(SPELL_FIRST_ICICLE + oldest);
        CastSpell(target, SPELL_FIRST_ICICLE_MISSILE + oldest, true);
        CastCustomSpell(target, SPELL_ICICLE_DAMAGE, &damage, NULL, NULL, true);
    }

    return oldest;
}

/**
 * @brief Begins to let all icicles fly, one after the other (Ice Lance).
 *
 * @param target The unit they hit.
 */
void Player::StartIcicles(Unit* target)
{
    for (uint32 i = 0; i < MAX_ICICLES; ++i)
    {
        if (HasAura(SPELL_FIRST_ICICLE + i))
        {
            m_icicleTarget = target->GetObjectGuid();
            if (!HasAura(SPELL_LAUNCH_ICICLES))
            {
                CastSpell(this, SPELL_LAUNCH_ICICLES, true);
            }
            return;
        }
    }
}

/**
 * @brief The next icicle flies, or it ends without icicles or without a target.
 */
void Player::NextIcicle()
{
    Unit* target = GetMap()->GetUnit(m_icicleTarget);
    if (!target || !target->IsAlive() || LaunchIcicle(target) == MAX_ICICLES)
    {
        RemoveAurasDueToSpell(SPELL_LAUNCH_ICICLES);
    }
}
