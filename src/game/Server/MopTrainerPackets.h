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

#ifndef MANGOS_H_MOPTRAINERPACKETS
#define MANGOS_H_MOPTRAINERPACKETS

#include "ObjectGuid.h"
#include "Opcodes.h"
#include "WorldPacket.h"

#include <array>
#include <string>
#include <vector>

/**
 * The trainer window of client 5.4.8 (18414).
 *
 * The layouts are those of the client itself (Wow.exe): it reads the list in
 * sub_72F40F and writes the two requests in sub_688E13 and sub_689D2E.
 */
namespace MopTrainerPackets
{
    /// One line of the trainer window.
    struct ListEntry
    {
        uint32 spell = 0;
        uint32 cost = 0;
        uint8 requiredLevel = 0;
        std::array<uint32, 3> requiredSpells = {};
        uint32 requiredSkill = 0;
        uint32 requiredSkillValue = 0;
        uint8 state = 0;                                    // 0 already known, 1 available, 2 unavailable
    };

    struct BuyRequest
    {
        ObjectGuid trainer;
        uint32 spell = 0;
        uint32 trainerId = 0;                               // as sent in the list
    };

    /// CMSG_TRAINER_LIST
    inline ObjectGuid ReadListRequest(WorldPacket& in)
    {
        ObjectGuid guid;
        in.ReadGuidMask<0, 2, 7, 6, 1, 4, 5, 3>(guid);
        in.ReadGuidBytes<3, 6, 7, 5, 1, 0, 2, 4>(guid);
        return guid;
    }

    /// CMSG_TRAINER_BUY_SPELL
    inline BuyRequest ReadBuyRequest(WorldPacket& in)
    {
        BuyRequest request;
        in >> request.spell;
        in >> request.trainerId;
        in.ReadGuidMask<1, 4, 0, 6, 3, 2, 5, 7>(request.trainer);
        in.ReadGuidBytes<3, 1, 4, 7, 0, 5, 6, 2>(request.trainer);
        return request;
    }

    /// SMSG_TRAINER_LIST
    inline void BuildList(WorldPacket& out, ObjectGuid trainer, uint32 trainerType, uint32 trainerId,
                          std::vector<ListEntry> const& entries, std::string const& title)
    {
        size_t const maxTitleLength = (1 << 11) - 1;
        std::string const shownTitle = title.substr(0, maxTitleLength);

        out.Initialize(SMSG_TRAINER_LIST, 1 + 8 + 4 + entries.size() * 30 + shownTitle.size() + 4 + 4);
        out.WriteGuidMask<4, 5>(trainer);
        out.WriteBits(entries.size(), 19);
        out.WriteBits(shownTitle.size(), 11);
        out.WriteGuidMask<6, 2, 7, 1, 3, 0>(trainer);
        out.FlushBits();

        out.WriteGuidBytes<4>(trainer);
        for (ListEntry const& entry : entries)
        {
            out << uint8(entry.requiredLevel);
            out << uint32(entry.cost);
            out << uint32(entry.spell);
            for (uint32 requiredSpell : entry.requiredSpells)
            {
                out << uint32(requiredSpell);
            }
            out << uint32(entry.requiredSkill);
            out << uint32(entry.requiredSkillValue);
            out << uint8(entry.state);
        }
        out.WriteStringData(shownTitle);
        out.WriteGuidBytes<6, 7, 1, 3>(trainer);
        out << uint32(trainerId);
        out.WriteGuidBytes<5, 0, 2>(trainer);
        out << uint32(trainerType);
    }
}

#endif
