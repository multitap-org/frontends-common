// Checks net_link_pipe.h without a network: the outbox's bounds (packets and
// bytes) and its drop count, the frames it writes, the batches swapping, the
// sink's deliver, and reconcile's ons and offs (offs first, a new sink told
// again).

#include <cstdio>
#include <cstring>
#include <vector>

#include "net_link_pipe.h"
#include "test_check.h"

struct SinkLog
{
    std::vector<uint16_t> delivered_from;
    std::vector<size_t>   delivered_size;
    std::vector<uint16_t> peer_seats;
    std::vector<bool>     peer_on;
};

static void sink_deliver(void* user, uint16_t from, const uint8_t* data, size_t size)
{
    SinkLog* log = static_cast<SinkLog*>(user);
    log->delivered_from.push_back(from);
    log->delivered_size.push_back(size);
    (void)data;
}

static void sink_peer(void* user, uint16_t seat, bool on)
{
    SinkLog* log = static_cast<SinkLog*>(user);
    log->peer_seats.push_back(seat);
    log->peer_on.push_back(on);
}

static void test_outbox()
{
    NetLinkPipe* pipe = new NetLinkPipe();
    uint8_t packet[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    check(!net_link_pipe_send(pipe, 1, packet, sizeof(packet)), "not made: dropped");
    NetLinkPipeStats stats;
    net_link_pipe_stats(pipe, &stats);
    check(stats.dropped == 1, "and counted");

    net_link_pipe_create(pipe);
    net_link_pipe_stats(pipe, &stats);
    check(stats.dropped == 0, "made: the counts start over");
    check(net_link_pipe_send(pipe, 2, packet, sizeof(packet)), "a packet goes in");
    check(net_link_pipe_send(pipe, NET_GUEST_NETPLAY_BROADCAST, packet, 3), "a broadcast too");
    NetLinkPipeBatch* batch = net_link_pipe_take(pipe);
    check(batch->count == 2, "both taken");
    uint16_t from = 1;
    uint16_t to = 0;
    const uint8_t* body = nullptr;
    size_t body_size = 0;
    check(net_guest_read_netplay_frame(batch->bytes.data() + batch->entries[0].offset, batch->entries[0].size, &from,
                                       &to, &body, &body_size) &&
              from == NET_GUEST_NETPLAY_HOST && to == 2 && body_size == 8 && std::memcmp(body, packet, 8) == 0,
          "the first is a whole frame: from 0, to 2, the packet");
    check(batch->entries[1].to == NET_GUEST_NETPLAY_BROADCAST &&
              batch->entries[1].size == NET_GUEST_NETPLAY_FRAME_HEADER + 3,
          "the second, after it");
    NetLinkPipeBatch* next = net_link_pipe_take(pipe);
    check(next != batch && next->count == 0, "the next take is the other batch, empty");

    // Packets: NET_LINK_PIPE_PACKETS between two takes.
    uint32_t in = 0;
    for (uint32_t i = 0; i < NET_LINK_PIPE_PACKETS + 5; i++)
    {
        in += net_link_pipe_send(pipe, 1, packet, 1) ? 1u : 0u;
    }
    net_link_pipe_stats(pipe, &stats);
    check(in == NET_LINK_PIPE_PACKETS && stats.dropped == 5, "past the packet bound: dropped and counted");
    batch = net_link_pipe_take(pipe);
    check(batch->count == NET_LINK_PIPE_PACKETS, "the ones that fit are taken");
    check(net_link_pipe_send(pipe, 1, packet, 1), "room again after the take");
    net_link_pipe_take(pipe);

    // Bytes: NET_LINK_PIPE_BYTES between two takes.
    std::vector<uint8_t> big(NET_GUEST_NETPLAY_MAX_PACKET, 7);
    uint32_t big_in = 0;
    for (uint32_t i = 0; i < 4; i++)
    {
        big_in += net_link_pipe_send(pipe, 1, big.data(), big.size()) ? 1u : 0u;
    }
    uint32_t fit = static_cast<uint32_t>(NET_LINK_PIPE_BYTES / (NET_GUEST_NETPLAY_FRAME_HEADER + big.size()));
    net_link_pipe_stats(pipe, &stats);
    check(big_in == fit && fit >= 2 && stats.dropped == 5 + (4 - fit), "past the byte bound: dropped and counted");
    std::vector<uint8_t> too_big(NET_GUEST_NETPLAY_MAX_PACKET + 1, 0);
    net_link_pipe_take(pipe);
    check(!net_link_pipe_send(pipe, 1, too_big.data(), too_big.size()), "over the largest packet: dropped");
    check(!net_link_pipe_send_fast(pipe, 1, too_big.data(), NET_GUEST_NETPLAY_MAX_FAST + 1), "a fast one has its own largest");
    net_link_pipe_stats(pipe, &stats);
    check(stats.sent == 2 + NET_LINK_PIPE_PACKETS + 1 + fit, "sent counts what was taken");

    net_link_pipe_destroy(pipe);
    check(!net_link_pipe_send(pipe, 1, packet, 1), "destroyed: dropped");
    delete pipe;
}

static void test_sink()
{
    NetLinkPipe* pipe = new NetLinkPipe();
    net_link_pipe_create(pipe);
    uint8_t packet[4] = {9, 9, 9, 9};
    net_link_pipe_deliver(pipe, 1, packet, sizeof(packet));
    NetLinkPipeStats stats;
    net_link_pipe_stats(pipe, &stats);
    check(stats.delivered == 0, "no sink: nothing delivered");

    SinkLog log;
    NetLinkSink sink;
    sink.deliver = sink_deliver;
    sink.peer = sink_peer;
    sink.user = &log;
    net_link_pipe_set_sink(pipe, &sink);
    net_link_pipe_deliver(pipe, 2, packet, sizeof(packet));
    net_link_pipe_stats(pipe, &stats);
    check(log.delivered_from.size() == 1 && log.delivered_from[0] == 2 && log.delivered_size[0] == 4 &&
              stats.delivered == 1,
          "deliver reaches the sink, from its seat");

    // Peer slots 0..3: slot 1 has seat 1, slot 2 seat 2.
    uint16_t seats[4] = {NET_LINK_PIPE_OFF, 1, 2, NET_LINK_PIPE_OFF};
    net_link_pipe_reconcile(pipe, seats, 4);
    check(log.peer_seats.size() == 2 && log.peer_seats[0] == 1 && log.peer_on[0] && log.peer_seats[1] == 2 &&
              log.peer_on[1],
          "seats 1 and 2 on");
    net_link_pipe_reconcile(pipe, seats, 4);
    check(log.peer_seats.size() == 2, "nothing changed: nothing said");
    // Slot 1 leaves and slot 3 takes seat 1 in the same poll.
    seats[1] = NET_LINK_PIPE_OFF;
    seats[3] = 1;
    net_link_pipe_reconcile(pipe, seats, 4);
    check(log.peer_seats.size() == 4 && log.peer_seats[2] == 1 && !log.peer_on[2] && log.peer_seats[3] == 1 &&
              log.peer_on[3],
          "a seat freed and taken again: off, then on");
    seats[2] = NET_LINK_PIPE_OFF;
    net_link_pipe_reconcile(pipe, seats, 4);
    check(log.peer_seats.size() == 5 && log.peer_seats[4] == 2 && !log.peer_on[4], "seat 2 off");

    SinkLog log2;
    sink.user = &log2;
    net_link_pipe_set_sink(pipe, &sink);
    net_link_pipe_reconcile(pipe, seats, 4);
    check(log2.peer_seats.size() == 1 && log2.peer_seats[0] == 1 && log2.peer_on[0],
          "a new sink is told what is on");
    NetLinkSink empty;
    net_link_pipe_set_sink(pipe, &empty);
    seats[3] = NET_LINK_PIPE_OFF;
    net_link_pipe_reconcile(pipe, seats, 4);
    net_link_pipe_deliver(pipe, 1, packet, sizeof(packet));
    check(log2.peer_seats.size() == 1 && log2.delivered_from.empty(), "an empty sink: no more calls");
    net_link_pipe_destroy(pipe);
    delete pipe;
}

int main()
{
    test_outbox();
    test_sink();
    return test_result("net link pipe");
}
