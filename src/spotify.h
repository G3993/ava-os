// Spotify, the desktop app on this Mac: what it is playing, and its transport.
// The track comes from the notification Spotify posts on every change (no
// polling, no permission); play / skip / seek go to it as Apple events, which
// macOS asks the user to allow once (Privacy > Automation).
// The sound itself still arrives through the system tap like everything else.
#pragma once
#include <string>

struct SpotifyState {
    bool running = false;        // the Spotify app is open
    int player = 0;              // 0 stopped · 1 playing · 2 paused
    std::string name, artist, album;
    double duration = 0;         // seconds
    double position = 0;         // seconds, as of posT
    double posT = 0;             // spotifyNow() when position was read
    double sinceT = 0;           // spotifyNow() when this song last started, resumed or jumped: unbroken sound since then
    bool denied = false;         // macOS is blocking AVA from controlling Spotify
    // where the song is right now
    double at(double now) const {
        double p = position + (player == 1 ? now - posT : 0.0);
        if (duration > 0 && p > duration) p = duration;
        return p < 0 ? 0 : p;
    }
    // seconds of this song heard without a break, up to now
    double heard(double now) const { return player == 1 && sinceT > 0 ? now - sinceT : 0.0; }
};

enum { kSpotifyPlayPause = 0, kSpotifyNext, kSpotifyPrev, kSpotifySeek };

#ifdef __APPLE__
void spotifyStart();                       // once, on the main thread
SpotifyState spotifyGet();
double spotifyNow();
void spotifyCmd(int cmd, double arg = 0);  // never blocks: the event is sent off the main thread
#else
inline void spotifyStart() {}
inline SpotifyState spotifyGet() { return {}; }
inline double spotifyNow() { return 0; }
inline void spotifyCmd(int, double = 0) {}
#endif
