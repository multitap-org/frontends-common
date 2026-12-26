#pragma once

// A device's name as people type it: one limit everywhere. Only a constant
// and plain functions (no network, no GUI), so a frontend's settings table
// can use it too (piccolo's DEVICE NAME). The functions are in
// net_device_info.cpp.

#include <cstddef>
#include <cstdint>

// The most characters (UTF-8 characters, not bytes) a device's name may be
// typed with, everywhere one is typed: piccolo's DEVICE NAME, piccoletto's
// first start and SETTINGS, the browser's cards (published to the page).
// Names aren't sentences (Andrés, 2026-12-17; 32 decided by the
// coordinator). The wire's NET_DEVICE_NAME_MAX bytes stay the hard cap, and a
// longer name from an older device is shown as it is.
constexpr uint32_t NET_DEVICE_NAME_TYPED_MAX = 32;

// Room for a player's name (USERNAME in both apps: who plays, not which
// device). Its limit is the device's name's (Andrés, 2026-12-25): UTF-8, with
// the end.
constexpr size_t NET_USER_NAME_SIZE = 4 * NET_DEVICE_NAME_TYPED_MAX + 1;

// The bytes of `name` that hold at most `max_characters` UTF-8 characters
// (a character is never cut in half).
size_t net_device_name_fit(const char* name, uint32_t max_characters);

// `name` cut in place to NET_DEVICE_NAME_TYPED_MAX characters (a name typed
// where no field limits it: the browser's page).
void net_device_name_cut_typed(char* name);
