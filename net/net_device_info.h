#pragma once

// This device as its hello tells it (net_pairing.h's NetDeviceInfo): the
// part every frontend fills the same way, with the build proof (net_build.h),
// and the name a device has before the user names it.

#include <cstddef>

#include "net_pairing.h"

// Fills `info` with `name` (cut to NET_DEVICE_NAME_MAX bytes at a UTF-8
// character, net_wire_utf8_cut), `kind`,
// `offers` and `uses`, and, while `*proof_tried` is false, looks for this
// build's proof: the program of `kind` (net_app_kind_name: "piccolo"),
// `version` (PICCOLO_VERSION) and build_target(), the proof kept in
// `cache_dir` (the settings folder; "" = no proof, asked again next time).
// A proof not kept yet is fetched on a thread of its own and used from the
// next launch. `*proof_tried` turns true once the program was found (in the
// browser the page may still be hashing it: asked again at the next call),
// so call this before every hello: the name may have changed in SETTINGS.
// The proof's fields of `info` are only written by that look, so keep the
// same `info` between calls.
void net_device_info_fill(NetDeviceInfo* info, const char* name, NetAppKind kind, NetCaps offers, NetCaps uses,
                          const char* version, const char* cache_dir, bool* proof_tried);

// This device's default name (SETTINGS' NAME before the user gives one), the
// same rule in every app: the machine's host name in capitals, only its
// first label, then " (<kind>)" (net_app_kind_name): "kitchen.local" on
// piccolo gives "KITCHEN (piccolo)". Cut to `capacity` (the end included) at
// a UTF-8 character with the suffix kept. `out` is "" when the host name is
// empty or there is no room.
void net_device_default_name(const char* host_name, NetAppKind kind, char* out, size_t capacity);

// The same from this machine's name (hosts-common's platform_host_name).
// False, and `out` "" (when `capacity` > 0), where there is none (Android,
// the browser): the app keeps its own default (PICCOLO, MY PHONE).
bool net_device_default_name_here(NetAppKind kind, char* out, size_t capacity);
