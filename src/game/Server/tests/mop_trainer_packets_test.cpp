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
 * Bytes of the trainer window packets. The layouts come from the client's own
 * code (Wow.exe 18414: sub_72F40F, sub_688E13, sub_689D2E).
 */

#include "MopTrainerPackets.h"

#include <cstdint>
#include <cstdio>
#include <vector>

static int g_fail = 0;
#define CHECK(c) do { if(!(c)) { std::fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#c); ++g_fail; } } while(0)

// byte 0 = 0xEF ... byte 7 = 0x01
static uint64 const FULL_GUID = 0x0123456789ABCDEFull;
// only byte 2 is set
static uint64 const SPARSE_GUID = 0x0000000000FF0000ull;

static bool BytesEqual(WorldPacket const& p, std::vector<uint8_t> const& want)
{
    if (p.size() != want.size())
    {
        std::fprintf(stderr, "  size %u, wanted %u\n", (unsigned)p.size(), (unsigned)want.size());
        return false;
    }
    for (size_t i = 0; i < want.size(); ++i)
    {
        if (p.contents()[i] != want[i])
        {
            std::fprintf(stderr, "  byte %u = 0x%02X, wanted 0x%02X\n", (unsigned)i, p.contents()[i], want[i]);
            return false;
        }
    }
    return true;
}

static WorldPacket Request(uint16 opcode, std::vector<uint8_t> const& bytes)
{
    WorldPacket p(opcode, bytes.size());
    p.append(bytes.data(), bytes.size());
    return p;
}

static void test_list()
{
    MopTrainerPackets::ListEntry entry;
    entry.spell = 0x11223344;
    entry.cost = 0x55;
    entry.requiredLevel = 10;
    entry.requiredSpells[0] = 0x66;
    entry.requiredSpells[1] = 0x77;
    entry.requiredSkill = 164;
    entry.requiredSkillValue = 75;
    entry.state = 1;

    WorldPacket p;
    MopTrainerPackets::BuildList(p, ObjectGuid(FULL_GUID), 2, 0x1234, { entry }, "Hi");

    CHECK(p.GetOpcode() == SMSG_TRAINER_LIST);
    CHECK(BytesEqual(p, {
        0xC0, 0x00, 0x08, 0x02, 0xFC,                       // guid bits 4 5, 19 bits count, 11 bits length, 6 2 7 1 3 0
        0x66,                                               // guid byte 4
        0x0A,                                               // level
        0x55, 0x00, 0x00, 0x00,                             // cost
        0x44, 0x33, 0x22, 0x11,                             // spell
        0x66, 0x00, 0x00, 0x00, 0x77, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // required spells
        0xA4, 0x00, 0x00, 0x00, 0x4B, 0x00, 0x00, 0x00,     // skill, value
        0x01,                                               // state
        'H', 'i',
        0x22, 0x00, 0xCC, 0x88,                             // guid bytes 6 7 1 3
        0x34, 0x12, 0x00, 0x00,                             // trainer id
        0x44, 0xEE, 0xAA,                                   // guid bytes 5 0 2
        0x02, 0x00, 0x00, 0x00                              // trainer type
    }));
}

static void test_empty_list()
{
    WorldPacket p;
    MopTrainerPackets::BuildList(p, ObjectGuid(SPARSE_GUID), 0, 7, {}, "");

    CHECK(BytesEqual(p, {
        0x00, 0x00, 0x00, 0x00, 0x40,                       // only guid bit 2
        0x07, 0x00, 0x00, 0x00,                             // trainer id
        0xFE,                                               // guid byte 2
        0x00, 0x00, 0x00, 0x00                              // trainer type
    }));
}

/** The length field has 11 bits: a longer title is cut, the packet stays readable. */
static void test_long_title()
{
    WorldPacket p;
    MopTrainerPackets::BuildList(p, ObjectGuid(uint64(0)), 0, 0, {}, std::string(3000, 'x'));
    CHECK(p.size() == 5 + 2047 + 4 + 4);
}

static void test_list_request()
{
    WorldPacket p = Request(CMSG_TRAINER_LIST, { 0xFF, 0x88, 0x22, 0x00, 0x44, 0xCC, 0xEE, 0xAA, 0x66 });
    CHECK(MopTrainerPackets::ReadListRequest(p).GetRawValue() == FULL_GUID);
    CHECK(p.rpos() == p.size());

    p = Request(CMSG_TRAINER_LIST, { 0x40, 0xFE });
    CHECK(MopTrainerPackets::ReadListRequest(p).GetRawValue() == SPARSE_GUID);
}

static void test_buy_request()
{
    WorldPacket p = Request(CMSG_TRAINER_BUY_SPELL, {
        0x44, 0x33, 0x22, 0x11, 0x34, 0x12, 0x00, 0x00,
        0xFF, 0x88, 0xCC, 0x66, 0x00, 0xEE, 0x44, 0x22, 0xAA });
    MopTrainerPackets::BuyRequest request = MopTrainerPackets::ReadBuyRequest(p);
    CHECK(request.spell == 0x11223344);
    CHECK(request.trainerId == 0x1234);
    CHECK(request.trainer.GetRawValue() == FULL_GUID);
    CHECK(p.rpos() == p.size());

    p = Request(CMSG_TRAINER_BUY_SPELL, { 0x01, 0, 0, 0, 0x02, 0, 0, 0, 0x04, 0xFE });
    request = MopTrainerPackets::ReadBuyRequest(p);
    CHECK(request.spell == 1);
    CHECK(request.trainerId == 2);
    CHECK(request.trainer.GetRawValue() == SPARSE_GUID);
}

int main(int /*argc*/, char** /*argv*/)
{
    test_list();
    test_empty_list();
    test_long_title();
    test_list_request();
    test_buy_request();

    if (g_fail)
    {
        std::fprintf(stderr, "%d check(s) failed\n", g_fail);
        return 1;
    }
    std::printf("mop_trainer_packets: all checks passed\n");
    return 0;
}
