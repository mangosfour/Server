/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * MaNGOS is a full featured server for World of Warcraft, supporting
 * the following clients: 1.12.x, 2.4.3, 3.3.5a, 4.3.4a and 5.4.8
 *
 * Copyright (C) 2026 MaNGOS <https://www.getmangos.eu>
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
 * Independent byte fixtures for the 5.4.8.18414 specialization and talent packets.
 */

#include "Player.h"
#include "Opcodes.h"
#include "WorldPacket.h"

#include <cstdio>
#include <cstring>
#include <vector>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

static bool Equal(WorldPacket const& packet, std::vector<uint8> const& expected)
{
    return packet.size() == expected.size() && std::memcmp(packet.contents(), expected.data(), expected.size()) == 0;
}

static bool Read(std::vector<uint8> const& bytes, std::vector<uint16>& talents)
{
    WorldPacket packet(CMSG_LEARN_TALENT, bytes.size());
    if (!bytes.empty())
    {
        packet.append(bytes.data(), bytes.size());
    }
    return MopTalentPackets::ReadLearnTalents(packet, talents);
}

static void test_opcodes()
{
    CHECK(uint32(CMSG_SET_PRIMARY_TALENT_TREE) == 0x06C6u);
    CHECK(uint32(CMSG_LEARN_TALENT) == 0x02A7u);
    CHECK(uint32(SMSG_TALENT_UPDATE) == 0x0A9Bu);
}

static void test_update_without_choice()
{
    MopTalentPackets::TalentUpdate update;
    update.groups.resize(1);

    WorldPacket packet(SMSG_TALENT_UPDATE, 50);
    MopTalentPackets::BuildTalentUpdate(packet, update);
    CHECK(Equal(packet, {
        0x00,                                               // active group
        0x00, 0x00, 0x20, 0x00, 0x00, 0x00,                 // 1 group, 0 talents
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00                              // no specialization
    }));
}

static void test_update_of_two_groups()
{
    MopTalentPackets::TalentUpdate update;
    update.activeGroup = 1;
    update.groups.resize(2);
    update.groups[0].glyphs[1] = 0x0102;
    update.groups[0].talents = { 0x1234, 0x0005 };
    update.groups[0].specialization = 62;
    update.groups[1].specialization = 0x0107;

    WorldPacket packet(SMSG_TALENT_UPDATE, 80);
    MopTalentPackets::BuildTalentUpdate(packet, update);
    CHECK(Equal(packet, {
        0x01,
        0x00, 0x00, 0x40, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00,   // 2 groups, 2 and 0 talents
        0x00, 0x00, 0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x34, 0x12, 0x05, 0x00,
        0x3E, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x07, 0x01, 0x00, 0x00
    }));
}

static void test_learn()
{
    std::vector<uint16> talents;
    CHECK(Read({ 0x00, 0x00, 0x04, 0x34, 0x12, 0x05, 0x00 }, talents));
    CHECK((talents == std::vector<uint16>{ 0x1234, 0x0005 }));
    CHECK(Read({ 0x00, 0x00, 0x00 }, talents));
    CHECK(talents.empty());
}

static void test_learn_malformed()
{
    std::vector<uint16> talents;
    CHECK(!Read({}, talents));
    CHECK(!Read({ 0x00, 0x00 }, talents));
    CHECK(!Read({ 0x00, 0x00, 0x04, 0x34, 0x12 }, talents));
    CHECK(!Read({ 0xFF, 0xFF, 0xFE, 0x34, 0x12 }, talents));
    CHECK(!Read({ 0x00, 0x00, 0x02, 0x34, 0x12, 0x05 }, talents));
}

int main(int, char**)
{
    test_opcodes();
    test_update_without_choice();
    test_update_of_two_groups();
    test_learn();
    test_learn_malformed();
    if (g_fail)
    {
        return 1;
    }
    std::printf("mop_talent_packets: all checks passed\n");
    return 0;
}
