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
 * @file Spell.h
 * @brief Spell casting system and spell-related structures.
 *
 * This file defines the Spell class which handles spell casting mechanics including:
 * - Spell targeting and target validation
 * - Spell effect execution
 * - Aura and damage application
 * - Projectile and animation handling
 * - Interrupt and loss of control handling
 * - Spell reflection and immunity
 * - Cooldown and resource management
 * - Triggered spell chains
 *
 * The file also contains SpellCastTargets for managing spell targets and related
 * flags and enumerations for spell behavior control.
 *
 * @see Spell for the main spell implementation
 * @see SpellCastTargets for spell target management
 * @see SpellEntry for spell database structures
 */

#ifndef MANGOS_H_SPELL
#define MANGOS_H_SPELL

#include "Common.h"
#include "GridDefines.h"
#include "SharedDefines.h"
#include "DBCEnums.h"
#include "ObjectGuid.h"
#include "Opcodes.h"
#include "WorldPacket.h"
#include "LootMgr.h"
#include "Unit.h"
#include "Player.h"

class WorldSession;
class WorldPacket;
class DynamicObj;
class Item;
class GameObject;
class Group;
class Aura;

/// @brief Spell casting flag enumeration.
///
/// Contains various flags that modify spell casting behavior including
/// visibility in combat log and special rendering effects.
enum SpellCastFlags
{
    CAST_FLAG_NONE              = 0x00000000,    ///< No casting flags set
    CAST_FLAG_HIDDEN_COMBATLOG  = 0x00000001,    ///< Hide spell from combat log
    CAST_FLAG_HAS_TRAJECTORY    = 0x00000002,    ///< Unknown flag 2
    CAST_FLAG_UNKNOWN3          = 0x00000004,    ///< Unknown flag 3
    CAST_FLAG_UNKNOWN4          = 0x00000008,    ///< Unknown flag 4
    CAST_FLAG_UNKNOWN5          = 0x00000010,    ///< Unknown flag 5
    CAST_FLAG_AMMO              = 0x00000020,    ///< Display projectile visual for spell
    CAST_FLAG_UNKNOWN7          = 0x00000040,    ///< Unknown flag 7 (used for trade skill recast)
                                                 ///< !0x41 mask used to call CGTradeSkillInfo::DoRecast
    CAST_FLAG_UNKNOWN8          = 0x00000080,    ///< @brief Unknown flag 8
    CAST_FLAG_UNKNOWN9          = 0x00000100,    ///< @brief Unknown flag 9
    CAST_FLAG_UNKNOWN10         = 0x00000200,
    CAST_FLAG_UNKNOWN11         = 0x00000400,
    CAST_FLAG_PREDICTED_POWER   = 0x00000800,               // wotlk, trigger rune cooldown
    CAST_FLAG_UNKNOWN13         = 0x00001000,
    CAST_FLAG_UNKNOWN14         = 0x00002000,
    CAST_FLAG_UNKNOWN15         = 0x00004000,
    CAST_FLAG_UNKNOWN16         = 0x00008000,
    CAST_FLAG_UNKNOWN17         = 0x00010000,
    CAST_FLAG_ADJUST_MISSILE    = 0x00020000,               // wotlk
    CAST_FLAG_UNKNOWN19         = 0x00040000,               // spell cooldown related (may be category cooldown)
    CAST_FLAG_VISUAL_CHAIN      = 0x00080000,               // wotlk
    CAST_FLAG_UNKNOWN21         = 0x00100000,
    CAST_FLAG_PREDICTED_RUNES   = 0x00200000,               // wotlk, rune cooldown list
    CAST_FLAG_IMMUNITY          = 0x04000000,               // spell cast school imminity info
    CAST_FLAG_UNKNOWN24         = 0x08000000,
    CAST_FLAG_UNKNOWN25         = 0x10000000,
    CAST_FLAG_UNKNOWN26         = 0x20000000,
    CAST_FLAG_HEAL_PREDICTION   = 0x40000000,               // heal prediction
    CAST_FLAG_UNKNOWN28         = 0x80000000,
};

enum SpellFlags
{
    SPELL_FLAG_NORMAL       = 0x00,
    SPELL_FLAG_REFLECTED    = 0x01,     // reflected spell
    SPELL_FLAG_REDIRECTED   = 0x02      // redirected spell
};

/// @brief Spell knockback/push direction enumeration.
///
/// Defines the direction and method for pushing targets away from the spell impact.
enum SpellNotifyPushType
{
    PUSH_IN_FRONT,        ///< Push target straight in front
    PUSH_IN_FRONT_90,     ///< Push target at 90 degree angle
    PUSH_IN_FRONT_30,     ///< Push target at 30 degree angle
    PUSH_IN_FRONT_15,     ///< Push target at 15 degree angle
    PUSH_IN_BACK,         ///< Push target backwards
    PUSH_SELF_CENTER,     ///< Push target from self center
    PUSH_DEST_CENTER,     ///< Push target from spell destination
    PUSH_TARGET_CENTER    ///< Push target from target center
};

/// @brief Check if spell is a taming spell for quest purposes.
/// @param spellId Spell ID to check
/// @return True if spell is a quest taming spell, false otherwise
bool IsQuestTameSpell(uint32 spellId);

namespace MaNGOS
{
    struct SpellNotifierPlayer;
    struct SpellNotifierCreatureAndPlayer;
}

class SpellCastTargets;
namespace MopSpellPackets
{
    struct CastSpellRequest;
}

/// @brief Reader helper for deserializing spell cast targets.
///
/// Provides a mechanism to read spell targets from network data while
/// maintaining reference to the caster for context.
struct SpellCastTargetsReader
{
    /// @brief Constructor
    /// @param _targets Reference to SpellCastTargets to populate
    /// @param _caster Pointer to the unit casting the spell
    explicit SpellCastTargetsReader(SpellCastTargets& _targets, Unit* _caster) : targets(_targets), caster(_caster) {}

    SpellCastTargets& targets;    /// Reference to the targets structure being populated
    Unit* caster;                 /// Pointer to casting unit for context
};

/// @brief Spell cast targets container and serialization.
///
/// Manages target selection for spells, including unit targets, game object targets,
/// item targets, and location-based targets. Handles serialization to/from network packets.
class SpellCastTargets
{
    public:
        SpellCastTargets();        /// Constructor initializes empty targets
        ~SpellCastTargets();       /// Destructor

        /// @brief Deserialize targets from network data
        /// @param data ByteBuffer containing serialized target data
        /// @param caster Unit casting the spell (for target validation)
        void read(ByteBuffer& data, Unit* caster);

        /// @brief Serialize targets to network data
        /// @param data ByteBuffer to write serialized targets
        void write(ByteBuffer& data) const;

        /// @brief Create a reader helper for deserialization
        /// @param caster Unit casting the spell
        /// @return SpellCastTargetsReader for deserialization
        SpellCastTargetsReader ReadForCaster(Unit* caster) { return SpellCastTargetsReader(*this, caster); }
        void ReadAdditionalData(WorldPacket& data, uint8& cast_flags);

        /// @brief Assignment operator
        /// @param target Source targets to copy
        /// @return Reference to this object
        SpellCastTargets& operator=(const SpellCastTargets& target)
        {
            m_unitTarget = target.m_unitTarget;
            m_itemTarget = target.m_itemTarget;
            m_GOTarget   = target.m_GOTarget;

            m_unitTargetGUID    = target.m_unitTargetGUID;
            m_GOTargetGUID      = target.m_GOTargetGUID;
            m_CorpseTargetGUID  = target.m_CorpseTargetGUID;
            m_itemTargetGUID    = target.m_itemTargetGUID;
            m_srcTransportGUID  = target.m_srcTransportGUID;
            m_destTransportGUID = target.m_destTransportGUID;

            m_itemTargetEntry  = target.m_itemTargetEntry;

            m_srcX = target.m_srcX;
            m_srcY = target.m_srcY;
            m_srcZ = target.m_srcZ;

            m_destX = target.m_destX;
            m_destY = target.m_destY;
            m_destZ = target.m_destZ;

            m_strTarget = target.m_strTarget;

            m_targetMask = target.m_targetMask;

            m_elevation = target.m_elevation;
            m_speed = target.m_speed;

            return *this;
        }

        void setUnitTarget(Unit* target);
        ObjectGuid getUnitTargetGuid() const { return m_unitTargetGUID; }
        Unit* getUnitTarget() const { return m_unitTarget; }
        ObjectGuid getObjectTargetGuid() const
        {
            if (m_unitTargetGUID)
                return m_unitTargetGUID;
            if (m_GOTargetGUID)
                return m_GOTargetGUID;
            return m_CorpseTargetGUID;
        }

        void setDestination(float x, float y, float z);
        void setSource(float x, float y, float z);
        void getDestination(float& x, float& y, float& z) const { x = m_destX; y = m_destY; z = m_destZ; }
        void getSource(float& x, float& y, float& z) const { x = m_srcX; y = m_srcY, z = m_srcZ; }

        void setGOTarget(GameObject* target);
        ObjectGuid getGOTargetGuid() const { return m_GOTargetGUID; }
        GameObject* getGOTarget() const { return m_GOTarget; }

        void setCorpseTarget(Corpse* corpse);
        ObjectGuid getCorpseTargetGuid() const { return m_CorpseTargetGUID; }

        void setItemTarget(Item* item);
        ObjectGuid getItemTargetGuid() const { return m_itemTargetGUID; }
        Item* getItemTarget() const { return m_itemTarget; }
        uint32 getItemTargetEntry() const { return m_itemTargetEntry; }

        void setTradeItemTarget(Player* caster);

        void updateTradeSlotItem()
        {
            if (m_itemTarget && (m_targetMask & TARGET_FLAG_TRADE_ITEM))
            {
                m_itemTargetGUID = m_itemTarget->GetObjectGuid();
                m_itemTargetEntry = m_itemTarget->GetEntry();
            }
        }

        bool IsEmpty() const { return !m_GOTargetGUID && !m_unitTargetGUID && !m_itemTarget && !m_CorpseTargetGUID; }

        void Update(Unit* caster);
        bool InitializeForCastRequest(Unit* caster, MopSpellPackets::CastSpellRequest const& request);

        float m_srcX, m_srcY, m_srcZ;
        float m_destX, m_destY, m_destZ;
        std::string m_strTarget;

        float GetElevation() const { return m_elevation; }
        float GetSpeed() const { return m_speed; }
        ObjectGuid getSourceTransportGuid() const { return m_srcTransportGUID; }
        ObjectGuid getDestinationTransportGuid() const { return m_destTransportGUID; }

        uint32 m_targetMask;

    private:
        // objects (can be used at spell creating and after Update at casting
        Unit* m_unitTarget;
        GameObject* m_GOTarget;
        Item* m_itemTarget;

        // object GUID/etc, can be used always
        ObjectGuid m_unitTargetGUID;
        ObjectGuid m_GOTargetGUID;
        ObjectGuid m_CorpseTargetGUID;
        ObjectGuid m_itemTargetGUID;
        ObjectGuid m_srcTransportGUID;
        ObjectGuid m_destTransportGUID;
        uint32 m_itemTargetEntry;

        float m_elevation;
        float m_speed;
};

namespace MopSpellPackets
{
    struct CategoryCooldown
    {
        int32 cooldownModifier = 0;
        uint32 category = 0;
    };

    inline bool ReadCategoryCooldownRequest(WorldPacket& in)
    {
        if (in.rpos() != in.size())
        {
            in.rpos(in.size());
            return false;
        }
        return true;
    }

    inline void BuildCategoryCooldown(WorldPacket& out,
        std::vector<CategoryCooldown> const& records)
    {
        MANGOS_ASSERT(records.size() < (size_t(1) << 21));
        out.Initialize(SMSG_CATEGORY_COOLDOWN, 3 + 8 * records.size());
        out.WriteBits(uint32(records.size()), 21);
        out.FlushBits();

        // The 18414 reader reverses the two fields before inserting them into
        // CATEGORYCOOLDOWN state: modifier is first on wire, category second.
        for (CategoryCooldown const& record : records)
            out << record.cooldownModifier << record.category;
    }

    struct SpellCooldown
    {
        uint32 spellId = 0;
        uint32 cooldownMs = 0;
    };

    inline void BuildSpellCooldown(WorldPacket& out, ObjectGuid ownerGuid,
        uint8 flags, std::vector<SpellCooldown> const& cooldowns)
    {
        MANGOS_ASSERT(cooldowns.size() < (size_t(1) << 21));
        out.Initialize(SMSG_SPELL_COOLDOWN, 13 + 8 * cooldowns.size());

        // Wow.exe 18414 reader sub_C7C5FE uses an inverse presence bit for
        // the optional flags byte, followed by a 21-bit cooldown count.
        out.WriteGuidMask<0, 6>(ownerGuid);
        out.WriteBit(flags == 0);
        out.WriteGuidMask<7, 3, 1, 5>(ownerGuid);
        out.WriteBits(uint32(cooldowns.size()), 21);
        out.WriteGuidMask<2, 4>(ownerGuid);
        out.FlushBits();

        for (SpellCooldown const& cooldown : cooldowns)
            out << cooldown.spellId << cooldown.cooldownMs;

        out.WriteGuidBytes<5, 3, 7>(ownerGuid);
        if (flags != 0)
            out << flags;
        out.WriteGuidBytes<4, 1, 0, 2, 6>(ownerGuid);
    }

    inline void BuildClearCooldowns(WorldPacket& out, ObjectGuid ownerGuid,
        std::vector<uint32> const& spellIds)
    {
        MANGOS_ASSERT(spellIds.size() < (size_t(1) << 22));
        out.Initialize(SMSG_CLEAR_COOLDOWNS, 12 + 4 * spellIds.size());

        // Wow.exe 18414 reader sub_C6FCAA uses a 22-bit spell count; terminal
        // sub_77AF67 resolves this GUID and clears every listed spell cooldown.
        out.WriteGuidMask<5, 6, 7, 3, 2>(ownerGuid);
        out.WriteBits(uint32(spellIds.size()), 22);
        out.WriteGuidMask<1, 0, 4>(ownerGuid);
        out.FlushBits();

        out.WriteGuidBytes<0, 1, 7, 4, 3, 5, 6>(ownerGuid);
        for (uint32 spellId : spellIds)
            out << spellId;
        out.WriteGuidBytes<2>(ownerGuid);
    }

    inline void BuildCooldownEvent(WorldPacket& out, ObjectGuid ownerGuid,
        uint32 spellId)
    {
        out.Initialize(SMSG_COOLDOWN_EVENT, 13);

        // Wow.exe 18414 reader sub_6D511A reconstructs the owner GUID around the
        // spell ID; resolved terminal sub_77AECB applies its cooldown event.
        out.WriteGuidMask<4, 7, 1, 5, 6, 0, 2, 3>(ownerGuid);
        out.FlushBits();
        out.WriteGuidBytes<5, 7>(ownerGuid);
        out << spellId;
        out.WriteGuidBytes<3, 1, 2, 4, 6, 0>(ownerGuid);
    }

    inline void BuildItemCooldown(WorldPacket& out, ObjectGuid itemGuid,
        uint32 spellId)
    {
        out.Initialize(SMSG_ITEM_COOLDOWN, 12);

        // Dynamic 18414 handler sub_77D70B reads a raw uint64 item GUID and
        // then a uint32 spell ID before installing the item's 30-second lock.
        out << itemGuid << spellId;
    }

    inline void BuildClearTarget(WorldPacket& out, ObjectGuid targetGuid)
    {
        out.Initialize(SMSG_CLEAR_TARGET, 9);

        // Wow.exe 18414 reader sub_6D4AFB reconstructs this packed GUID;
        // terminal sub_85876E forwards it to the client target-clear routine.
        out.WriteGuidMask<6, 2, 0, 4, 7, 1, 3, 5>(targetGuid);
        out.FlushBits();
        out.WriteGuidBytes<4, 0, 3, 5, 2, 7, 6, 1>(targetGuid);
    }

    inline void BuildChannelStart(WorldPacket& out, ObjectGuid casterGuid,
        uint32 spellId, uint32 durationMs)
    {
        out.Initialize(SMSG_CHANNEL_START, 18);

        // Wow.exe 18414 reader sub_C6AFEC brackets the caster GUID with
        // optional target and auxiliary-data bits. The current server path
        // has neither optional structure, so both presence bits stay clear.
        out.WriteGuidMask<7, 5, 4, 1>(casterGuid);
        out.WriteBit(false);
        out.WriteGuidMask<3, 2, 0, 6>(casterGuid);
        out.WriteBit(false);
        out.FlushBits();

        out.WriteGuidBytes<6, 7, 3, 1, 0>(casterGuid);
        out << durationMs;
        out.WriteGuidBytes<5, 4, 2>(casterGuid);
        out << spellId;
    }

    inline void BuildChannelUpdate(WorldPacket& out, ObjectGuid casterGuid,
        uint32 durationMs)
    {
        out.Initialize(SMSG_CHANNEL_UPDATE, 13);

        // Reader sub_C6915A reconstructs the caster before consuming the
        // remaining duration; zero duration drives the channel-stop path.
        out.WriteGuidMask<0, 3, 4, 1, 5, 2, 6, 7>(casterGuid);
        out.FlushBits();
        out.WriteGuidBytes<4, 7, 1, 2, 6, 5>(casterGuid);
        out << durationMs;
        out.WriteGuidBytes<0, 3>(casterGuid);
    }

    inline void BuildLearnedSpell(WorldPacket& out, uint32 spellId,
        bool suppressMessaging)
    {
        out.Initialize(SMSG_LEARNED_SPELL, 7);

        // Wow.exe 18414 reader sub_70D8B8 consumes a 22-bit count followed
        // by the conventional suppress-messaging bit, then the spell IDs.
        out.WriteBits(1, 22);
        out.WriteBit(suppressMessaging);
        out.FlushBits();
        out << spellId;
    }

    inline void BuildRemovedSpell(WorldPacket& out, uint32 spellId)
    {
        out.Initialize(SMSG_REMOVED_SPELL, 7);

        // Wow.exe 18414 reader sub_6B0AD9 consumes a 22-bit count before the
        // removed spell-ID array.
        out.WriteBits(1, 22);
        out.FlushBits();
        out << spellId;
    }

    inline void BuildPetLearnedSpell(WorldPacket& out, uint32 spellId)
    {
        out.Initialize(SMSG_PET_LEARNED_SPELL, 7);

        // Wow.exe 18414 constructor sub_6B0B96 delegates to shared reader
        // sub_6B0AD9: a 22-bit count followed by the pet spell-ID array;
        // semantic handler sub_7B8F82 consumes it as newly learned pet spells.
        out.WriteBits(1, 22);
        out.FlushBits();
        out << spellId;
    }

    inline void BuildPetRemovedSpell(WorldPacket& out, uint32 spellId)
    {
        out.Initialize(SMSG_PET_REMOVED_SPELL, 7);

        // Both pet mutation routes share sub_6B0AD9; semantic handler
        // sub_7B906D consumes this array as removed pet spells.
        out.WriteBits(1, 22);
        out.FlushBits();
        out << spellId;
    }

    inline void BuildSupersededSpell(WorldPacket& out, uint32 oldSpellId,
        uint32 newSpellId)
    {
        out.Initialize(SMSG_SUPERCEDED_SPELL, 14);

        // Wow.exe 18414 reader sub_716563 reads old/new 22-bit counts, then
        // consumes the new-ID array before the old-ID array. Semantic leaf
        // sub_7C1033 removes the old spell and installs the new one.
        out.WriteBits(1, 22);
        out.WriteBits(1, 22);
        out.FlushBits();
        out << newSpellId << oldSpellId;
    }

    struct CastFailedArguments
    {
        bool hasArg10 = false;
        uint32 arg10 = 0;
        bool hasArg18 = false;
        uint32 arg18 = 0;
    };

    struct SpellStartPacket
    {
        ObjectGuid casterGuid;
        ObjectGuid casterUnitGuid;
        ObjectGuid targetGuid;
        ObjectGuid itemTargetGuid;
        bool hasSourceLocation = false;
        ObjectGuid sourceTransportGuid;
        float sourceX = 0.0f;
        float sourceY = 0.0f;
        float sourceZ = 0.0f;
        bool hasDestinationLocation = false;
        ObjectGuid destinationTransportGuid;
        float destinationX = 0.0f;
        float destinationY = 0.0f;
        float destinationZ = 0.0f;
        uint32 targetMask = 0;
        bool hasTargetString = false;
        std::string targetString;
        uint32 castTime = 0;
        uint32 castFlags = 0;
        uint8 castCount = 0;
        uint32 spellId = 0;
        bool hasPredictedPower = false;
        int32 predictedPower = 0;
        uint8 predictedPowerType = 0;
        bool hasCastSchoolImmunities = false;
        uint32 castSchoolImmunities = 0;
        bool hasCastImmunities = false;
        uint32 castImmunities = 0;
        bool hasVisualChain = false;
        uint32 visualChainFirst = 0;
        uint32 visualChainSecond = 0;
        bool hasAmmoInventoryType = false;
        uint8 ammoInventoryType = 0;
        bool hasAmmoDisplayId = false;
        uint32 ammoDisplayId = 0;
        bool hasPredictedHeal = false;
        uint32 predictedHeal = 0;
        bool hasPredictedType = false;
        uint8 predictedType = 0;
        bool hasElevation = false;
        float elevation = 0.0f;
        uint8 runeCooldownCount = 0;
        uint8 runeCooldowns[7] = {};
    };

    struct SpellGoMiss
    {
        ObjectGuid guid;
        uint8 reason = 0;
        uint8 reflectResult = 0;
    };

    struct SpellGoPacket
    {
        ObjectGuid casterGuid;
        ObjectGuid casterUnitGuid;
        ObjectGuid targetGuid;
        ObjectGuid itemTargetGuid;
        std::vector<ObjectGuid> hitGuids;
        std::vector<SpellGoMiss> misses;
        bool hasSourceLocation = false;
        ObjectGuid sourceTransportGuid;
        float sourceX = 0.0f;
        float sourceY = 0.0f;
        float sourceZ = 0.0f;
        bool hasDestinationLocation = false;
        ObjectGuid destinationTransportGuid;
        float destinationX = 0.0f;
        float destinationY = 0.0f;
        float destinationZ = 0.0f;
        bool hasDestinationTrailingByte = false;
        uint8 destinationTrailingByte = 0;
        uint32 targetMask = 0;
        bool hasTargetString = false;
        std::string targetString;
        bool hasDelay = false;
        uint32 delay = 0;
        uint32 timestamp = 0;
        uint32 castFlags = 0;
        uint8 castCount = 0;
        uint32 spellId = 0;
        bool hasPredictedPower = false;
        uint8 predictedPowerType = 0;
        int32 predictedPower = 0;
        bool hasRuneStateBefore = false;
        uint8 runeStateBefore = 0;
        bool hasRuneStateAfter = false;
        uint8 runeStateAfter = 0;
        uint8 runeCooldownCount = 0;
        uint8 runeCooldowns[7] = {};
        bool hasPredictedType = false;
        uint8 predictedType = 0;
        bool hasPredictedHeal = false;
        uint32 predictedHeal = 0;
        bool hasCastSchoolImmunities = false;
        uint32 castSchoolImmunities = 0;
        bool hasCastImmunities = false;
        uint32 castImmunities = 0;
        bool hasVisualChain = false;
        uint32 visualChainFirst = 0;
        uint32 visualChainSecond = 0;
        bool hasAmmoInventoryType = false;
        uint8 ammoInventoryType = 0;
        bool hasAmmoDisplayId = false;
        uint32 ammoDisplayId = 0;
        bool hasElevation = false;
        float elevation = 0.0f;
    };

    struct CastSpellRequest
    {
        uint8 castCount = 0;
        uint8 castFlags = 0;
        uint32 spellId = 0;
        uint32 glyphIndex = 0;
        uint32 targetMask = 0;
        ObjectGuid targetGuid;
        ObjectGuid itemTargetGuid;
        ObjectGuid sourceTransportGuid;
        ObjectGuid destinationTransportGuid;
        float sourceX = 0.0f;
        float sourceY = 0.0f;
        float sourceZ = 0.0f;
        float destinationX = 0.0f;
        float destinationY = 0.0f;
        float destinationZ = 0.0f;
        std::string targetString;
        float missileSpeed = 0.0f;
        float elevation = 0.0f;
    };

    struct UseItemRequest
    {
        uint8 slot = 0;
        uint8 bagIndex = 0;
        ObjectGuid itemGuid;
        CastSpellRequest cast;
    };

    struct CancelAuraRequest
    {
        uint32 spellId = 0;
        ObjectGuid identifier;
    };

    uint32 ToClientCastResult(SpellCastResult result);
    void BuildCastFailed(WorldPacket& out, uint32 spellId, SpellCastResult result,
        uint8 castCount, bool isPetCastResult, CastFailedArguments const& arguments);
    bool BuildSpellStart(WorldPacket& out, SpellStartPacket const& spell);
    bool BuildSpellGo(WorldPacket& out, SpellGoPacket const& spell);
    bool ReadCastSpellRequest(WorldPacket& in, CastSpellRequest& request);
    bool ReadUseItemRequest(WorldPacket& in, UseItemRequest& request);
    bool ReadCancelAuraRequest(WorldPacket& in, CancelAuraRequest& request);
}

inline ByteBuffer& operator<< (ByteBuffer& buf, SpellCastTargets const& targets)
{
    targets.write(buf);
    return buf;
}

inline ByteBuffer& operator>> (ByteBuffer& buf, SpellCastTargetsReader const& targets)
{
    targets.targets.read(buf, targets.caster);
    return buf;
}

enum SpellState
{
    SPELL_STATE_CREATED   = 0,                              // just created
    SPELL_STATE_STARTING  = 1,                              // doing initial check
    SPELL_STATE_PREPARING = 2,                              // cast time delay period, non channeled spell
    SPELL_STATE_CASTING   = 3,                              // channeled time period spell casting state
    SPELL_STATE_FINISHED  = 4,                              // cast finished to success or fail
    SPELL_STATE_DELAYED   = 5                               // spell casted but need time to hit target(s)
};

enum SpellTargets
{
    SPELL_TARGETS_HOSTILE,
    SPELL_TARGETS_NOT_FRIENDLY,
    SPELL_TARGETS_NOT_HOSTILE,
    SPELL_TARGETS_FRIENDLY,
    SPELL_TARGETS_AOE_DAMAGE,
    SPELL_TARGETS_ALL
};

typedef std::multimap<uint64, uint64> SpellTargetTimeMap;

class Spell
{
        friend struct MaNGOS::SpellNotifierPlayer;
        friend struct MaNGOS::SpellNotifierCreatureAndPlayer;
        friend void Unit::SetCurrentCastedSpell(Spell* pSpell);

    public:
        void EffectEmpty(SpellEffectEntry const* effect);
        void EffectNULL(SpellEffectEntry const* effect);
        void EffectUnused(SpellEffectEntry const* effect);
        void EffectDistract(SpellEffectEntry const* effect);
        void EffectPull(SpellEffectEntry const* effect);
        void EffectSchoolDMG(SpellEffectEntry const* effect);
        void EffectDamageFromMaxHealthPct(SpellEffectEntry const* effect);
        void EffectEnvironmentalDMG(SpellEffectEntry const* effect);
        void EffectInstaKill(SpellEffectEntry const* effect);
        void EffectDummy(SpellEffectEntry const* effect);
        void EffectTeleportUnits(SpellEffectEntry const* effect);
        void EffectApplyAura(SpellEffectEntry const* effect);
        void EffectSendEvent(SpellEffectEntry const* effect);
        void EffectPowerBurn(SpellEffectEntry const* effect);
        void EffectPowerDrain(SpellEffectEntry const* effect);
        void EffectHeal(SpellEffectEntry const* effect);
        void EffectBind(SpellEffectEntry const* effect);
        void EffectHealthLeech(SpellEffectEntry const* effect);
        void EffectQuestComplete(SpellEffectEntry const* effect);
        void EffectCreateItem(SpellEffectEntry const* effect);
        void EffectCreateItem2(SpellEffectEntry const* effect);
        void EffectCreateRandomItem(SpellEffectEntry const* effect);
        void EffectPersistentAA(SpellEffectEntry const* effect);
        void EffectEnergize(SpellEffectEntry const* effect);
        void EffectOpenLock(SpellEffectEntry const* effect);
        void EffectSummonChangeItem(SpellEffectEntry const* effect);
        void EffectProficiency(SpellEffectEntry const* effect);
        void EffectApplyAreaAura(SpellEffectEntry const* effect);
        void EffectSummonType(SpellEffectEntry const* effect);
        void EffectLearnSpell(SpellEffectEntry const* effect);
        void EffectDispel(SpellEffectEntry const* effect);
        void EffectDualWield(SpellEffectEntry const* effect);
        void EffectPickPocket(SpellEffectEntry const* effect);
        void EffectAddFarsight(SpellEffectEntry const* effect);
        void EffectHealMechanical(SpellEffectEntry const* effect);
        void EffectJump(SpellEffectEntry const* effect);
        void EffectTeleUnitsFaceCaster(SpellEffectEntry const* effect);
        void EffectLearnSkill(SpellEffectEntry const* effect);
        void EffectTradeSkill(SpellEffectEntry const* effect);
        void EffectEnchantItemPerm(SpellEffectEntry const* effect);
        void EffectEnchantItemTmp(SpellEffectEntry const* effect);
        void EffectTameCreature(SpellEffectEntry const* effect);
        void EffectSummonPet(SpellEffectEntry const* effect);
        void EffectLearnPetSpell(SpellEffectEntry const* effect);
        void EffectWeaponDmg(SpellEffectEntry const* effect);
        void EffectClearQuest(SpellEffectEntry const* effect);
        void EffectForceCast(SpellEffectEntry const* effect);
        void EffectTriggerSpell(SpellEffectEntry const* effect);
        void EffectTriggerMissileSpell(SpellEffectEntry const* effect);
        void EffectThreat(SpellEffectEntry const* effect);
        void EffectRestoreItemCharges(SpellEffectEntry const* effect);
        void EffectHealMaxHealth(SpellEffectEntry const* effect);
        void EffectInterruptCast(SpellEffectEntry const* effect);
        void EffectSummonObjectWild(SpellEffectEntry const* effect);
        void EffectScriptEffect(SpellEffectEntry const* effect);
        void EffectSanctuary(SpellEffectEntry const* effect);
        void EffectAddComboPoints(SpellEffectEntry const* effect);
        void EffectDuel(SpellEffectEntry const* effect);
        void EffectStuck(SpellEffectEntry const* effect);
        void EffectSummonPlayer(SpellEffectEntry const* effect);
        void EffectActivateObject(SpellEffectEntry const* effect);
        void EffectApplyGlyph(SpellEffectEntry const* effect);
        void EffectEnchantHeldItem(SpellEffectEntry const* effect);
        void EffectSummonObject(SpellEffectEntry const* effect);
        void EffectResurrect(SpellEffectEntry const* effect);
        void EffectParry(SpellEffectEntry const* effect);
        void EffectBlock(SpellEffectEntry const* effect);
        void EffectLeapForward(SpellEffectEntry const* effect);
        void EffectLeapBack(SpellEffectEntry const* effect);
        void EffectTransmitted(SpellEffectEntry const* effect);
        void EffectDisEnchant(SpellEffectEntry const* effect);
        void EffectInebriate(SpellEffectEntry const* effect);
        void EffectFeedPet(SpellEffectEntry const* effect);
        void EffectDismissPet(SpellEffectEntry const* effect);
        void EffectReputation(SpellEffectEntry const* effect);
        void EffectSelfResurrect(SpellEffectEntry const* effect);
        void EffectSkinning(SpellEffectEntry const* effect);
        void EffectCharge(SpellEffectEntry const* effect);
        void EffectCharge2(SpellEffectEntry const* effect);
        void EffectProspecting(SpellEffectEntry const* effect);
        void EffectRedirectThreat(SpellEffectEntry const* effect);
        void EffectMilling(SpellEffectEntry const* effect);
        void EffectRenamePet(SpellEffectEntry const* effect);
        void EffectSendTaxi(SpellEffectEntry const* effect);
        void EffectKnockBack(SpellEffectEntry const* effect);
        void EffectPlayerPull(SpellEffectEntry const* effect);
        void EffectDispelMechanic(SpellEffectEntry const* effect);
        void EffectSummonDeadPet(SpellEffectEntry const* effect);
        void EffectSummonAllTotems(SpellEffectEntry const* effect);
        void EffectBreakPlayerTargeting (SpellEffectEntry const* effect);
        void EffectDestroyAllTotems(SpellEffectEntry const* effect);
        void EffectDurabilityDamage(SpellEffectEntry const* effect);
        void EffectSkill(SpellEffectEntry const* effect);
        void EffectTaunt(SpellEffectEntry const* effect);
        void EffectDurabilityDamagePCT(SpellEffectEntry const* effect);
        void EffectModifyThreatPercent(SpellEffectEntry const* effect);
        void EffectResurrectNew(SpellEffectEntry const* effect);
        void EffectAddExtraAttacks(SpellEffectEntry const* effect);
        void EffectSpiritHeal(SpellEffectEntry const* effect);
        void EffectSkinPlayerCorpse(SpellEffectEntry const* effect);
        void EffectStealBeneficialBuff(SpellEffectEntry const* effect);
        void EffectUnlearnSpecialization(SpellEffectEntry const* effect);
        void EffectHealPct(SpellEffectEntry const* effect);
        void EffectEnergisePct(SpellEffectEntry const* effect);
        void EffectTriggerSpellWithValue(SpellEffectEntry const* effect);
        void EffectTriggerRitualOfSummoning(SpellEffectEntry const* effect);
        void EffectKillCreditPersonal(SpellEffectEntry const* effect);
        void EffectKillCreditGroup(SpellEffectEntry const* effect);
        void EffectQuestFail(SpellEffectEntry const* effect);
        void EffectQuestOffer(SpellEffectEntry const* effect);
        void EffectActivateRune(SpellEffectEntry const* effect);
        void EffectTeachTaxiNode(SpellEffectEntry const* effect);
        void EffectWMODamage(SpellEffectEntry const* effect);
        void EffectWMORepair(SpellEffectEntry const* effect);
        void EffectWMOChange(SpellEffectEntry const* effect);
        void EffectTitanGrip(SpellEffectEntry const* effect);
        void EffectEnchantItemPrismatic(SpellEffectEntry const* effect);
        void EffectPlaySound(SpellEffectEntry const* effect);
        void EffectPlayMusic(SpellEffectEntry const* effect);
        void EffectSpecCount(SpellEffectEntry const* effect);
        void EffectActivateSpec(SpellEffectEntry const* effect);
        void EffectRemoveTalent(SpellEffectEntry const* effect);
        void EffectCancelAura(SpellEffectEntry const* effect);
        void EffectKnockBackFromPosition(SpellEffectEntry const* effect);
        void EffectGravityPull(SpellEffectEntry const* effect);
        void EffectCreateTamedPet(SpellEffectEntry const* effect);

        Spell(Unit* caster, SpellEntry const* info, bool triggered, ObjectGuid originalCasterGUID = ObjectGuid(), SpellEntry const* triggeredBy = NULL);
        ~Spell();

        void SpellStart(SpellCastTargets const* targets, Aura* triggeredByAura = NULL);

        void cancel();

        void update(uint32 difftime);
        void cast(bool skipCheck = false);
        void finish(bool ok = true);
        void TakePower();
        void TakeRunePower(bool hit);
        void TakeAmmo();
        void TakeReagents();
        void TakeCastItem();

        SpellCastResult CheckCast(bool strict);
        SpellCastResult CheckPetCast(Unit* target);

        // handlers
        void handle_immediate();
        uint64 handle_delayed(uint64 t_offset);
        // handler helpers
        void _handle_immediate_phase();
        void _handle_finish_phase();

        SpellCastResult CheckItems();
        SpellCastResult CheckRange(bool strict);
        SpellCastResult CheckPower();
        SpellCastResult CheckRunePower();
        SpellCastResult CheckCasterAuras() const;

        int32 CalculateDamage(SpellEffectIndex i, Unit* target) { return m_caster->CalculateSpellDamage(target, m_spellInfo, i, &m_currentBasePoints[i]); }
        /// The cost of the spell that applies to the caster in its stance or form, or NULL if none does
        static SpellPowerEntry const* GetPowerCostEntry(SpellEntry const* spellInfo, Unit const* caster);
        static int32 CalculatePowerPct(Unit const* caster, uint32 powerType, float pct);
        static uint32 CalculatePowerCost(SpellEntry const* spellInfo, Unit* caster, Spell const* spell = NULL, Item* castItem = NULL);

        bool HaveTargetsForEffect(SpellEffectIndex effect) const;
        void Delayed();
        void DelayedChannel();
        uint32 getState() const { return m_spellState; }
        void setState(uint32 state) { m_spellState = state; }

        void DoCreateItem(SpellEffectEntry const* effect, uint32 itemtype);

        void WriteAmmoToPacket(WorldPacket* data);

        template<typename T> WorldObject* FindCorpseUsing();

        bool CheckTarget(Unit* target, SpellEffectIndex eff);
        bool CanAutoCast(Unit* target);

        static void  SendCastResult(Player* caster, SpellEntry const* spellInfo, uint8 cast_count, SpellCastResult result, bool isPetCastResult = false);
        void SendCastResult(SpellCastResult result);
        void SendSpellStart();
        void SendSpellGo();
        void SendSpellCooldown();
        void SendLogExecute();
        void SendInterrupted(uint8 result);
        void SendChannelUpdate(uint32 time);
        void SendChannelStart(uint32 duration);
        void SendResurrectRequest(Player* target);
        void SendPlaySpellVisual(uint32 SpellID);

        void HandleEffects(Unit* pUnitTarget, Item* pItemTarget, GameObject* pGOTarget, SpellEffectIndex i, float DamageMultiplier = 1.0);
        void HandleThreatSpells();
        // void HandleAddAura(Unit* Target);

        SpellEntry const* m_spellInfo;
        SpellEntry const* m_triggeredBySpellInfo;
        SpellInterruptsEntry const* m_spellInterrupts;
        int32 m_currentBasePoints[MAX_EFFECT_INDEX];        // cache SpellEntry::CalculateSimpleValue and use for set custom base points

        ObjectGuid m_CastItemGuid;
        Item* m_CastItem;
        uint8 m_cast_count;
        uint32 m_glyphIndex;                                // glyph slot, or talent for SPELL_EFFECT_REMOVE_TALENT
        SpellCastTargets m_targets;

        int32 GetCastTime() const { return m_casttime; }
        uint32 GetCastedTime() { return m_timer; }
        bool IsAutoRepeat() const { return m_autoRepeat; }
        void SetAutoRepeat(bool rep) { m_autoRepeat = rep; }
        void ReSetTimer() { m_timer = m_casttime > 0 ? m_casttime : 0; }
        bool IsNextMeleeSwingSpell() const
        {
            return m_spellInfo->HasAttribute(SPELL_ATTR_ON_NEXT_SWING_1) || m_spellInfo->HasAttribute(SPELL_ATTR_ON_NEXT_SWING_2);
        }
        bool IsRangedSpell() const
        {
            return  m_spellInfo->HasAttribute(SPELL_ATTR_RANGED);
        }
        bool IsChannelActive() const { return m_caster->GetUInt32Value(UNIT_CHANNEL_SPELL) != 0; }
        bool IsMeleeAttackResetSpell() const { return !m_IsTriggeredSpell && m_spellInterrupts && (m_spellInterrupts->InterruptFlags & SPELL_INTERRUPT_FLAG_AUTOATTACK);  }
        bool IsRangedAttackResetSpell() const { return !m_IsTriggeredSpell && IsRangedSpell() && m_spellInterrupts && (m_spellInterrupts->InterruptFlags & SPELL_INTERRUPT_FLAG_AUTOATTACK); }

        bool IsDeletable() const { return !m_referencedFromCurrentSpell && !m_executedCurrently; }
        void SetReferencedFromCurrent(bool yes) { m_referencedFromCurrentSpell = yes; }
        void SetExecutedCurrently(bool yes) { m_executedCurrently = yes; }
        uint64 GetDelayStart() const { return m_delayStart; }
        void SetDelayStart(uint64 m_time) { m_delayStart = m_time; }
        uint64 GetDelayMoment() const { return m_delayMoment; }

        bool IsNeedSendToClient() const;                    // use for hide spell cast for client in case when cast not have client side affect (animation or log entries)
        bool IsTriggeredSpellWithRedundentCastTime() const; // use for ignore some spell data for triggered spells like cast time, some triggered spells have redundent copy data from main spell for client use purpose

        CurrentSpellTypes GetCurrentContainer();

        // caster types:
        // formal spell caster, in game source of spell affects cast
        Unit* GetCaster() const { return m_caster; }
        // real source of cast affects, explicit caster, or DoT/HoT applier, or GO owner, or wild GO itself. Can be NULL
        WorldObject* GetAffectiveCasterObject() const;
        // limited version returning NULL in cases wild gameobject caster object, need for Aura (auras currently not support non-Unit caster)
        Unit* GetAffectiveCaster() const { return m_originalCasterGUID ? m_originalCaster : m_caster; }
        // m_originalCasterGUID can store GO guid, and in this case this is visual caster
        WorldObject* GetCastingObject() const;

        uint32 GetPowerCost() const { return m_powerCost; }
        uint32 GetUsedHolyPower() const { return m_usedHolyPower; }

        void UpdatePointers();                              // must be used at call Spell code after time delay (non triggered spell cast/update spell call/etc)

        bool CheckTargetCreatureType(Unit* target) const;

        void AddTriggeredSpell(SpellEntry const* spellInfo) { m_TriggerSpells.push_back(spellInfo); }
        void AddPrecastSpell(SpellEntry const* spellInfo) { m_preCastSpells.push_back(spellInfo); }
        void AddTriggeredSpell(uint32 spellId);
        void AddPrecastSpell(uint32 spellId);
        void CastPreCastSpells(Unit* target);
        void CastTriggerSpells();

        void CleanupTargetList();
        void ClearCastItem();

        static void SelectMountByAreaAndSkill(Unit* target, SpellEntry const* parentSpell, uint32 spellId75, uint32 spellId150, uint32 spellId225, uint32 spellId300, uint32 spellIdSpecial);

        typedef std::list<Unit*> UnitList;

        void SetSelfContainer(Spell** pCurrentContainer) { m_selfContainer = pCurrentContainer; }
        Spell** GetSelfContainer() { return m_selfContainer; }

    protected:
        bool HasGlobalCooldown();
        void TriggerGlobalCooldown();
        void CancelGlobalCooldown();

        void SendLoot(ObjectGuid guid, LootType loottype, LockType lockType);
        bool IgnoreItemRequirements() const;                // some item use spells have unexpected reagent data
        void UpdateOriginalCasterPointer();

        SpellCastResult PreCastCheck(Aura* triggeredByAura = NULL);
        void Prepare();

        Unit* m_caster;

        ObjectGuid m_originalCasterGUID;                    // real source of cast (aura caster/etc), used for spell targets selection
        // e.g. damage around area spell trigered by victim aura and da,age emeies of aura caster
        Unit* m_originalCaster;                             // cached pointer for m_originalCaster, updated at Spell::UpdatePointers()

        Spell** m_selfContainer;                            // pointer to our spell container (if applicable)

        // Spell data
        SpellSchoolMask m_spellSchoolMask;                  // Spell school (can be overwrite for some spells (wand shoot for example)
        WeaponAttackType m_attackType;                      // For weapon based attack
        uint32 m_powerType;                                 // Power that the cost is taken from (see Powers)
        uint32 m_powerCost;                                 // Calculated spell cost     initialized only in Spell::prepare
        uint32 m_usedHolyPower;
        int32 m_casttime;                                   // Calculated spell cast time initialized only in Spell::prepare
        int32 m_duration;
        bool m_canReflect;                                  // can reflect this spell?
        uint8 m_spellFlags;                                 // for spells whose target was changed in cast i.e. due to reflect
        bool m_autoRepeat;
        uint8 m_runesState;

        uint8 m_delayAtDamageCount;
        bool isDelayableNoMore()
        {
            if (m_delayAtDamageCount >= 2)
            {
                return true;
            }

            ++m_delayAtDamageCount;
            return false;
        }

        // Delayed spells system
        uint64 m_delayStart;                                // time of spell delay start, filled by event handler, zero = just started
        uint64 m_delayMoment;                               // moment of next delay call, used internally
        bool m_immediateHandled;                            // were immediate actions handled? (used by delayed spells only)

        // These vars are used in both delayed spell system and modified immediate spell system
        bool m_referencedFromCurrentSpell;                  // mark as references to prevent deleted and access by dead pointers
        bool m_executedCurrently;                           // mark as executed to prevent deleted and access by dead pointers
        bool m_needSpellLog;                                // need to send spell log?
        uint8 m_applyMultiplierMask;                        // by effect: damage multiplier needed?
        float m_damageMultipliers[MAX_EFFECT_INDEX];        // by effect: damage multiplier

        // Current targets, to be used in SpellEffects (MUST BE USED ONLY IN SPELL EFFECTS)
        Unit* unitTarget;
        Item* itemTarget;
        GameObject* gameObjTarget;
        SpellAuraHolder* m_spellAuraHolder;                 // spell aura holder for current target, created only if spell has aura applying effect
        int32 damage;

        // this is set in Spell Hit, but used in Apply Aura handler
        DiminishingLevels m_diminishLevel;
        DiminishingGroup m_diminishGroup;

        // -------------------------------------------
        GameObject* focusObject;

        // Damage and healing in effects need just calculate
        int32 m_damage;                                     // Damage   in effects count here
        int32 m_healing;                                    // Healing in effects count here
        int32 m_healthLeech;                                // Health leech in effects for all targets count here

        //******************************************
        // Spell trigger system
        //******************************************
        bool   m_canTrigger;                                // Can start trigger (m_IsTriggeredSpell can`t use for this)
        uint8  m_negativeEffectMask;                        // Use for avoid sent negative spell procs for additional positive effects only targets
        uint32 m_procAttacker;                              // Attacker trigger flags
        uint32 m_procVictim;                                // Victim   trigger flags
        void   prepareDataForTriggerSystem();

        //*****************************************
        // Spell target filling
        //*****************************************

        void FillTargetMap();
        void SetTargetMap(SpellEffectIndex effIndex, uint32 targetMode, UnitList& targetUnitMap);

        void FillAreaTargets(UnitList& targetUnitMap, float radius, SpellNotifyPushType pushType, SpellTargets spellTargets, WorldObject* originalCaster = NULL);
        void FillRaidOrPartyTargets(UnitList& targetUnitMap, Unit* member, Unit* center, float radius, bool raid, bool withPets, bool withcaster);
        void FillRaidOrPartyManaPriorityTargets(UnitList& targetUnitMap, Unit* member, Unit* center, float radius, uint32 count, bool raid, bool withPets, bool withcaster);
        void FillRaidOrPartyHealthPriorityTargets(UnitList& targetUnitMap, Unit* member, Unit* center, float radius, uint32 count, bool raid, bool withPets, bool withcaster);

        // Returns a target that was filled by SPELL_SCRIPT_TARGET (or selected victim) Can return NULL
        Unit* GetPrefilledUnitTargetOrUnitTarget(SpellEffectIndex effIndex) const;
        void GetSpellRangeAndRadius(SpellEffectEntry const* spellEffect, float& radius, uint32& EffectChainTarget, uint32& unMaxTargets) const;

        //*****************************************
        // Spell target subsystem
        //*****************************************
        // Targets store structures and data
        struct TargetInfo
        {
            ObjectGuid targetGUID;
            uint64 timeDelay;
            uint32 HitInfo;
            uint32 damage;
            SpellMissInfo missCondition: 8;
            SpellMissInfo reflectResult: 8;
            uint8  effectMask: 8;
            bool   processed: 1;
        };
        uint8 m_needAliveTargetMask;                        // Mask req. alive targets

        struct GOTargetInfo
        {
            ObjectGuid targetGUID;
            uint64 timeDelay;
            uint8  effectMask: 8;
            bool   processed: 1;
        };

        struct ItemTargetInfo
        {
            Item*  item;
            uint8 effectMask;
        };

        typedef std::list<TargetInfo>     TargetList;
        typedef std::list<GOTargetInfo>   GOTargetList;
        typedef std::list<ItemTargetInfo> ItemTargetList;

        TargetList     m_UniqueTargetInfo;
        GOTargetList   m_UniqueGOTargetInfo;
        ItemTargetList m_UniqueItemInfo;

        void AddUnitTarget(Unit* target, SpellEffectIndex effIndex);
        void AddUnitTarget(ObjectGuid unitGuid, SpellEffectIndex effIndex);
        void AddGOTarget(GameObject* target, SpellEffectIndex effIndex);
        void AddGOTarget(ObjectGuid goGuid, SpellEffectIndex effIndex);
        void AddItemTarget(Item* target, SpellEffectIndex effIndex);
        void DoAllEffectOnTarget(TargetInfo* target);
        void HandleDelayedSpellLaunch(TargetInfo* target);
        void InitializeDamageMultipliers();
        void ResetEffectDamageAndHeal();
        void DoSpellHitOnUnit(Unit* unit, uint32 effectMask);
        void DoAllEffectOnTarget(GOTargetInfo* target);
        void DoAllEffectOnTarget(ItemTargetInfo* target);
        bool IsAliveUnitPresentInTargetList();
        SpellCastResult CanOpenLock(SpellEffectIndex effIndex, uint32 lockid, SkillType& skillid, int32& reqSkillValue, int32& skillValue);
        // -------------------------------------------

        // List For Triggered Spells
        typedef std::list<SpellEntry const*> SpellInfoList;
        SpellInfoList m_TriggerSpells;                      // casted by caster to same targets settings in m_targets at success finish of current spell
        SpellInfoList m_preCastSpells;                      // casted by caster to each target at spell hit before spell effects apply

        uint32 m_spellState;
        uint32 m_timer;

        float m_castPositionX;
        float m_castPositionY;
        float m_castPositionZ;
        float m_castOrientation;
        bool m_IsTriggeredSpell;

        // if need this can be replaced by Aura copy
        // we can't store original aura link to prevent access to deleted auras
        // and in same time need aura data and after aura deleting.
        SpellEntry const* m_triggeredByAuraSpell;

    private:
        // NPC Summonings
        struct CreaturePosition
        {
            CreaturePosition() :
                x(0.0f), y(0.0f), z(0.0f),
                creature(NULL)
            {}

            float x, y, z;
            Creature* creature;
        };
        typedef std::vector<CreaturePosition> CreatureSummonPositions;

        // return true IFF further processing required
        bool DoSummonPet(SpellEffectEntry const* effect);
        bool DoSummonTotem(SpellEffectEntry const* effect, uint8 slot_dbc = 0);
        bool DoSummonWild(CreatureSummonPositions& list, SummonPropertiesEntry const* prop, SpellEffectEntry const* effect, uint32 level);
        bool DoSummonCritter(CreatureSummonPositions& list, SummonPropertiesEntry const* prop, SpellEffectEntry const* effect, uint32 level);
        bool DoSummonGuardian(CreatureSummonPositions& list, SummonPropertiesEntry const* prop, SpellEffectEntry const* effect, uint32 level);
        bool DoSummonPossessed(CreatureSummonPositions& list, SummonPropertiesEntry const* prop, SpellEffectEntry const* effect, uint32 level);
        bool DoSummonVehicle(CreatureSummonPositions& list, SummonPropertiesEntry const* prop, SpellEffectEntry const* effect, uint32 level);
};

enum ReplenishType
{
    REPLENISH_UNDEFINED = 0,
    REPLENISH_HEALTH    = 20,
    REPLENISH_MANA      = 21,
    REPLENISH_RAGE      = 22
};

namespace MaNGOS
{
    struct SpellNotifierPlayer              // Currently unused. When put to use this one requires handling for source-location (smilar to below)
    {
        Spell::UnitList& i_data;
        Spell& i_spell;
        const uint32& i_index;
        float i_radius;
        WorldObject* i_originalCaster;

        SpellNotifierPlayer(Spell& spell, Spell::UnitList& data, const uint32& i, float radius)
            : i_data(data), i_spell(spell), i_index(i), i_radius(radius)
        {
            i_originalCaster = i_spell.GetAffectiveCasterObject();
        }

        void Visit(PlayerMapType& m)
        {
            if (!i_originalCaster)
            {
                return;
            }

            for (PlayerMapType::iterator itr = m.begin(); itr != m.end(); ++itr)
            {
                Player* pPlayer = itr->getSource();
                if (!pPlayer->IsAlive() || pPlayer->IsTaxiFlying())
                {
                    continue;
                }

                if (i_originalCaster->IsFriendlyTo(pPlayer))
                {
                    continue;
                }

                if (pPlayer->IsWithinDist3d(i_spell.m_targets.m_destX, i_spell.m_targets.m_destY, i_spell.m_targets.m_destZ, i_radius))
                {
                    i_data.push_back(pPlayer);
                }
            }
        }
        template<class SKIP> void Visit(GridRefManager<SKIP>&) {}
    };

    struct SpellNotifierCreatureAndPlayer
    {
        Spell::UnitList* i_data;
        Spell& i_spell;
        SpellNotifyPushType i_push_type;
        float i_radius;
        SpellTargets i_TargetType;
        WorldObject* i_originalCaster;
        WorldObject* i_castingObject;
        bool i_playerControlled;
        float i_centerX;
        float i_centerY;
        float i_centerZ;

        float GetCenterX() const { return i_centerX; }
        float GetCenterY() const { return i_centerY; }

        SpellNotifierCreatureAndPlayer(Spell& spell, Spell::UnitList& data, float radius, SpellNotifyPushType type,
                                       SpellTargets TargetType = SPELL_TARGETS_NOT_FRIENDLY, WorldObject* originalCaster = NULL)
            : i_data(&data), i_spell(spell), i_push_type(type), i_radius(radius), i_TargetType(TargetType),
              i_originalCaster(originalCaster), i_castingObject(i_spell.GetCastingObject())
        {
            if (!i_originalCaster)
            {
                i_originalCaster = i_spell.GetAffectiveCasterObject();
            }
            i_playerControlled = i_originalCaster  ? i_originalCaster->IsControlledByPlayer() : false;

            switch (i_push_type)
            {
                case PUSH_IN_FRONT:
                case PUSH_IN_FRONT_90:
                case PUSH_IN_FRONT_30:
                case PUSH_IN_FRONT_15:
                case PUSH_IN_BACK:
                case PUSH_SELF_CENTER:
                    if (i_castingObject)
                    {
                        i_centerX = i_castingObject->GetPositionX();
                        i_centerY = i_castingObject->GetPositionY();
                    }
                    break;
                case PUSH_DEST_CENTER:
                    if (i_spell.m_targets.m_targetMask & TARGET_FLAG_SOURCE_LOCATION)
                    {
                        i_spell.m_targets.getSource(i_centerX, i_centerY, i_centerZ);
                    }
                    else
                    {
                        i_spell.m_targets.getDestination(i_centerX, i_centerY, i_centerZ);
                    }
                    break;
                case PUSH_TARGET_CENTER:
                    if (Unit* target = i_spell.m_targets.getUnitTarget())
                    {
                        i_centerX = target->GetPositionX();
                        i_centerY = target->GetPositionY();
                    }
                    break;
                default:
                    sLog.outError("SpellNotifierCreatureAndPlayer: unsupported PUSH_* case %u.", i_push_type);
            }
        }

        template<class T> inline void Visit(GridRefManager<T>&  m)
        {
            MANGOS_ASSERT(i_data);

            if (!i_originalCaster || !i_castingObject)
            {
                return;
            }

            for (typename GridRefManager<T>::iterator itr = m.begin(); itr != m.end(); ++itr)
            {
                // there are still more spells which can be casted on dead, but
                // they are no AOE and don't have such a nice SPELL_ATTR flag
                if ((i_TargetType != SPELL_TARGETS_ALL && !itr->getSource()->IsTargetableForAttack(i_spell.m_spellInfo->HasAttribute(SPELL_ATTR_EX3_CAST_ON_DEAD)))
                    // mostly phase check
                    || !itr->getSource()->IsInMap(i_originalCaster))
                    {
                        continue;
                    }

                switch (i_TargetType)
                {
                    case SPELL_TARGETS_HOSTILE:
                        if (!i_originalCaster->IsHostileTo(itr->getSource()))
                        {
                            continue;
                        }
                        break;
                    case SPELL_TARGETS_NOT_FRIENDLY:
                        if (i_originalCaster->IsFriendlyTo(itr->getSource()))
                        {
                            continue;
                        }
                        break;
                    case SPELL_TARGETS_NOT_HOSTILE:
                        if (i_originalCaster->IsHostileTo(itr->getSource()))
                        {
                            continue;
                        }
                        break;
                    case SPELL_TARGETS_FRIENDLY:
                        if (!i_originalCaster->IsFriendlyTo(itr->getSource()))
                        {
                            continue;
                        }
                        break;
                    case SPELL_TARGETS_AOE_DAMAGE:
                    {
                        if (itr->getSource()->GetTypeId() == TYPEID_UNIT && ((Creature*)itr->getSource())->IsTotem())
                        {
                            continue;
                        }

                        if (i_playerControlled)
                        {
                            if (i_originalCaster->IsFriendlyTo(itr->getSource()))
                            {
                                continue;
                            }
                        }
                        else
                        {
                            if (!i_originalCaster->IsHostileTo(itr->getSource()))
                            {
                                continue;
                            }
                        }
                    }
                    break;
                    case SPELL_TARGETS_ALL:
                        break;
                    default: continue;
                }

                // we don't need to check InMap here, it's already done some lines above
                switch (i_push_type)
                {
                    case PUSH_IN_FRONT:
                        if (i_castingObject->IsInFront((Unit*)(itr->getSource()), i_radius, 2 * M_PI_F / 3))
                        {
                            i_data->push_back(itr->getSource());
                        }
                        break;
                    case PUSH_IN_FRONT_90:
                        if (i_castingObject->IsInFront((Unit*)(itr->getSource()), i_radius, M_PI_F / 2))
                        {
                            i_data->push_back(itr->getSource());
                        }
                        break;
                    case PUSH_IN_FRONT_30:
                        if (i_castingObject->IsInFront((Unit*)(itr->getSource()), i_radius, M_PI_F / 6))
                        {
                            i_data->push_back(itr->getSource());
                        }
                        break;
                    case PUSH_IN_FRONT_15:
                        if (i_castingObject->IsInFront((Unit*)(itr->getSource()), i_radius, M_PI_F / 12))
                        {
                            i_data->push_back(itr->getSource());
                        }
                        break;
                    case PUSH_IN_BACK:
                        if (i_castingObject->IsInBack((Unit*)(itr->getSource()), i_radius, 2 * M_PI_F / 3))
                        {
                            i_data->push_back(itr->getSource());
                        }
                        break;
                    case PUSH_SELF_CENTER:
                        if (i_castingObject->IsWithinDist((Unit*)(itr->getSource()), i_radius))
                        {
                            i_data->push_back(itr->getSource());
                        }
                        break;
                    case PUSH_DEST_CENTER:
                        if (itr->getSource()->IsWithinDist3d(i_centerX, i_centerY, i_centerZ, i_radius))
                        {
                            i_data->push_back(itr->getSource());
                        }
                        break;
                    case PUSH_TARGET_CENTER:
                        if (i_spell.m_targets.getUnitTarget() && i_spell.m_targets.getUnitTarget()->IsWithinDist((Unit*)(itr->getSource()), i_radius))
                        {
                            i_data->push_back(itr->getSource());
                        }
                        break;
                }
            }
        }

#ifdef WIN32
        template<> inline void Visit(CorpseMapType&) {}
        template<> inline void Visit(GameObjectMapType&) {}
        template<> inline void Visit(DynamicObjectMapType&) {}
        template<> inline void Visit(CameraMapType&) {}
#endif
    };

#ifndef WIN32
    template<> inline void SpellNotifierCreatureAndPlayer::Visit(CorpseMapType&) {}
    template<> inline void SpellNotifierCreatureAndPlayer::Visit(GameObjectMapType&) {}
    template<> inline void SpellNotifierCreatureAndPlayer::Visit(DynamicObjectMapType&) {}
    template<> inline void SpellNotifierCreatureAndPlayer::Visit(CameraMapType&) {}
#endif
}

typedef void(Spell::*pEffect)(SpellEffectEntry const* spellEffect);

class WorldPacket;

namespace MopCombatLogPackets
{
    inline uint8 GuidByte(uint64 guid, uint8 index)
    {
        return uint8(guid >> (8 * index));
    }

    template <size_t N>
    inline void WriteGuidMask(WorldPacket& out, uint64 guid, uint8 const (&order)[N])
    {
        for (uint8 index : order)
            out.WriteBit(GuidByte(guid, index) != 0);
    }

    template <size_t N>
    inline void WriteGuidBytes(WorldPacket& out, uint64 guid, uint8 const (&order)[N])
    {
        for (uint8 index : order)
            out.WriteByteSeq(GuidByte(guid, index));
    }

    enum class ExecuteKind
    {
        ExtraAttacks,
        PowerChange,
        PetFeedItem,
        CreatedItem,
        Target
    };

    struct SpellExecuteLog
    {
        uint64 casterGuid;
        uint64 targetGuid;
        uint32 spellId;
        uint32 effectId;
        uint32 amount;
        uint32 powerType;
        uint32 itemEntry;
        float multiplier;
        ExecuteKind kind;
    };

    enum class PeriodicKind
    {
        Damage,
        Heal,
        Energize,
        ManaLeech
    };

    struct PeriodicAuraLog
    {
        uint64 targetGuid;
        uint64 casterGuid;
        uint32 spellId;
        uint32 auraType;
        uint32 amount;
        uint32 overAmount;
        uint32 schoolOrPowerType;
        uint32 absorb;
        uint32 resist;
        float multiplier;
        bool critical;
        PeriodicKind kind;
    };

    struct DispelRecord
    {
        uint32 auraSpellId;
        bool harmful;
    };

    struct DispelLog
    {
        uint64 casterGuid;
        uint64 targetGuid;
        uint32 castSpellId;
        DispelRecord const* records;
        size_t recordCount;
        bool isSteal;
        bool isBreak;
    };

    struct SpellInterruptLog
    {
        uint64 casterGuid;
        uint64 targetGuid;
        uint32 interruptSpellId;
        uint32 interruptedSpellId;
    };

    struct SpellInstakillLog
    {
        uint64 casterGuid;
        uint64 victimGuid;
        uint32 spellId;
    };

    struct SpellEnergizeLog
    {
        uint64 targetGuid;
        uint64 casterGuid;
        uint32 amount;
        uint32 spellId;
        uint32 powerType;
    };

    struct SpellHealLog
    {
        uint64 casterGuid;
        uint64 targetGuid;
        uint32 spellId;
        uint32 heal;
        uint32 overheal;
        uint32 absorb;
        bool critical;
    };

    struct SpellDamageShieldLog
    {
        uint64 casterGuid;
        uint64 targetGuid;
        uint32 spellId;
        uint32 damage;
        uint32 overkill;
        uint32 schoolMask;
        uint32 resist;
    };

    struct EnvironmentalDamageLog
    {
        uint64 victimGuid;
        uint32 damage;
        uint32 absorb;
        uint32 resist;
        uint8 damageType;
    };

    struct SpellNonMeleeDamageLog
    {
        uint64 attackerGuid;
        uint64 targetGuid;
        uint32 spellId;
        uint32 damage;
        uint32 overkill;
        uint32 schoolMask;
        uint32 absorb;
        uint32 resist;
        uint32 blocked;
        uint32 hitInfo;
    };

    struct SpellMissTarget
    {
        uint64 guid;
        uint8 missReason;
    };

    struct SpellMissLog
    {
        uint64 casterGuid;
        uint32 spellId;
        SpellMissTarget const* targets;
        size_t targetCount;
    };

    inline void BuildSpellInstakillLog(WorldPacket& out, SpellInstakillLog const& log)
    {
        // The 18414 reader interleaves both packed-GUID masks before consuming
        // their XOR bytes and the spell ID.
        uint8 const casterMaskA[] = { 6, 7, 3, 1, 2, 0, 4 };
        uint8 const victimMaskA[] = { 0, 2 };
        uint8 const victimMaskB[] = { 4, 7, 1, 6, 5 };

        out.WriteBit(GuidByte(log.casterGuid, casterMaskA[0]) != 0);
        out.WriteBit(GuidByte(log.victimGuid, victimMaskA[0]) != 0);
        out.WriteBit(GuidByte(log.casterGuid, casterMaskA[1]) != 0);
        out.WriteBit(GuidByte(log.victimGuid, victimMaskA[1]) != 0);
        for (size_t i = 2; i < sizeof(casterMaskA); ++i)
            out.WriteBit(GuidByte(log.casterGuid, casterMaskA[i]) != 0);
        WriteGuidMask(out, log.victimGuid, victimMaskB);
        out.WriteBit(GuidByte(log.casterGuid, 5) != 0);
        out.WriteBit(GuidByte(log.victimGuid, 3) != 0);
        out.FlushBits();

        out.WriteByteSeq(GuidByte(log.casterGuid, 0));
        out.WriteByteSeq(GuidByte(log.victimGuid, 1));
        out.WriteByteSeq(GuidByte(log.casterGuid, 3));
        out.WriteByteSeq(GuidByte(log.casterGuid, 4));
        out.WriteByteSeq(GuidByte(log.casterGuid, 5));
        out.WriteByteSeq(GuidByte(log.casterGuid, 7));
        out.WriteByteSeq(GuidByte(log.victimGuid, 0));
        out.WriteByteSeq(GuidByte(log.casterGuid, 6));
        out.WriteByteSeq(GuidByte(log.victimGuid, 2));
        out.WriteByteSeq(GuidByte(log.victimGuid, 4));
        out.WriteByteSeq(GuidByte(log.casterGuid, 1));
        out << uint32(log.spellId);
        uint8 const victimBytes[] = { 3, 7, 6, 5 };
        out.WriteByteSeq(GuidByte(log.victimGuid, victimBytes[0]));
        out.WriteByteSeq(GuidByte(log.casterGuid, 2));
        for (size_t i = 1; i < sizeof(victimBytes); ++i)
            out.WriteByteSeq(GuidByte(log.victimGuid, victimBytes[i]));
    }

    inline void BuildSpellEnergizeLog(WorldPacket& out, SpellEnergizeLog const& log)
    {
        // The optional bit controls a client cast-log extension that the
        // server's energize event does not populate.
        uint8 const mask[][2] = {
            { 7, 0 }, { 3, 0 }, { 1, 1 }, { 4, 0 }, { 2, 0 }, { 3, 1 }, { 5, 0 },
            { 7, 1 }, { 0, 1 }, { 2, 1 }, { 4, 1 }, { 6, 1 }, { 6, 0 }, { 1, 0 },
            { 0, 0 }, { 5, 1 }
        };
        for (size_t i = 0; i < 7; ++i)
            out.WriteBit(GuidByte(mask[i][1] ? log.casterGuid : log.targetGuid, mask[i][0]) != 0);
        out.WriteBit(false);
        for (size_t i = 7; i < 16; ++i)
            out.WriteBit(GuidByte(mask[i][1] ? log.casterGuid : log.targetGuid, mask[i][0]) != 0);
        out.FlushBits();

        uint8 const bytesA[][2] = {
            { 0, 0 }, { 5, 1 }, { 6, 0 }, { 6, 1 }, { 2, 0 }, { 0, 1 }, { 1, 0 }
        };
        for (auto const& byte : bytesA)
            out.WriteByteSeq(GuidByte(byte[1] ? log.casterGuid : log.targetGuid, byte[0]));
        out << uint32(log.amount);
        uint8 const bytesB[][2] = {
            { 4, 0 }, { 1, 1 }, { 7, 1 }, { 5, 0 }, { 2, 1 }, { 3, 1 },
            { 7, 0 }, { 4, 1 }, { 3, 0 }
        };
        for (auto const& byte : bytesB)
            out.WriteByteSeq(GuidByte(byte[1] ? log.casterGuid : log.targetGuid, byte[0]));
        out << uint32(log.spellId);
        out << uint32(log.powerType);
    }

    inline void BuildSpellHealLog(WorldPacket& out, SpellHealLog const& log)
    {
        // The reader consumes the four fixed scalars before its packed-GUID
        // bit section. The three false bits omit unsupported cast-log/floats.
        out << uint32(log.spellId);
        out << uint32(log.absorb);
        out << uint32(log.heal);
        out << uint32(log.overheal);

        uint8 const mask[][2] = {
            { 0, 1 }, { 2, 0 }, { 6, 0 }, { 2, 1 }, { 3, 0 }, { 0, 0 }, { 5, 0 },
            { 3, 1 }, { 7, 1 }, { 5, 1 }, { 7, 0 }, { 4, 1 }, { 4, 0 }, { 1, 0 },
            { 1, 1 }, { 6, 1 }
        };
        for (size_t i = 0; i < 4; ++i)
            out.WriteBit(GuidByte(mask[i][1] ? log.targetGuid : log.casterGuid, mask[i][0]) != 0);
        out.WriteBit(log.critical);
        for (size_t i = 4; i < 8; ++i)
            out.WriteBit(GuidByte(mask[i][1] ? log.targetGuid : log.casterGuid, mask[i][0]) != 0);
        out.WriteBit(false);
        for (size_t i = 8; i < 12; ++i)
            out.WriteBit(GuidByte(mask[i][1] ? log.targetGuid : log.casterGuid, mask[i][0]) != 0);
        out.WriteBit(false);
        out.WriteBit(false);
        for (size_t i = 12; i < 16; ++i)
            out.WriteBit(GuidByte(mask[i][1] ? log.targetGuid : log.casterGuid, mask[i][0]) != 0);
        out.FlushBits();

        uint8 const bytes[][2] = {
            { 2, 0 }, { 6, 1 }, { 5, 0 }, { 3, 0 }, { 7, 1 }, { 7, 0 },
            { 6, 0 }, { 1, 0 }, { 2, 1 }, { 4, 1 }, { 3, 1 }, { 0, 1 },
            { 5, 1 }, { 0, 0 }, { 1, 1 }, { 4, 0 }
        };
        for (auto const& byte : bytes)
            out.WriteByteSeq(GuidByte(byte[1] ? log.targetGuid : log.casterGuid, byte[0]));
    }

    /**
     * Inverse of the complete 18414 reader at Wow.exe sub_C76E44, reached from
     * the combat-log dispatcher sub_C6763F. SMSG_ENVIRONMENTALDAMAGELOG (0x0DF1)
     * compacts to dispatcher index 249 -> sub_C78534 -> this reader. See
     * BuildSpellNonMeleeDamageLog below for how that compaction works.
     *
     * One GUID only, held at reader object offsets 64..71, giving eight packed
     * presence bits. They are NOT contiguous: the reader takes six of them, then
     * a has-power-data flag, then the remaining two. That flag guards a
     * variable-length block the server does not populate, so it is written
     * false, which is what every observed packet carries.
     *
     * Byte-reconciled against real captured traffic: capture-000006 seq 76048,
     * 20 bytes, five GUID bytes present. Predicted size is
     * 2 mask + 4 absorb + <present GUID bytes> + 1 type + 4 resist + 4 damage,
     * so 15 + 5 = 20. That sample decodes to absorb 0, type 2 (fall damage),
     * resist 0, damage 108396 -- absorb and resist zero being exactly right for
     * a fall.
     */
    inline void BuildEnvironmentalDamageLog(WorldPacket& out, EnvironmentalDamageLog const& log)
    {
        uint8 const maskA[] = { 5, 7, 1, 4, 2, 0 };
        uint8 const maskB[] = { 6, 3 };
        WriteGuidMask(out, log.victimGuid, maskA);
        out.WriteBit(false);                            // has power data
        WriteGuidMask(out, log.victimGuid, maskB);
        out.FlushBits();

        uint8 const bytesA[] = { 0, 7 };
        uint8 const bytesB[] = { 6, 3, 5 };
        uint8 const bytesC[] = { 1, 2, 4 };

        out << uint32(log.absorb);
        WriteGuidBytes(out, log.victimGuid, bytesA);
        out << uint8(log.damageType);
        WriteGuidBytes(out, log.victimGuid, bytesB);
        out << uint32(log.resist);
        WriteGuidBytes(out, log.victimGuid, bytesC);
        out << uint32(log.damage);
    }

    /**
     * Inverse of the complete 18414 reader at Wow.exe sub_C75861, reached from
     * the combat-log dispatcher sub_C6763F. That dispatcher does not switch on
     * the raw opcode -- it compacts the 16-bit value into a dense index first --
     * which is why no literal 0x1450 appears anywhere in the client image.
     * SMSG_SPELLNONMELEEDAMAGELOG compacts to index 320.
     *
     * The reader holds the attacker GUID bytes at object offsets 80..87 and the
     * target GUID bytes at 144..151, so those two runs give the sixteen packed
     * presence bits below. The four remaining bits are, in reader order: an
     * unknown flag, a second unknown flag, a has-power-data flag guarding a
     * variable-length block, and a has-floats flag guarding ten optional floats.
     * The server populates none of the three optional blocks, so all four are
     * written false, which is also what every observed packet carries.
     *
     * Byte-reconciled against real captured traffic at both extremes of the
     * observed size range: 38 bytes (the corpus minimum, capture-000075
     * seq 1746844) and 48 bytes (the maximum, capture-000625 seq 35331). The
     * whole 38-48 spread across 5,272,845 corpus packets is explained by
     * GUID-byte presence alone.
     */
    inline void BuildSpellNonMeleeDamageLog(WorldPacket& out, SpellNonMeleeDamageLog const& log)
    {
        // { guid byte index, 1 = target / 0 = attacker }, in reader bit order.
        uint8 const mask[][2] = {
            { 2, 1 }, { 7, 0 }, { 6, 0 }, { 1, 0 }, { 5, 0 },
            { 0, 0 }, { 0, 1 }, { 7, 1 }, { 3, 0 }, { 6, 1 },
            { 1, 1 },
            { 5, 1 }, { 2, 0 }, { 4, 0 }, { 3, 1 }, { 4, 1 }
        };
        auto guidOf = [&log](uint8 isTarget) -> uint64
        {
            return isTarget ? log.targetGuid : log.attackerGuid;
        };

        for (size_t i = 0; i < 5; ++i)
        {
            out.WriteBit(GuidByte(guidOf(mask[i][1]), mask[i][0]) != 0);
        }
        out.WriteBit(false);
        for (size_t i = 5; i < 10; ++i)
        {
            out.WriteBit(GuidByte(guidOf(mask[i][1]), mask[i][0]) != 0);
        }
        out.WriteBit(false);
        out.WriteBit(false);                                // has power data
        out.WriteBit(GuidByte(guidOf(mask[10][1]), mask[10][0]) != 0);
        out.WriteBit(false);                                // has floats
        for (size_t i = 11; i < 16; ++i)
        {
            out.WriteBit(GuidByte(guidOf(mask[i][1]), mask[i][0]) != 0);
        }
        out.FlushBits();

        uint8 const bytesA[][2] = { { 1, 0 } };
        uint8 const bytesB[][2] = { { 3, 1 }, { 0, 0 }, { 6, 1 }, { 4, 1 }, { 7, 0 } };
        uint8 const bytesC[][2] = {
            { 5, 0 }, { 5, 1 }, { 3, 0 }, { 2, 0 },
            { 2, 1 }, { 6, 0 }, { 0, 1 }, { 4, 0 }
        };
        uint8 const bytesD[][2] = { { 7, 1 } };
        uint8 const bytesE[][2] = { { 1, 1 } };
        auto writeBytes = [&out, &guidOf](uint8 const (*table)[2], size_t count)
        {
            for (size_t i = 0; i < count; ++i)
            {
                out.WriteByteSeq(GuidByte(guidOf(table[i][1]), table[i][0]));
            }
        };

        out << uint32(log.blocked);
        writeBytes(bytesA, 1);
        out << uint32(log.overkill);
        writeBytes(bytesB, 5);
        out << uint32(log.resist);
        out << uint32(log.absorb);
        writeBytes(bytesC, 8);
        out << uint32(log.damage);
        out << uint8(log.schoolMask);
        writeBytes(bytesD, 1);
        out << uint32(log.hitInfo);
        writeBytes(bytesE, 1);
        out << uint32(log.spellId);
    }

    inline void BuildSpellDamageShieldLog(WorldPacket& out, SpellDamageShieldLog const& log)
    {
        // The false bit omits the optional client cast-log extension. All
        // damage-shield scalars below are mandatory in the 18414 reader.
        uint8 const mask[][2] = {
            { 1, 1 }, { 2, 0 }, { 6, 0 }, { 3, 1 }, { 4, 0 }, { 2, 1 },
            { 5, 1 }, { 6, 1 }, { 3, 0 }, { 0, 1 }, { 5, 0 }, { 1, 0 },
            { 0, 0 }, { 7, 1 }, { 4, 1 }, { 7, 0 }
        };
        for (size_t i = 0; i < 2; ++i)
            out.WriteBit(GuidByte(mask[i][1] ? log.targetGuid : log.casterGuid, mask[i][0]) != 0);
        out.WriteBit(false);
        for (size_t i = 2; i < 16; ++i)
            out.WriteBit(GuidByte(mask[i][1] ? log.targetGuid : log.casterGuid, mask[i][0]) != 0);
        out.FlushBits();

        out.WriteByteSeq(GuidByte(log.targetGuid, 2));
        out.WriteByteSeq(GuidByte(log.casterGuid, 6));
        out.WriteByteSeq(GuidByte(log.targetGuid, 6));
        out.WriteByteSeq(GuidByte(log.targetGuid, 4));
        out.WriteByteSeq(GuidByte(log.casterGuid, 3));
        out.WriteByteSeq(GuidByte(log.targetGuid, 7));
        out << uint32(log.resist);
        out.WriteByteSeq(GuidByte(log.casterGuid, 4));
        out.WriteByteSeq(GuidByte(log.targetGuid, 1));
        out << uint32(log.damage);
        out.WriteByteSeq(GuidByte(log.casterGuid, 7));
        out << uint32(log.spellId);
        out << uint32(log.overkill);
        out.WriteByteSeq(GuidByte(log.targetGuid, 5));
        out.WriteByteSeq(GuidByte(log.casterGuid, 5));
        out.WriteByteSeq(GuidByte(log.targetGuid, 0));
        out.WriteByteSeq(GuidByte(log.casterGuid, 1));
        out.WriteByteSeq(GuidByte(log.casterGuid, 0));
        out.WriteByteSeq(GuidByte(log.casterGuid, 2));
        out << uint32(log.schoolMask);
        out.WriteByteSeq(GuidByte(log.targetGuid, 3));
    }

    inline bool BuildSpellMissLog(WorldPacket& out, SpellMissLog const& log)
    {
        if (log.targetCount >= (size_t(1) << 23) || (log.targetCount && !log.targets))
            return false;

        uint8 const casterMask[] = { 5, 1, 4, 0, 7, 3, 2, 6 };
        uint8 const targetMask[] = { 0, 1, 6, 2, 5, 3, 4, 7 };
        WriteGuidMask(out, log.casterGuid, casterMask);
        out.WriteBits(uint32(log.targetCount), 23);
        for (size_t i = 0; i < log.targetCount; ++i)
        {
            WriteGuidMask(out, log.targets[i].guid, targetMask);
            // The client can carry two optional target-position floats; this
            // server event identifies targets by GUID only.
            out.WriteBit(false);
        }
        out.FlushBits();

        uint8 const targetBytes[] = { 7, 5, 0, 6, 3, 2, 1, 4 };
        for (size_t i = 0; i < log.targetCount; ++i)
        {
            out << uint8(log.targets[i].missReason);
            WriteGuidBytes(out, log.targets[i].guid, targetBytes);
        }
        uint8 const casterBytesA[] = { 6, 4, 2, 0, 1 };
        uint8 const casterBytesB[] = { 3, 7, 5 };
        WriteGuidBytes(out, log.casterGuid, casterBytesA);
        out << uint32(log.spellId);
        WriteGuidBytes(out, log.casterGuid, casterBytesB);
        return true;
    }

    inline bool BuildSpellExecuteLog(WorldPacket& out, SpellExecuteLog const& log)
    {
        bool const extraAttacks = log.kind == ExecuteKind::ExtraAttacks;
        bool const powerChange = log.kind == ExecuteKind::PowerChange;
        bool const petFeedItem = log.kind == ExecuteKind::PetFeedItem;
        bool const createdItem = log.kind == ExecuteKind::CreatedItem;
        bool const target = log.kind == ExecuteKind::Target;
        if (!extraAttacks && !powerChange && !petFeedItem && !createdItem && !target)
            return false;

        uint8 const casterMaskPre[] = { 0, 6, 5, 7, 2 };
        uint8 const extraMask[] = { 5, 4, 2, 3, 1, 0, 6, 7 };
        uint8 const powerMask[] = { 0, 3, 1, 5, 6, 4, 7, 2 };
        uint8 const targetMask[] = { 6, 5, 1, 0, 3, 4, 7, 2 };
        uint8 const targetBytes[] = { 7, 5, 1, 2, 6, 4, 0, 3 };
        uint8 const powerBytesA[] = { 3, 7, 5, 2, 0 };
        uint8 const powerBytesB[] = { 4, 1, 6 };
        uint8 const extraBytesA[] = { 0, 6, 4, 7, 2, 5, 3 };
        uint8 const casterBytes[] = { 5, 7, 1, 6, 2, 0, 4, 3 };

        WriteGuidMask(out, log.casterGuid, casterMaskPre);
        out.WriteBits(1, 19);
        out.WriteBit(GuidByte(log.casterGuid, 4) != 0);
        out.WriteBits(extraAttacks ? 1 : 0, 21);
        if (extraAttacks)
            WriteGuidMask(out, log.targetGuid, extraMask);
        out.WriteBits(powerChange ? 1 : 0, 20);
        if (powerChange)
            WriteGuidMask(out, log.targetGuid, powerMask);
        out.WriteBits(0, 21);
        out.WriteBits(petFeedItem ? 1 : 0, 22);
        out.WriteBits(createdItem ? 1 : 0, 22);
        out.WriteBits(target ? 1 : 0, 24);
        if (target)
            WriteGuidMask(out, log.targetGuid, targetMask);
        out.WriteBit(GuidByte(log.casterGuid, 1) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 3) != 0);
        out.WriteBit(false);
        out.FlushBits();

        if (target)
            WriteGuidBytes(out, log.targetGuid, targetBytes);
        if (powerChange)
        {
            WriteGuidBytes(out, log.targetGuid, powerBytesA);
            out << uint32(log.powerType);
            out << uint32(log.amount);
            out.WriteByteSeq(GuidByte(log.targetGuid, powerBytesB[0]));
            out.WriteByteSeq(GuidByte(log.targetGuid, powerBytesB[1]));
            out << float(log.multiplier);
            out.WriteByteSeq(GuidByte(log.targetGuid, powerBytesB[2]));
        }
        if (extraAttacks)
        {
            WriteGuidBytes(out, log.targetGuid, extraBytesA);
            out << uint32(log.amount);
            out.WriteByteSeq(GuidByte(log.targetGuid, 1));
        }
        if (petFeedItem)
            out << uint32(log.itemEntry);
        out << uint32(log.effectId);
        if (createdItem)
            out << uint32(log.itemEntry);
        out << uint32(log.spellId);
        WriteGuidBytes(out, log.casterGuid, casterBytes);
        return true;
    }

    inline void BuildPeriodicAuraLog(WorldPacket& out, PeriodicAuraLog const& log)
    {
        bool const damage = log.kind == PeriodicKind::Damage;
        bool const heal = log.kind == PeriodicKind::Heal;
        bool const energize = log.kind == PeriodicKind::Energize;
        bool const manaLeech = log.kind == PeriodicKind::ManaLeech;
        bool const has8 = damage || heal;
        bool const has12 = damage || energize || manaLeech;
        bool const has16 = damage || heal || manaLeech;
        bool const has20 = damage;

        out.WriteBit(GuidByte(log.targetGuid, 7) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 0) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 7) != 0);
        out.WriteBit(GuidByte(log.targetGuid, 1) != 0);
        out.WriteBits(1, 21);
        out.WriteBit(GuidByte(log.targetGuid, 0) != 0);
        out.WriteBit(!has8);
        out.WriteBit(!has16);
        out.WriteBit(log.critical);
        out.WriteBit(!has20);
        out.WriteBit(!has12);
        out.WriteBit(GuidByte(log.targetGuid, 5) != 0);
        out.WriteBit(GuidByte(log.targetGuid, 3) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 1) != 0);
        out.WriteBit(GuidByte(log.targetGuid, 2) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 6) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 3) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 4) != 0);
        out.WriteBit(false);
        out.WriteBit(GuidByte(log.casterGuid, 2) != 0);
        out.WriteBit(GuidByte(log.targetGuid, 6) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 5) != 0);
        out.WriteBit(GuidByte(log.targetGuid, 4) != 0);
        out.FlushBits();

        if (has8)
            out << uint32(log.overAmount);
        out << uint32(log.amount);
        out << uint32(log.auraType);
        if (has20)
            out << uint32(log.resist);
        if (has16)
        {
            if (manaLeech)
                out << float(log.multiplier);
            else
                out << uint32(log.absorb);
        }
        if (has12)
            out << uint32(log.schoolOrPowerType);

        uint8 const bytesCasterA[] = { 5, 3 };
        uint8 const bytesTargetA[] = { 4 };
        uint8 const bytesTargetB[] = { 6 };
        uint8 const bytesCasterB[] = { 7, 1 };
        uint8 const bytesTargetC[] = { 5 };
        uint8 const bytesCasterC[] = { 0 };
        uint8 const bytesTargetD[] = { 1, 7 };
        uint8 const bytesCasterD[] = { 4 };
        uint8 const bytesTargetE[] = { 3 };
        uint8 const bytesCasterE[] = { 2 };
        uint8 const bytesTargetF[] = { 0, 2 };
        uint8 const bytesCasterF[] = { 6 };

        WriteGuidBytes(out, log.casterGuid, bytesCasterA);
        WriteGuidBytes(out, log.targetGuid, bytesTargetA);
        out << uint32(log.spellId);
        WriteGuidBytes(out, log.targetGuid, bytesTargetB);
        WriteGuidBytes(out, log.casterGuid, bytesCasterB);
        WriteGuidBytes(out, log.targetGuid, bytesTargetC);
        WriteGuidBytes(out, log.casterGuid, bytesCasterC);
        WriteGuidBytes(out, log.targetGuid, bytesTargetD);
        WriteGuidBytes(out, log.casterGuid, bytesCasterD);
        WriteGuidBytes(out, log.targetGuid, bytesTargetE);
        WriteGuidBytes(out, log.casterGuid, bytesCasterE);
        WriteGuidBytes(out, log.targetGuid, bytesTargetF);
        WriteGuidBytes(out, log.casterGuid, bytesCasterF);
    }

    inline bool BuildDispelLog(WorldPacket& out, DispelLog const& log)
    {
        if (log.recordCount >= (size_t(1) << 22) || (log.recordCount && !log.records))
            return false;

        out.WriteBit(GuidByte(log.targetGuid, 2) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 4) != 0);
        out.WriteBit(GuidByte(log.targetGuid, 6) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 5) != 0);
        out.WriteBit(log.isBreak);
        out.WriteBit(log.isSteal);
        out.WriteBit(GuidByte(log.targetGuid, 5) != 0);
        out.WriteBit(GuidByte(log.targetGuid, 7) != 0);
        out.WriteBit(GuidByte(log.targetGuid, 4) != 0);
        out.WriteBit(GuidByte(log.targetGuid, 0) != 0);
        out.WriteBit(GuidByte(log.targetGuid, 1) != 0);
        out.WriteBits(uint32(log.recordCount), 22);
        out.WriteBit(GuidByte(log.casterGuid, 0) != 0);
        for (size_t i = 0; i < log.recordCount; ++i)
        {
            out.WriteBit(false); // no optional uint32 at decoded record +16
            out.WriteBit(false); // no optional uint32 at decoded record +8
            out.WriteBit(log.records[i].harmful);
        }
        out.WriteBit(GuidByte(log.casterGuid, 3) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 2) != 0);
        out.WriteBit(GuidByte(log.targetGuid, 3) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 1) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 7) != 0);
        out.WriteBit(GuidByte(log.casterGuid, 6) != 0);
        out.FlushBits();

        for (size_t i = 0; i < log.recordCount; ++i)
            out << uint32(log.records[i].auraSpellId);

        uint8 const casterBytesA[] = { 4 };
        uint8 const targetBytesA[] = { 3 };
        uint8 const casterBytesB[] = { 6, 0 };
        uint8 const targetBytesB[] = { 5, 1 };
        uint8 const casterBytesC[] = { 3, 2, 1, 5 };
        uint8 const targetBytesC[] = { 0 };
        uint8 const targetBytesD[] = { 7, 6, 2 };
        uint8 const casterBytesD[] = { 7 };
        uint8 const targetBytesE[] = { 4 };

        WriteGuidBytes(out, log.casterGuid, casterBytesA);
        WriteGuidBytes(out, log.targetGuid, targetBytesA);
        WriteGuidBytes(out, log.casterGuid, casterBytesB);
        WriteGuidBytes(out, log.targetGuid, targetBytesB);
        WriteGuidBytes(out, log.casterGuid, casterBytesC);
        WriteGuidBytes(out, log.targetGuid, targetBytesC);
        out << uint32(log.castSpellId);
        WriteGuidBytes(out, log.targetGuid, targetBytesD);
        WriteGuidBytes(out, log.casterGuid, casterBytesD);
        WriteGuidBytes(out, log.targetGuid, targetBytesE);
        return true;
    }

    /** Inverse of the complete 18414 reader at Wow.exe sub_C687A9. */
    inline void BuildSpellInterruptLog(WorldPacket& out, SpellInterruptLog const& log)
    {
        uint8 const targetMaskA[] = { 7, 2, 4, 6 };
        uint8 const casterMaskA[] = { 0, 2, 5, 1, 4 };
        uint8 const targetMaskB[] = { 0, 3 };
        uint8 const casterMaskB[] = { 7, 6 };
        uint8 const targetMaskC[] = { 1 };
        uint8 const casterMaskC[] = { 3 };
        uint8 const targetMaskD[] = { 5 };

        WriteGuidMask(out, log.targetGuid, targetMaskA);
        WriteGuidMask(out, log.casterGuid, casterMaskA);
        WriteGuidMask(out, log.targetGuid, targetMaskB);
        WriteGuidMask(out, log.casterGuid, casterMaskB);
        WriteGuidMask(out, log.targetGuid, targetMaskC);
        WriteGuidMask(out, log.casterGuid, casterMaskC);
        WriteGuidMask(out, log.targetGuid, targetMaskD);
        out.FlushBits();

        out.WriteByteSeq(GuidByte(log.targetGuid, 0));
        out.WriteByteSeq(GuidByte(log.casterGuid, 2));
        out << uint32(log.interruptSpellId);
        out.WriteByteSeq(GuidByte(log.casterGuid, 1));
        out.WriteByteSeq(GuidByte(log.targetGuid, 2));
        out.WriteByteSeq(GuidByte(log.casterGuid, 3));
        out << uint32(log.interruptedSpellId);
        out.WriteByteSeq(GuidByte(log.targetGuid, 4));
        out.WriteByteSeq(GuidByte(log.casterGuid, 4));
        out.WriteByteSeq(GuidByte(log.targetGuid, 3));
        out.WriteByteSeq(GuidByte(log.targetGuid, 1));
        out.WriteByteSeq(GuidByte(log.casterGuid, 5));
        out.WriteByteSeq(GuidByte(log.casterGuid, 6));
        out.WriteByteSeq(GuidByte(log.casterGuid, 7));
        out.WriteByteSeq(GuidByte(log.targetGuid, 5));
        out.WriteByteSeq(GuidByte(log.targetGuid, 6));
        out.WriteByteSeq(GuidByte(log.casterGuid, 0));
        out.WriteByteSeq(GuidByte(log.targetGuid, 7));
    }
}

class SpellEvent : public BasicEvent
{
    public:
        SpellEvent(Spell* spell);
        virtual ~SpellEvent();

        bool Execute(uint64 e_time, uint32 p_time) override;
        void Abort(uint64 e_time) override;
        bool IsDeletable() const override;
    protected:
        Spell* m_Spell;
};
#endif
