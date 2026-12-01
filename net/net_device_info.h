#pragma once

// This device as its hello tells it (net_pairing.h's NetDeviceInfo): the
// part every frontend fills the same way, with the build proof (net_build.h).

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
