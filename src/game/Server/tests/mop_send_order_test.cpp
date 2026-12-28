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

// Several threads send to one client at once: two map threads do whenever members of its group
// on two other maps change (Group::UpdatePlayerOutOfRange). The header cipher is a stream, and the
// client decrypts the headers in the order in which they arrive. So the packets have to be queued
// in the order in which their headers were encrypted: after a single swap the client can't read
// anything any more.

#include "ClientConnection.h"
#include "IWorldGateway.h"
#include "MopAuthProof.h"
#include "Auth/AuthCrypt.h"
#include "Utilities/WorldPacket.h"
#include "net/SendQueue.hpp"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

static uint32 const THREADS = 4;
static uint32 const PACKETS = 50000;            // sent by each thread
static uint16 const FIRST_OPCODE = 0x1000;      // thread n sends FIRST_OPCODE + n
static uint32 const BODY_SIZE = 4;              // the packet's number

static uint16 const CMSG_AUTH_SESSION = 0x00B2;
static uint8 const SESSION_KEY[MopAuth::SESSION_KEY_LEN] =
{
     1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20,
    21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40
};

// A world that lets everybody in.
class OpenWorld : public proto::IWorldGateway
{
    public:
        proto::AuthLookup LookupAccount(proto::AuthRequest const&) override
        {
            proto::AuthLookup lookup;
            lookup.status = proto::AuthStatus::Ok;
            std::memcpy(lookup.sessionKey, SESSION_KEY, sizeof(SESSION_KEY));
            return lookup;
        }

        proto::SessionId Attach(proto::AuthRequest const&, std::shared_ptr<proto::IClientLink> const&,
                                std::shared_ptr<proto::AuthContext> const&,
                                AuthCommit commit, void* commitContext) override
        {
            commit(commitContext);
            return 1;
        }

        void Deliver(proto::SessionId, WorldPacket&&) override {}
        bool OnPing(proto::SessionId, uint32, uint32) override { return true; }
        void Detach(proto::SessionId) override {}
        void BuildAuthErrorResponse(proto::AuthStatus, WorldPacket&) override {}
};

// What the transport would have written to the socket by now.
static std::vector<uint8> drain(net::SendQueue& queue)
{
    std::vector<uint8> sent;
    uint8 const* data = nullptr;
    size_t size = 0;
    while (queue.nextSpan(data, size))
    {
        sent.insert(sent.end(), data, data + size);
        queue.consume(size);
    }
    return sent;
}

// The client's side of the handshake, up to encrypted headers.
static void log_in(proto::ClientConnection& connection, net::SendQueue& queue)
{
    connection.onConnect();

    static char const GREETING[] = "WORLD OF WARCRAFT CONNECTION - CLIENT TO SERVER";
    ByteBuffer greeting;
    greeting << uint16(sizeof(GREETING)) << GREETING;
    connection.onData(greeting.contents(), greeting.size());

    std::vector<uint8> const challenge = drain(queue);      // ends with the server's seed
    CHECK(challenge.size() == 4 + 39);
    if (g_fail)
    {
        return;
    }
    uint32 serverSeed = 0;
    std::memcpy(&serverSeed, &challenge[challenge.size() - 4], 4);

    std::string const account = "TEST";
    uint32 const clientSeed = 0x12345678;
    uint8 d[MopAuth::AUTH_PROOF_LEN];
    MopAuth::ComputeAuthProof(account, clientSeed, serverSeed, SESSION_KEY, d);

    ByteBuffer body;                                        // see MopAuth::DecodeAuthSession
    body << uint32(0) << uint32(0) << d[18] << d[14] << d[3] << d[4] << d[0] << uint32(0) << d[11]
         << clientSeed << d[19] << uint8(0) << uint8(0) << d[2] << d[9] << d[12] << uint64(0) << uint32(0)
         << d[16] << d[5] << d[6] << d[8] << uint16(18414) << d[17] << d[7] << d[13] << d[15] << d[1] << d[10]
         << uint32(0);                                      // no addon data
    body << uint8(account.size() >> 4) << uint8((account.size() & 0xF) << 4);
    body.append(reinterpret_cast<uint8 const*>(account.data()), account.size());

    ByteBuffer login;
    login << uint16(body.size() + 4) << uint32(CMSG_AUTH_SESSION);
    login.append(body.contents(), body.size());
    connection.onData(login.contents(), login.size());
    CHECK(!connection.closed());
}

static void test_client_can_read_what_several_threads_send()
{
    OpenWorld world;
    net::SendQueue queue;
    std::shared_ptr<proto::ClientConnection> const connection = std::make_shared<proto::ClientConnection>(world);
    connection->setSender([&queue](uint8_t const* data, size_t size) { queue.append(data, size); });
    log_in(*connection, queue);
    if (g_fail)
    {
        return;
    }

    std::atomic<bool> start(false);
    std::vector<std::thread> threads;
    for (uint32 n = 0; n < THREADS; ++n)
    {
        threads.emplace_back([&connection, &start, n]
        {
            while (!start)
            {
                std::this_thread::yield();
            }
            for (uint32 i = 0; i < PACKETS; ++i)
            {
                WorldPacket packet(uint16(FIRST_OPCODE + n), BODY_SIZE);
                packet << i;
                connection->SendPacket(packet);
            }
        });
    }
    start = true;
    for (std::thread& thread : threads)
    {
        thread.join();
    }

    // The cipher is symmetric: "encrypting" the headers once more is what the client does.
    AuthCrypt client;
    CHECK(client.Prepare(SESSION_KEY));
    client.Activate();

    std::vector<uint8> const sent = drain(queue);
    CHECK(sent.size() == size_t(THREADS) * PACKETS * (4 + BODY_SIZE));
    uint32 next[THREADS] = {};
    for (size_t pos = 0; pos + 4 + BODY_SIZE <= sent.size(); pos += 4 + BODY_SIZE)
    {
        uint8 h[4];
        std::memcpy(h, &sent[pos], sizeof(h));
        CHECK(client.EncryptSend(h, sizeof(h)));
        uint32 const header = uint32(h[0]) | uint32(h[1]) << 8 | uint32(h[2]) << 16 | uint32(h[3]) << 24;
        uint32 const size = header >> 13;
        uint32 const thread = (header & 0x1FFF) - FIRST_OPCODE;
        if (size != BODY_SIZE || thread >= THREADS)
        {
            std::fprintf(stderr, "FAIL: packet %u of %u can't be read: its header says opcode 0x%.4X, %u bytes\n",
                         unsigned(pos / (4 + BODY_SIZE)) + 1, THREADS * PACKETS, header & 0x1FFF, size);
            ++g_fail;
            return;
        }
        uint32 number = 0;
        std::memcpy(&number, &sent[pos + 4], sizeof(number));
        CHECK(number == next[thread]);              // each thread's own packets stay in order
        ++next[thread];
    }
}

int main(int /*argc*/, char** /*argv*/)
{
    test_client_can_read_what_several_threads_send();
    std::printf(g_fail ? "FAILED (%d)\n" : "OK\n", g_fail);
    return g_fail ? 1 : 0;
}
