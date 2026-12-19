// AVA Air: the bed's own controller (a Raspberry Pi at the bed) as an output.
// The Pi announces itself on the local network once a second; while it is
// there it shows up in the output list like an interface. Choosing it sends
// the eight device channels AVA OS would play (music pair + bed channels) to
// the Pi over Wi-Fi, in the wire format of the Pi's receiver
// (ava-air/avaair/protocol.py): UDP, 16 bit, 10 channels, 48 kHz.
#pragma once
#include <string>

class OutputUnit;
class Engine;

namespace air {
// the id the bed is listed under (not a CoreAudio device)
constexpr unsigned kDeviceId = 0x41564131u;   // 'AVA1'
constexpr int kChannels = 8;                  // what AVA OS lays out for it

// listen for beds on the network (idempotent; starts one small thread)
void startDiscovery();
// true while a bed has announced itself in the last few seconds, or while we
// are sending to one
bool bedFound(std::string* name = nullptr, std::string* ip = nullptr);

bool start(OutputUnit* unit, Engine* eng, std::string* err);
void stop();
// the Pi is answering our stream (its status replies are arriving)
bool linked();
}
