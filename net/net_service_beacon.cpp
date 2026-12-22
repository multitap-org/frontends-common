// The service's beacon: its name's lookup (net_beacon_lookup.h) started and
// its answer applied (net_service.h). The service thread is net_service.cpp.

#include "net_service.h"

#include "host_log.h"
#include "net_rtc.h"

// With the service's `lock` held, from the service's thread (`run`): applies
// a finished lookup. Not before net_service_start or after net_service_stop
// (no thread then): the answer just waits, and stop / the next set_beacon
// lets it go.
void net_service_beacon_pick_up(NetService* service)
{
    NetBeaconAddresses found;
    if (!net_beacon_lookup_take(&service->beacon_lookup, &found))
    {
        return;
    }
    net_access_set_beacon(&service->access, found.servers, found.count);
    if (!found.name.empty())
    {
        host_log(found.count > 0 ? LogLevel::info : LogLevel::warning, "Network: beacon %s: %u address(es)",
                 found.name.c_str(), static_cast<unsigned>(found.count));
    }
}

void net_service_set_beacon(NetService* service, const char* server)
{
    service->lock.lock();
    net_beacon_lookup_abandon(&service->beacon_lookup);   // never waits: the old lookup finishes on its own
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
    net_beacon_lookup_start(&service->beacon_lookup, text.c_str());
    service->lock.unlock();
}
