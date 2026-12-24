// The build's signed record: check a peer's (net_build_verify), load or fetch
// our own (net_build_proof_load, net_build_proof_fetch_later) (net_build.h).
// Builds without downloads have net_build_none.cpp instead; CMake picks one.

#include "net_build.h"

#include <cstring>
#include <thread>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#endif

#include "host_fs.h"
#include "host_log.h"
#if !defined(__EMSCRIPTEN__)
#include "file_hash.h"
#include "net_http.h"
#endif
#include "signature.h"

#if defined(__EMSCRIPTEN__)
EM_JS_DEPS(net_build_proof, "$stringToUTF8,$UTF8ToString,$FS");
#endif

// The releases key's public half (index_sign keygen on the releases
// publisher, the VPS's /srv/multitap/sites/releases-keys/public.key), in hex;
// a next one goes beside it before a key change. Builds read as unsigned until
// their records exist (they come with the first tag).
static const char* const RELEASES_KEYS[] = {
    "b3eaa7821837257719c663b3c99aa27cf261fc63d78175f452ccca45c2466669",   // key_id e41ad6ee967abf8d (2026-11-20)
};

// The snapshot key's public half (the releases publisher's
// /srv/multitap/sites/releases-keys/snapshot.key beside secret.key, index_sign
// keygen; Andrés, 2026-11-27).
// It signs the builds of main (<base>-snapshot.<date>.<commit>), never a
// release: a record it signs counts only for a snapshot version.
static const char* const SNAPSHOT_KEYS[] = {
    "9898f7f8f8c813aa7be596d45bdae0888082679ee6e0c8fa95328081baaeaf2a",   // key_id 55a5d48a465f46e4 (2026-11-27)
};

static int32_t load_keys(const char* const* hex, size_t hex_count, SignatureKey* keys, int32_t capacity)
{
    int32_t count = 0;
    for (size_t i = 0; i < hex_count && count < capacity; i++)
    {
        if (hex[i] != nullptr && signature_key_from_hex(hex[i], &keys[count]))
        {
            count++;
        }
    }
    return count;
}

// The value of `key` in a record ("key=value" lines), or "".
static std::string record_value(const uint8_t* record, size_t size, const char* key)
{
    std::string text(reinterpret_cast<const char*>(record), size);
    std::string prefix = std::string(key) + "=";
    size_t at = 0;
    while (at < text.size())
    {
        size_t end = text.find('\n', at);
        if (end == std::string::npos)
        {
            end = text.size();
        }
        if (text.compare(at, prefix.size(), prefix) == 0)
        {
            return text.substr(at + prefix.size(), end - at - prefix.size());
        }
        at = end + 1;
    }
    return "";
}

static bool signed_by(const char* const* hex, size_t hex_count, const uint8_t* record, size_t record_size,
                      const uint8_t* signature, size_t signature_size)
{
    SignatureKey keys[4];
    int32_t key_count = load_keys(hex, hex_count, keys, 4);
    if (key_count == 0)
    {
        return false;
    }
    std::string signature_text(reinterpret_cast<const char*>(signature), signature_size);
    return signature_verify(keys, key_count, record, record_size, signature_text.c_str(), signature_text.size()) ==
           SignatureResult::ok;
}

// Signed by a releases key, or by a snapshot key when the record is a
// snapshot's (a leaked snapshot key can't make a release).
static bool signed_officially(const uint8_t* record, size_t record_size, const uint8_t* signature,
                              size_t signature_size)
{
    if (signed_by(RELEASES_KEYS, sizeof(RELEASES_KEYS) / sizeof(RELEASES_KEYS[0]), record, record_size, signature,
                  signature_size))
    {
        return true;
    }
    return record_value(record, record_size, "version").find("-snapshot.") != std::string::npos &&
           signed_by(SNAPSHOT_KEYS, sizeof(SNAPSHOT_KEYS) / sizeof(SNAPSHOT_KEYS[0]), record, record_size, signature,
                     signature_size);
}

bool net_build_verify(void* user, const NetDeviceInfo* info)
{
    (void)user;
    if (info->record_size == 0 || info->signature_size == 0 ||
        !signed_officially(info->record, info->record_size, info->signature, info->signature_size))
    {
        return false;
    }
    // A signed piccolo record doesn't make a device that says it's a piccolino official.
    return record_value(info->record, info->record_size, "app") == net_app_kind_name(info->kind);
}

static bool read_small_file(const std::string* path, std::string* out)
{
    uint8_t* data = nullptr;
    size_t size = 0;
    if (!host_fs_exists(path->c_str()) || !host_fs_read_file(path->c_str(), &data, &size))
    {
        return false;
    }
    bool fits = size <= static_cast<size_t>(NET_BUILD_RECORD_MAX_BYTES);
    if (fits)
    {
        out->assign(reinterpret_cast<const char*>(data), size);
    }
    delete[] data;
    return fits;
}

// A record and signature that are this build's and signed: into `info`.
static bool take_proof(const NetBuildIdentity* build, const std::string* exe_hash, const std::string* record,
                       const std::string* signature, NetDeviceInfo* info)
{
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(record->data());
    if (record->size() > NET_BUILD_RECORD_MAX || signature->size() > NET_BUILD_SIGNATURE_MAX ||
        record_value(bytes, record->size(), "app") != build->app ||
        record_value(bytes, record->size(), "version") != build->version ||
        record_value(bytes, record->size(), "target") != build->target ||
        record_value(bytes, record->size(), "exe_sha256") != *exe_hash ||
        !signed_officially(bytes, record->size(), reinterpret_cast<const uint8_t*>(signature->data()),
                            signature->size()))
    {
        return false;
    }
    std::memcpy(info->record, record->data(), record->size());
    info->record_size = static_cast<uint16_t>(record->size());
    std::memcpy(info->signature, signature->data(), signature->size());
    info->signature_size = static_cast<uint16_t>(signature->size());
    return true;
}

// The program's hash: the one the platform gave, or its file's.
static bool program_hash(const NetBuildIdentity* build, std::string* out)
{
    if (!build->exe_sha256.empty())
    {
        *out = build->exe_sha256;
        return true;
    }
#if defined(__EMSCRIPTEN__)
    return false;   // only the page can hash the program
#else
    char hash[FILE_HASH_SHA256_HEX];
    if (build->exe_path.empty() || !file_hash_sha256(build->exe_path.c_str(), hash))
    {
        return false;
    }
    *out = hash;
    return true;
#endif
}

static std::string record_url(const NetBuildIdentity* build)
{
    return std::string(NET_BUILD_RELEASES_URL) + "/v1/" + build->app + "/builds/" + build->version + "-" +
           build->target + ".cfg";
}

#if defined(__EMSCRIPTEN__)

// The record and its signature, fetched by the page into the folder (kept
// on OPFS with it) as they come: net_build_proof_load checks them each time
// it reads them. The releases server must allow other origins (CORS).
EM_JS(void, net_build_web_fetch, (const char* url_text, const char* record_text, const char* signature_text,
                                  int max_bytes), {
    var url = UTF8ToString(url_text);
    var record = UTF8ToString(record_text);
    var signature = UTF8ToString(signature_text);
    async function get(from)
    {
        var response = await fetch(from, { mode: "cors", cache: "no-cache" });
        if (!response.ok)
        {
            throw new Error(from + ": HTTP " + response.status);
        }
        var data = new Uint8Array(await response.arrayBuffer());
        if (data.length > max_bytes)
        {
            throw new Error(from + ": too large");
        }
        return data;
    }
    Promise.all([get(url), get(url + ".sig")]).then(function(parts) {
        FS.writeFile(record, parts[0]);
        FS.writeFile(signature, parts[1]);
        console.log("Network: this build's record is kept in " + record);
    }).catch(function(error) {
        console.log("Network: no signed record for this build (" + error.message + ")");
    });
});

#endif

bool net_build_proof_load(const NetBuildIdentity* build, const char* cache_dir, bool fetch, NetDeviceInfo* info)
{
    info->record_size = 0;
    info->signature_size = 0;
    if (build->version.empty() || build->version.find("-dev") != std::string::npos)
    {
        return false;   // only tags are signed
    }
    std::string exe_hash;
    if (!program_hash(build, &exe_hash))
    {
        return false;
    }
    std::string record_path = std::string(cache_dir) + "/build_proof.cfg";
    std::string signature_path = record_path + ".sig";
    std::string record;
    std::string signature;
    if (read_small_file(&record_path, &record) && read_small_file(&signature_path, &signature) &&
        take_proof(build, &exe_hash, &record, &signature, info))
    {
        return true;
    }
    if (!fetch)
    {
        return false;
    }
#if defined(__EMSCRIPTEN__)
    // Nothing blocks in the browser: the page fetches, the next load reads it.
    net_build_web_fetch(record_url(build).c_str(), record_path.c_str(), signature_path.c_str(),
                        static_cast<int>(NET_BUILD_RECORD_MAX_BYTES));
    return false;
#else
    std::string url = record_url(build);
    std::string record_part = record_path + ".part";
    std::string signature_part = signature_path + ".part";
    char error[256] = {};
    if (!net_http_download(url.c_str(), record_part.c_str(), NET_BUILD_RECORD_MAX_BYTES, error, sizeof(error)) ||
        !net_http_download((url + ".sig").c_str(), signature_part.c_str(), NET_BUILD_RECORD_MAX_BYTES, error,
                           sizeof(error)))
    {
        host_log(LogLevel::info, "Network: no signed record for this build (%s)", error);
        return false;
    }
    if (!read_small_file(&record_part, &record) || !read_small_file(&signature_part, &signature) ||
        !take_proof(build, &exe_hash, &record, &signature, info))
    {
        host_log(LogLevel::warning, "Network: the releases server's record isn't this build's, or isn't signed");
        return false;
    }
    host_fs_rename(record_part.c_str(), record_path.c_str());
    host_fs_rename(signature_part.c_str(), signature_path.c_str());
    host_log(LogLevel::info, "Network: this build's signed record is kept in %s", record_path.c_str());
    return true;
#endif
}

#if !defined(__EMSCRIPTEN__)
// What the detached thread works with: its own copies, freed by the thread.
struct ProofFetch
{
    NetBuildIdentity build;
    std::string      cache_dir;
};

static void fetch_thread(ProofFetch* fetch)
{
    NetDeviceInfo scratch;
    net_build_proof_load(&fetch->build, fetch->cache_dir.c_str(), true, &scratch);
    delete fetch;
}
#endif

void net_build_proof_fetch_later(const NetBuildIdentity* build, const char* cache_dir)
{
    if (build->version.empty() || build->version.find("-dev") != std::string::npos)
    {
        return;   // never signed: nothing to ask the server for
    }
#if defined(__EMSCRIPTEN__)
    NetDeviceInfo scratch;
    net_build_proof_load(build, cache_dir, true, &scratch);   // returns at once: the page fetches
#else
    ProofFetch* fetch = new ProofFetch{*build, cache_dir};
    std::thread thread(fetch_thread, fetch);
    thread.detach();
#endif
}
