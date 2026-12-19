#include "air_out.h"
#include "audio_out.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace air {
namespace {
const int kAudioPort = 47800, kBeaconPort = 47801;
const int kStreamCh = 10;       // 8 from AVA OS + the PC music pair (unused here)
const int kBlock = 128;         // frames per engine block, as on an interface
const int kCushion = 768;      // frames kept waiting in the tap ring (16 ms)
const int kStarveTurns = 60;   // turns (~160 ms) without enough audio before rendering anyway
const int kPerPacket = 68;      // (1400 - 24) / (10 ch * 2 bytes): one Wi-Fi frame

using Clock = std::chrono::steady_clock;
long long nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

std::mutex gMx;
std::string gName, gIp;
std::atomic<long long> gSeenMs{0};
std::atomic<bool> gDiscovering{false};

std::atomic<bool> gRun{false};
std::thread gThread;
std::atomic<long long> gStatusMs{0};

void discoveryLoop() {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) { gDiscovering.store(false); return; }
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    setsockopt(s, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_ANY); a.sin_port = htons(kBeaconPort);
    if (bind(s, (sockaddr*)&a, sizeof(a)) != 0) { close(s); gDiscovering.store(false); return; }
    char buf[2048];
    for (;;) {
        sockaddr_in from{}; socklen_t fl = sizeof(from);
        ssize_t n = recvfrom(s, buf, sizeof(buf) - 1, 0, (sockaddr*)&from, &fl);
        if (n < 4 || memcmp(buf, "AVAB", 4) != 0) continue;
        buf[n] = 0;
        // {"name": "AVA", "port": 47800, "http": 8080}
        std::string name = "AVA";
        if (const char* p = strstr(buf + 4, "\"name\"")) {
            if (const char* q = strchr(p + 6, '"')) {
                if (const char* e = strchr(q + 1, '"')) name.assign(q + 1, e - q - 1);
            }
        }
        char ip[INET_ADDRSTRLEN] = "";
        inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
        { std::lock_guard<std::mutex> lk(gMx); gName = name; gIp = ip; }
        gSeenMs.store(nowMs());
    }
}

void senderLoop(OutputUnit* unit, Engine* eng) {
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) { gRun.store(false); return; }
    int sndbuf = 1 << 20;
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);

    std::vector<float> block(kBlock * kChannels);
    std::vector<int16_t> pending;             // interleaved, kStreamCh
    pending.reserve((kBlock + kPerPacket) * kStreamCh);
    std::vector<unsigned char> pkt(24 + kPerPacket * kStreamCh * 2);
    uint32_t seq = 0;
    uint64_t pos = 0;
    sockaddr_in dest{};
    std::string destIp;
    auto next = Clock::now();
    int starved = 0;
    const auto step = std::chrono::nanoseconds((long long)(1e9 * kBlock / 48000.0));

    while (gRun.load()) {
        // follow the bed if its address changes
        {
            std::lock_guard<std::mutex> lk(gMx);
            if (gIp != destIp && !gIp.empty()) {
                destIp = gIp;
                dest = sockaddr_in{};
                dest.sin_family = AF_INET; dest.sin_port = htons(kAudioPort);
                inet_pton(AF_INET, destIp.c_str(), &dest.sin_addr);
            }
        }
        // Follow the capture, never race it. The music arrives in the tap ring on
        // the audio clock; this thread runs on the system clock. Taking a block
        // the ring does not have yet would pad it with silence, and those holes
        // are heard and felt as crackle. So: keep a cushion in the ring, skip a
        // turn when it runs short (the Pi's own buffer covers a few ms), and
        // take an extra block when it runs long. Only when nothing has arrived
        // for a while (no tap yet) do we render regardless, to keep the stream up.
        int blocks = 1;
        if (StereoRing* ring = unit->ring()) {
            int avail = ring->available();
            if (avail < kBlock + kCushion) {
                if (++starved < kStarveTurns) blocks = 0;
            } else {
                starved = 0;
                if (avail > 2 * kBlock + kCushion + kBlock) blocks = 2;
            }
        }
      for (int b = 0; b < blocks; b++) {
        renderOutputBlock(unit, eng, block.data(), kBlock, kChannels, 9600);
        for (int i = 0; i < kBlock; i++) {
            for (int c = 0; c < kStreamCh; c++) {
                float v = c < kChannels ? block[i * kChannels + c] : 0.0f;
                v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
                pending.push_back((int16_t)(v * 32767.0f));
            }
        }
        size_t off = 0;
        while (pending.size() / kStreamCh - off >= (size_t)kPerPacket) {
            // "<4sIQIBBH": magic, sequence, sample position, rate, channels, format, frames
            unsigned char* p = pkt.data();
            memcpy(p, "AVA1", 4);
            uint32_t rate = 48000; uint16_t frames = kPerPacket;
            memcpy(p + 4, &seq, 4); memcpy(p + 8, &pos, 8); memcpy(p + 16, &rate, 4);
            p[20] = (unsigned char)kStreamCh; p[21] = 1;   // 1 = int16
            memcpy(p + 22, &frames, 2);
            memcpy(p + 24, pending.data() + off * kStreamCh, kPerPacket * kStreamCh * 2);
            if (!destIp.empty()) sendto(s, p, pkt.size(), 0, (sockaddr*)&dest, sizeof(dest));
            seq++; pos += kPerPacket; off += kPerPacket;
        }
        if (off) pending.erase(pending.begin(), pending.begin() + off * kStreamCh);
      }

        // the Pi answers with its buffer and loss figures while it hears us
        char st[4096];
        for (;;) {
            ssize_t n = recv(s, st, sizeof(st), 0);
            if (n <= 0) break;
            if (n >= 4 && memcmp(st, "AVAS", 4) == 0) gStatusMs.store(nowMs());
        }

        next += step;
        auto now = Clock::now();
        if (now - next > std::chrono::milliseconds(100)) next = now;   // fell behind: do not burst
        std::this_thread::sleep_until(next);
    }
    close(s);
}
} // namespace

void startDiscovery() {
    if (gDiscovering.exchange(true)) return;
    std::thread(discoveryLoop).detach();
}

bool bedFound(std::string* name, std::string* ip) {
    long long seen = gSeenMs.load();
    bool ok = gRun.load() || (seen != 0 && nowMs() - seen < 8000);
    if (ok) {
        std::lock_guard<std::mutex> lk(gMx);
        if (name) *name = gName.empty() ? "AVA" : gName;
        if (ip) *ip = gIp;
    }
    return ok;
}

bool start(OutputUnit* unit, Engine* eng, std::string* err) {
    stop();
    startDiscovery();
    {
        std::lock_guard<std::mutex> lk(gMx);
        if (gIp.empty()) { if (err) *err = "the bed is not on the network"; return false; }
    }
    gStatusMs.store(0);
    gRun.store(true);
    gThread = std::thread(senderLoop, unit, eng);
    return true;
}

void stop() {
    if (!gRun.exchange(false)) return;
    if (gThread.joinable()) gThread.join();
}

bool linked() {
    long long t = gStatusMs.load();
    return gRun.load() && t != 0 && nowMs() - t < 3000;
}
} // namespace air
