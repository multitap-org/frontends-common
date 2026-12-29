// Netplay LINK mode's packets between the app and the network thread
// (net_link_pipe.h).

#include "net_link_pipe.h"

#include <cstring>

#include "host_log.h"

static void batch_clear(NetLinkPipeBatch* batch)
{
    batch->count = 0;
    batch->used = 0;
}

bool net_link_pipe_create(NetLinkPipe* pipe)
{
    pipe->lock.lock();
    for (uint32_t i = 0; i < 2; i++)
    {
        pipe->batches[i].bytes.assign(NET_LINK_PIPE_BYTES, 0);
        batch_clear(&pipe->batches[i]);
    }
    pipe->filling = 0;
    pipe->made = true;
    pipe->stats = NetLinkPipeStats{};
    pipe->lock.unlock();
    pipe->sink_lock.lock();
    pipe->delivered = 0;
    for (uint32_t i = 0; i < NET_LINK_PIPE_PEERS; i++)
    {
        pipe->announced[i] = NET_LINK_PIPE_OFF;
    }
    pipe->sink_lock.unlock();
    return true;
}

void net_link_pipe_destroy(NetLinkPipe* pipe)
{
    pipe->lock.lock();
    pipe->made = false;
    for (uint32_t i = 0; i < 2; i++)
    {
        batch_clear(&pipe->batches[i]);
        std::vector<uint8_t>().swap(pipe->batches[i].bytes);
    }
    pipe->lock.unlock();
}

static bool pipe_send(NetLinkPipe* pipe, uint16_t to, const uint8_t* data, size_t size, bool fast)
{
    pipe->lock.lock();
    bool sent = false;
    if (pipe->made && size <= (fast ? NET_GUEST_NETPLAY_MAX_FAST : NET_GUEST_NETPLAY_MAX_PACKET))
    {
        NetLinkPipeBatch* batch = &pipe->batches[pipe->filling];
        size_t frame_size = (fast ? NET_GUEST_NETPLAY_FAST_HEADER : NET_GUEST_NETPLAY_FRAME_HEADER) + size;
        if (batch->count < NET_LINK_PIPE_PACKETS && batch->bytes.size() - batch->used >= frame_size)
        {
            // `from` is the thread's to write (0 on the host, our seat on a guest).
            uint8_t* out = batch->bytes.data() + batch->used;
            size_t written = fast ? net_guest_write_netplay_fast(out, frame_size, NET_GUEST_NETPLAY_HOST, to, data, size)
                                  : net_guest_write_netplay_frame(out, frame_size, NET_GUEST_NETPLAY_HOST, to, data, size);
            if (written == frame_size)
            {
                NetLinkPipeEntry* entry = &batch->entries[batch->count];
                entry->to = to;
                entry->fast = fast;
                entry->offset = static_cast<uint32_t>(batch->used);
                entry->size = static_cast<uint32_t>(frame_size);
                batch->count++;
                batch->used += frame_size;
                sent = true;
            }
        }
    }
    if (!sent)
    {
        // Logged once per pipe: a core flooding faster than the network
        // drains, or sending with no room.
        if (pipe->stats.dropped++ == 0)
        {
            host_log(LogLevel::warning, "Netplay: link packets dropped (the outbox is full, or the packet too big)");
        }
    }
    pipe->lock.unlock();
    return sent;
}

bool net_link_pipe_send(NetLinkPipe* pipe, uint16_t to, const uint8_t* data, size_t size)
{
    return pipe_send(pipe, to, data, size, false);
}

bool net_link_pipe_send_fast(NetLinkPipe* pipe, uint16_t to, const uint8_t* data, size_t size)
{
    return pipe_send(pipe, to, data, size, true);
}

void net_link_pipe_set_sink(NetLinkPipe* pipe, const NetLinkSink* sink)
{
    pipe->sink_lock.lock();
    pipe->sink = *sink;
    // The new sink was told nothing: the next reconcile says what is on.
    for (uint32_t i = 0; i < NET_LINK_PIPE_PEERS; i++)
    {
        pipe->announced[i] = NET_LINK_PIPE_OFF;
    }
    pipe->sink_lock.unlock();
}

void net_link_pipe_stats(NetLinkPipe* pipe, NetLinkPipeStats* stats)
{
    pipe->lock.lock();
    *stats = pipe->stats;
    pipe->lock.unlock();
    pipe->sink_lock.lock();
    stats->delivered = pipe->delivered;
    pipe->sink_lock.unlock();
}

NetLinkPipeBatch* net_link_pipe_take(NetLinkPipe* pipe)
{
    pipe->lock.lock();
    NetLinkPipeBatch* taken = &pipe->batches[pipe->filling];
    pipe->filling ^= 1u;
    batch_clear(&pipe->batches[pipe->filling]);
    pipe->stats.sent += taken->count;
    pipe->lock.unlock();
    return taken;
}

void net_link_pipe_deliver(NetLinkPipe* pipe, uint16_t from, const uint8_t* data, size_t size)
{
    pipe->sink_lock.lock();
    if (pipe->sink.deliver != nullptr)
    {
        pipe->sink.deliver(pipe->sink.user, from, data, size);
        pipe->delivered++;
    }
    pipe->sink_lock.unlock();
}

void net_link_pipe_reconcile(NetLinkPipe* pipe, const uint16_t* seats, uint32_t count)
{
    if (count > NET_LINK_PIPE_PEERS)
    {
        count = NET_LINK_PIPE_PEERS;
    }
    pipe->sink_lock.lock();
    // Offs first: a seat one guest left and another took in the same poll
    // is off, then on.
    for (uint32_t i = 0; i < count; i++)
    {
        uint16_t was = pipe->announced[i];
        if (was != NET_LINK_PIPE_OFF && was != seats[i])
        {
            pipe->announced[i] = NET_LINK_PIPE_OFF;
            if (pipe->sink.peer != nullptr)
            {
                pipe->sink.peer(pipe->sink.user, was, false);
            }
        }
    }
    for (uint32_t i = 0; i < count; i++)
    {
        if (seats[i] != NET_LINK_PIPE_OFF && pipe->announced[i] != seats[i])
        {
            pipe->announced[i] = seats[i];
            if (pipe->sink.peer != nullptr)
            {
                pipe->sink.peer(pipe->sink.user, seats[i], true);
            }
        }
    }
    pipe->sink_lock.unlock();
}

void net_link_pipe_count_relayed(NetLinkPipe* pipe)
{
    pipe->lock.lock();
    pipe->stats.relayed++;
    pipe->lock.unlock();
}

void net_link_pipe_count_unrouted(NetLinkPipe* pipe)
{
    pipe->lock.lock();
    pipe->stats.unrouted++;
    pipe->lock.unlock();
}
