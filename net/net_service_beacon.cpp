// The beacon's name lookup on its own detached thread, and its mailbox
// (net_service.h). The service thread is net_service.cpp.

#include "net_service.h"

#include "host_log.h"
#include "net_rtc.h"

// One beacon lookup's mailbox (heap, made by net_service_set_beacon). The
// lookup thread (detached: a blocking getaddrinfo can't be cancelled, so
// nobody waits for it) touches only this, never the NetService, which may be
// gone by the time it finishes.
//
// Ownership: exactly one side deletes it.
// - The thread, when it finds `abandoned` after resolving (the service no
//   longer wants the answer and has let go of the pointer).
// - The service in every other case: it sees `done`, or it abandons a
//   mailbox that is already `done` (the thread has finished and won't touch
//   it again).
// `lock` makes the decision atomic: the thread sets `done` or reads
// `abandoned` in one locked step, the service the reverse. `text` and
// `generation` are written before the thread starts and never change.
// Lock order: the service's `lock`, then the mailbox's (the thread takes
// only the mailbox's). `NetService::resolve` is guarded by the service's lock.
struct NetServiceResolve
{
    std::mutex lock;
    bool       abandoned = false;   // the service let go: the thread deletes
    bool       done = false;        // the addresses are in: the service deletes
    std::string text;
    uint32_t   generation = 0;
    NetAddress addresses[NET_BEACON_MAX_SERVERS];
    uint32_t   count = 0;
};

static void resolve_thread(NetServiceResolve* mailbox)
{
    NetAddress addresses[NET_BEACON_MAX_SERVERS];
    uint32_t count = mailbox->text.empty() ? 0 : net_address_resolve(mailbox->text.c_str(), NET_BEACON_DEFAULT_PORT, addresses);
    mailbox->lock.lock();
    if (mailbox->abandoned)
    {
        mailbox->lock.unlock();
        delete mailbox;   // the last owner
        return;
    }
    for (uint32_t i = 0; i < count; i++)
    {
        mailbox->addresses[i] = addresses[i];
    }
    mailbox->count = count;
    mailbox->done = true;
    mailbox->lock.unlock();   // the service owns it from here
}

// With the service's `lock` held: lets go of the pending lookup, if any,
// without waiting for it.
void net_service_beacon_abandon(NetService* service)
{
    NetServiceResolve* mailbox = service->resolve;
    if (mailbox == nullptr)
    {
        return;
    }
    service->resolve = nullptr;
    mailbox->lock.lock();
    if (mailbox->done)
    {
        mailbox->lock.unlock();
        delete mailbox;   // the thread is finished with it
        return;
    }
    mailbox->abandoned = true;
    mailbox->lock.unlock();   // the thread deletes it when it finishes
}

// With the service's `lock` held, from the service's thread (`run`): applies
// a finished lookup. Not before net_service_start or after net_service_stop
// (no thread then): the mailbox just waits, and stop / the next set_beacon
// abandons it.
void net_service_beacon_pick_up(NetService* service)
{
    NetServiceResolve* mailbox = service->resolve;
    if (mailbox == nullptr)
    {
        return;
    }
    mailbox->lock.lock();
    if (!mailbox->done)
    {
        mailbox->lock.unlock();
        return;
    }
    NetAddress addresses[NET_BEACON_MAX_SERVERS];
    uint32_t count = mailbox->count;
    for (uint32_t i = 0; i < count; i++)
    {
        addresses[i] = mailbox->addresses[i];
    }
    std::string text = mailbox->text;
    uint32_t generation = mailbox->generation;
    mailbox->lock.unlock();
    delete mailbox;
    service->resolve = nullptr;
    if (generation == service->beacon_generation)
    {
        net_access_set_beacon(&service->access, addresses, count);
        if (!text.empty())
        {
            host_log(count > 0 ? LogLevel::info : LogLevel::warning, "Network: beacon %s: %u address(es)",
                     text.c_str(), static_cast<unsigned>(count));
        }
    }
}

void net_service_set_beacon(NetService* service, const char* server)
{
    service->lock.lock();
    net_service_beacon_abandon(service);   // never waits: the old lookup finishes on its own
    service->beacon_generation++;
    uint32_t generation = service->beacon_generation;
    service->beacon_text = server != nullptr ? server : "";
    std::string text = service->beacon_text;
    // Browsers through the same beacon (WebRTC signaling; needs no lookup
    // here: the socket resolves its own name). Nothing in builds without WebRTC.
    if (text.empty())
    {
        net_access_set_signal(&service->access, "", nullptr);
    }
    else
    {
        net_access_set_signal(&service->access, net_signal_url(text.c_str()).c_str(), net_signal_stun(text.c_str()).c_str());
    }
    if (net_rtc_only())
    {
        service->lock.unlock();
        return;   // the browser: no UDP, so no beacon registration to look up (signaling only)
    }
    NetServiceResolve* mailbox = new NetServiceResolve();
    mailbox->text = text;
    mailbox->generation = generation;
    service->resolve = mailbox;
    // Detached at once: the thread owns nothing but the mailbox.
    std::thread(resolve_thread, mailbox).detach();
    service->lock.unlock();
}
