// Built-in UK station list.
// To change stations WITHOUT re-uploading: put a file called stations.txt on the SD card,
// one station per line:   Name|URL
// If stations.txt exists it replaces this list.
#pragma once

struct BuiltinStation { const char* name; const char* url; };

#define BBC(id) "http://lsn.lv/bbcradio.m3u8?station=" id "&bitrate=96000"

static const BuiltinStation BUILTIN_STATIONS[] = {
  // --- BBC national ---
  { "BBC Radio 1",          BBC("bbc_radio_one") },
  { "BBC Radio 1Xtra",      BBC("bbc_1xtra") },
  { "BBC Radio 1 Dance",    BBC("bbc_radio_one_dance") },
  { "BBC Radio 2",          BBC("bbc_radio_two") },
  { "BBC Radio 3",          BBC("bbc_radio_three") },
  { "BBC Radio 4",          BBC("bbc_radio_fourfm") },
  { "BBC Radio 4 Extra",    BBC("bbc_radio_four_extra") },
  { "BBC Radio 5 Live",     BBC("bbc_radio_five_live") },
  { "BBC 6 Music",          BBC("bbc_6music") },
  { "BBC Asian Network",    BBC("bbc_asian_network") },
  { "BBC World Service",    "http://stream.live.vc.bbcmedia.co.uk/bbc_world_service" },
  // --- BBC local / nations ---
  { "BBC Radio Leeds",      BBC("bbc_radio_leeds") },
  { "BBC Radio Manchester", BBC("bbc_radio_manchester") },
  { "BBC Radio Lancashire", BBC("bbc_radio_lancashire") },
  { "BBC Radio Merseyside", BBC("bbc_radio_merseyside") },
  { "BBC Radio Sheffield",  BBC("bbc_radio_sheffield") },
  { "BBC Radio York",       BBC("bbc_radio_york") },
  { "BBC Radio Humberside", BBC("bbc_radio_humberside") },
  { "BBC Radio London",     BBC("bbc_london") },
  { "BBC Radio Scotland",   BBC("bbc_radio_scotland_fm") },
  { "BBC Radio Wales",      BBC("bbc_radio_wales_fm") },
  { "BBC Radio Ulster",     BBC("bbc_radio_ulster") },
  // --- Global ---
  { "Capital FM",           "http://media-ice.musicradio.com/CapitalMP3" },
  { "Heart London",         "http://ice-sov.musicradio.com/HeartLondonMP3" },
  { "Heart 70s",            "https://media-ssl.musicradio.com/Heart70sMP3" },
  { "Heart 80s",            "https://media-ssl.musicradio.com/Heart80sMP3" },
  { "Heart Dance",          "https://media-ssl.musicradio.com/HeartDanceMP3" },
  { "Classic FM",           "http://media-ice.musicradio.com/ClassicFMMP3" },
  { "Smooth Radio",         "http://media-ice.musicradio.com/SmoothUKMP3" },
  { "Radio X",              "http://media-ice.musicradio.com/RadioXUKMP3" },
  { "LBC",                  "http://media-ice.musicradio.com/LBCUKMP3Low" },
  // --- Bauer ---
  { "KISS",                 "https://live-kiss.sharp-stream.com/kiss100.mp3" },
};

static const int BUILTIN_COUNT = sizeof(BUILTIN_STATIONS) / sizeof(BUILTIN_STATIONS[0]);
