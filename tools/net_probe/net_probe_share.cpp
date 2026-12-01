// net_probe's piccolo-share client: --share-* waits for the listing, copies a
// file each way. The other parts are beside it (net_probe.h).

#include "net_probe.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "host_fs.h"

static const char* share_status_text(NetShareStatus status)
{
    switch (status)
    {
    case NetShareStatus::ok:
        return "ok";
    case NetShareStatus::not_found:
        return "not found";
    case NetShareStatus::refused:
        return "refused";
    case NetShareStatus::exists:
        return "exists (another file there: --share-replace)";
    case NetShareStatus::no_space:
        return "no space";
    case NetShareStatus::busy:
        return "busy";
    case NetShareStatus::mismatch:
        return "hash mismatch (thrown away)";
    case NetShareStatus::same:
        return "same file there already (size and date)";
    case NetShareStatus::timed_out:
        return "timed out (nothing moved; the part file is kept to resume)";
    default:
        return "failed";
    }
}

static double share_seconds_since(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// Waits for the listing asked for; false when time runs out.
static bool share_wait_listing(NetShareLink* link, std::chrono::steady_clock::time_point end, NetShareStatus* status,
                               std::vector<NetShareEntry>* entries)
{
    std::string path;
    while (std::chrono::steady_clock::now() < end)
    {
        if (net_share_link_listing(link, &path, status, entries))
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

// Runs the copy queued, printing its progress each second, until it ends.
static bool share_wait_copy(NetShareLink* link, std::chrono::steady_clock::time_point end, NetShareStatus* status)
{
    std::vector<NetShareClientDone> done;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point next_print = start + std::chrono::seconds(1);
    uint64_t last_done = 0;
    while (std::chrono::steady_clock::now() < end)
    {
        net_share_link_take_done(link, &done);
        if (!done.empty())
        {
            *status = done[0].status;
            std::printf("  ended after %.1f s\n", share_seconds_since(start));
            return true;
        }
        if (std::chrono::steady_clock::now() >= next_print)
        {
            next_print += std::chrono::seconds(1);
            NetShareProgress progress;
            NetShareClientCopy copy;
            uint32_t queued = 0;
            net_share_link_progress(link, &progress, &copy, &queued);
            uint64_t bytes = progress.done >= last_done ? progress.done - last_done : 0;
            last_done = progress.done;
            std::printf("  %.2f / %.2f MiB  %.1f Mbit/s\n", static_cast<double>(progress.done) / 1048576.0,
                        static_cast<double>(progress.size) / 1048576.0, static_cast<double>(bytes) * 8.0 / 1e6);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    net_share_link_cancel(link);
    std::printf("  out of time: cancelled (the part file stays for a later try)\n");
    return false;
}

int net_probe_run_share(uint16_t port, double seconds, const char* at, const char* code, const std::string* dir,
                        const ShareProbe* share)
{
    NetKeypair identity;
    NetAddress address;
    if (!net_probe_load_identity(dir, &identity) || !net_address_from_text(at, port, &address))
    {
        return 1;
    }
    std::string share_dir = share->dir.empty() ? *dir : share->dir;
    char canonical[4096] = {};
    if (!host_fs_canonical(share_dir.c_str(), canonical, sizeof(canonical)))
    {
        std::printf("no folder %s\n", share_dir.c_str());
        return 1;
    }
    std::vector<std::string> games;
    games.push_back(canonical);
    std::string ours = net_content_folder_name(&games[0]);   // our side's root's name
    NetShareLink* link = new NetShareLink();
    std::string devices = *dir + "/net_probe_devices.cfg";
    NetDeviceInfo info = net_probe_info("NET PROBE");
    if (!net_share_link_start(link, &identity, &info, devices.c_str()))
    {
        delete link;
        return 1;
    }
    NetShareFolderPaths paths;
    paths.games = games;
    net_share_link_set_folders(link, &paths);
    net_share_link_connect(link, address, code != nullptr);

    int result = 2;
    std::chrono::steady_clock::time_point end =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int64_t>(seconds * 1000.0));
    NetShareLinkStatus status;
    for (;;)
    {
        net_share_link_status(link, &status);
        if (status.state == NetShareLinkState::ready || std::chrono::steady_clock::now() >= end ||
            (status.state == NetShareLinkState::idle && status.refusal != NetClientRefusal::none))
        {
            break;
        }
        if (status.code_needed)
        {
            if (status.code_retry)
            {
                std::printf("wrong code: \"%s\" shows a new one\n", status.host_name.c_str());
            }
            char typed[64] = {};
            if (!net_probe_read_code(status.host_name.c_str(), typed, sizeof(typed)) || !net_share_link_enter_code(link, typed))
            {
                std::printf("not 9 digits: giving up\n");
                net_share_link_disconnect(link);
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (status.state == NetShareLinkState::ready && status.newly_paired && status.device >= 0)
    {
        net_share_link_set_grants(link, static_cast<uint32_t>(status.device), net_probe_give);
    }
    // What a host gives as we come in (one that gives everything to whoever
    // pairs) is told a moment after the welcome.
    for (int i = 0; i < 400 && status.state == NetShareLinkState::ready && (status.caps & NET_CAP_SHARE) == 0; i++)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        net_share_link_status(link, &status);
    }
    if (status.state != NetShareLinkState::ready)
    {
        std::printf("not connected: %s\n", status.refusal == NetClientRefusal::none ? "out of time"
                                                                                     : net_probe_refusal_text(status.refusal));
    }
    else if ((status.caps & NET_CAP_SHARE) == 0)
    {
        std::printf("connected to \"%s\" with %s: piccolo-share needs FILE TRANSFER (give it on the host: "
                    "SETTINGS > NETWORK)\n", status.host_name.c_str(), net_probe_caps_text(status.caps).c_str());
        result = 3;
    }
    else
    {
        std::printf("connected to \"%s\" (FILE TRANSFER)\n", status.host_name.c_str());
        result = 0;
        NetShareStatus list_status = NetShareStatus::failed;
        std::vector<NetShareEntry> entries;
        if (share->list)
        {
            std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
            net_share_link_list(link, share->list_path.c_str());
            if (!share_wait_listing(link, end, &list_status, &entries))
            {
                std::printf("list: out of time\n");
                result = 2;
            }
            else
            {
                std::printf("list \"%s\": %s, %u entries in %.0f ms\n", share->list_path.c_str(),
                            share_status_text(list_status), static_cast<unsigned>(entries.size()),
                            share_seconds_since(start) * 1000.0);
                static const char* KIND_NAMES[NET_SHARE_KIND_COUNT] = {"folder", "file",   "games",
                                                                       "saves",  "states", "screenshots"};
                for (size_t i = 0; i < entries.size(); i++)
                {
                    uint32_t kind = static_cast<uint32_t>(entries[i].kind);
                    std::printf("  %-11s %12llu  %10llu  %s\n", kind < NET_SHARE_KIND_COUNT ? KIND_NAMES[kind] : "?",
                                static_cast<unsigned long long>(entries[i].size),
                                static_cast<unsigned long long>(entries[i].mtime), entries[i].name.c_str());
                }
                result = list_status == NetShareStatus::ok ? 0 : 4;
            }
        }
        uint8_t flags = share->replace ? NET_SHARE_PUT_REPLACE : 0;
        if (result == 0 && !share->get.empty())
        {
            // The size and date come from the folder's listing (as SHARE has them).
            size_t slash = share->get.rfind('/');
            std::string folder = slash == std::string::npos ? std::string() : share->get.substr(0, slash);
            std::string name = slash == std::string::npos ? share->get : share->get.substr(slash + 1);
            net_share_link_list(link, folder.c_str());
            const NetShareEntry* found = nullptr;
            if (share_wait_listing(link, end, &list_status, &entries))
            {
                for (size_t i = 0; i < entries.size() && found == nullptr; i++)
                {
                    if (entries[i].kind == NetShareKind::file && entries[i].name == name)
                    {
                        found = &entries[i];
                    }
                }
            }
            if (found == nullptr)
            {
                std::printf("get %s: not in its folder's listing\n", share->get.c_str());
                result = 4;
            }
            else
            {
                std::printf("get %s (%llu bytes) -> %s/%s\n", share->get.c_str(),
                            static_cast<unsigned long long>(found->size), canonical, name.c_str());
                std::string local = ours + "/" + name;
                net_share_link_copy(link, false, local.c_str(), share->get.c_str(), found->size, found->mtime, flags);
                NetShareStatus copy_status = NetShareStatus::failed;
                bool ended = share_wait_copy(link, end, &copy_status);
                std::printf("get: %s\n", ended ? share_status_text(copy_status) : "out of time");
                result = ended && (copy_status == NetShareStatus::ok || copy_status == NetShareStatus::same) ? 0 : 4;
            }
        }
        if (result == 0 && !share->put_name.empty())
        {
            std::string local = ours + "/" + share->put_name;
            std::printf("put %s/%s -> %s\n", canonical, share->put_name.c_str(), share->put_path.c_str());
            net_share_link_copy(link, true, local.c_str(), share->put_path.c_str(), 0, 0, flags);
            NetShareStatus copy_status = NetShareStatus::failed;
            bool ended = share_wait_copy(link, end, &copy_status);
            std::printf("put: %s\n", ended ? share_status_text(copy_status) : "out of time");
            result = ended && (copy_status == NetShareStatus::ok || copy_status == NetShareStatus::same) ? 0 : 4;
        }
    }
    net_share_link_disconnect(link);
    net_share_link_stop(link);
    delete link;
    return result;
}
