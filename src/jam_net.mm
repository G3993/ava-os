// The network half of jam_net.h (macOS): finds the cable, listens on it, hands packets over.
#include "jam_net.h"
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_media.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/sockio.h>
#include <unistd.h>

struct Link { std::string name; in_addr ip; int fd; };
static bool isWifi(const char* name) { ifmediareq m{}; strlcpy(m.ifm_name, name, sizeof m.ifm_name); const int s = socket(AF_INET, SOCK_DGRAM, 0); const bool ok = s >= 0 && ioctl(s, SIOCGIFMEDIA, &m) == 0; if (s >= 0) close(s); return ok && IFM_TYPE(m.ifm_current) == IFM_IEEE80211; }
static bool isUp(const char* name) { ifmediareq m{}; strlcpy(m.ifm_name, name, sizeof m.ifm_name); const int s = socket(AF_INET, SOCK_DGRAM, 0); const bool ok = s >= 0 && ioctl(s, SIOCGIFMEDIA, &m) == 0; if (s >= 0) close(s); return !ok || !(m.ifm_status & IFM_AVALID) || (m.ifm_status & IFM_ACTIVE); }
// a cable between two computers has no router: both give themselves a 169.254 address. The Thunderbolt Bridge counts whatever its address
static std::vector<Link> cables() {
    std::vector<Link> v; ifaddrs* a = nullptr; if (getifaddrs(&a)) return v; const char* only = getenv("AVA_JAM_IF");      // tests: lo0
    for (ifaddrs* i = a; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP)) continue;
        const in_addr ip = ((sockaddr_in*)i->ifa_addr)->sin_addr; const uint32_t h = ntohl(ip.s_addr);
        if (only ? strcmp(only, i->ifa_name) != 0 : (i->ifa_flags & IFF_LOOPBACK) || !((h >> 16) == 0xA9FE || !strncmp(i->ifa_name, "bridge0", 7)) || isWifi(i->ifa_name) || !isUp(i->ifa_name)) continue;
        v.push_back({i->ifa_name, ip, -1});
    }
    freeifaddrs(a); return v;
}
void JamNet::start() { if (run_.exchange(true)) return; th_ = std::thread([this] { loop(); }); }
void JamNet::stop() { run_.store(false); if (th_.joinable()) th_.join(); }
std::string JamNet::status() { std::lock_guard<std::mutex> l(mx_); return addr_; }
std::string JamNet::from() { std::lock_guard<std::mutex> l(mx_); return from_; }
void JamNet::loop() {
    pthread_setname_np("ava.jam.net"); pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    std::vector<Link> on; long long scan = -9999; in_addr who{}; long long whoMs = -9999;
    while (run_.load()) {
        if (nowMs() - scan > 2000) {
            scan = nowMs(); auto now = cables();
            for (size_t i = 0; i < on.size();) { bool still = false; for (auto& c : now) still |= c.name == on[i].name && c.ip.s_addr == on[i].ip.s_addr; if (still) i++; else { close(on[i].fd); on.erase(on.begin() + i); } }
            for (auto& c : now) {
                bool known = false; for (auto& o : on) known |= c.name == o.name && c.ip.s_addr == o.ip.s_addr; if (known) continue;
                c.fd = socket(AF_INET, SOCK_DGRAM, 0); if (c.fd < 0) continue;
                int idx = (int)if_nametoindex(c.name.c_str()), big = 1 << 18; setsockopt(c.fd, IPPROTO_IP, IP_BOUND_IF, &idx, sizeof idx); setsockopt(c.fd, SOL_SOCKET, SO_RCVBUF, &big, sizeof big);
                sockaddr_in s{}; s.sin_len = sizeof s; s.sin_family = AF_INET; s.sin_port = htons(kPort); s.sin_addr = c.ip;
                if (bind(c.fd, (sockaddr*)&s, sizeof s)) { fprintf(stderr, "[james] port %d on %s is taken\n", kPort, c.name.c_str()); close(c.fd); continue; }
                fprintf(stderr, "[james] listening on %s, %s port %d\n", c.name.c_str(), inet_ntoa(c.ip), kPort); on.push_back(c);
            }
            std::string t; for (auto& o : on) { char b[32]; inet_ntop(AF_INET, &o.ip, b, sizeof b); t += (t.empty() ? "" : "  or  ") + std::string(b); }
            std::lock_guard<std::mutex> l(mx_); addr_ = t;
        }
        if (on.empty()) { std::this_thread::sleep_for(std::chrono::milliseconds(100)); continue; }
        std::vector<pollfd> p; for (auto& o : on) p.push_back({o.fd, POLLIN, 0});
        if (poll(p.data(), (nfds_t)p.size(), 100) <= 0) continue;
        for (auto& q : p) {
            if (q.revents & (POLLERR | POLLNVAL)) { scan = -9999; std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
            if (!(q.revents & POLLIN)) continue;
            for (int k = 0; k < 64; k++) {
                uint8_t b[2048]; sockaddr_in s{}; socklen_t sl = sizeof s; const ssize_t n = recvfrom(q.fd, b, sizeof b, MSG_DONTWAIT, (sockaddr*)&s, &sl); if (n < 0) break;
                const long long t = nowMs(); if (s.sin_addr.s_addr != who.s_addr && t - whoMs < 1000) continue;      // one player at a time: two streams would tear each other apart
                if (!push(b, (int)n)) continue; whoMs = t;
                if (s.sin_addr.s_addr != who.s_addr) { who = s.sin_addr; char c[32]; inet_ntop(AF_INET, &who, c, sizeof c); fprintf(stderr, "[james] sound is arriving from %s\n", c); std::lock_guard<std::mutex> l(mx_); from_ = c; }
            }
        }
    }
    for (auto& o : on) close(o.fd); std::lock_guard<std::mutex> l(mx_); addr_.clear();
}
