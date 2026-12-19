#import <Cocoa/Cocoa.h>
#include <mutex>
#include <cstdlib>
#include "spotify.h"

static NSString* const kSpotifyBundle = @"com.spotify.client";

static std::mutex gMx;
static SpotifyState gState;
static dispatch_queue_t gQueue;   // one Apple event at a time, never on the main thread

double spotifyNow() { return [NSProcessInfo processInfo].systemUptime; }

SpotifyState spotifyGet() {
    std::lock_guard<std::mutex> lk(gMx);
    return gState;
}

static bool spotifyIsOpen() {
    return [NSRunningApplication runningApplicationsWithBundleIdentifier:kSpotifyBundle].count > 0;
}

static int playerFromString(NSString* s) {
    s = s.lowercaseString;
    if ([s isEqualToString:@"playing"]) return 1;
    if ([s isEqualToString:@"paused"]) return 2;
    return 0;
}

// osascript, so the event never touches this process's main thread and a slow
// or unanswered permission prompt can't freeze the window. macOS still asks
// (and remembers) on behalf of AVA OS, the app that started it.
static bool runScript(NSString* src, NSString** out) {
    NSTask* t = [[NSTask alloc] init];
    t.executableURL = [NSURL fileURLWithPath:@"/usr/bin/osascript"];
    t.arguments = @[@"-e", src];
    NSPipe* po = [NSPipe pipe];
    NSPipe* pe = [NSPipe pipe];
    t.standardOutput = po;
    t.standardError = pe;
    NSError* err = nil;
    if (![t launchAndReturnError:&err]) return false;
    NSData* od = [po.fileHandleForReading readDataToEndOfFile];
    NSData* ed = [pe.fileHandleForReading readDataToEndOfFile];
    [t waitUntilExit];
    NSString* es = [[NSString alloc] initWithData:ed encoding:NSUTF8StringEncoding] ?: @"";
    bool ok = t.terminationStatus == 0;
    {
        std::lock_guard<std::mutex> lk(gMx);
        if (ok) gState.denied = false;
        else if ([es containsString:@"-1743"]) gState.denied = true;   // errAEEventNotPermitted
    }
    if (out) *out = [[NSString alloc] initWithData:od encoding:NSUTF8StringEncoding] ?: @"";
    return ok;
}

// Ask Spotify what it is doing: at launch, after it opens, after a command.
// Everything in between arrives by notification.
static void queryNow() {
    if (!spotifyIsOpen()) return;
    NSString* src =
        @"with timeout of 3 seconds\n"
         "tell application id \"com.spotify.client\"\n"
         "set s to player state as string\n"
         "if s is \"stopped\" then return \"stopped\"\n"
         "set t to current track\n"
         "return s & linefeed & (name of t) & linefeed & (artist of t) & linefeed & (album of t)"
         " & linefeed & (duration of t) & linefeed & (player position)\n"
         "end tell\n"
         "end timeout";
    NSString* out = nil;
    if (!runScript(src, &out)) return;
    double now = spotifyNow();
    NSArray<NSString*>* f = [[out stringByTrimmingCharactersInSet:NSCharacterSet.newlineCharacterSet]
        componentsSeparatedByString:@"\n"];
    std::lock_guard<std::mutex> lk(gMx);
    gState.running = true;
    if (f.count < 6) { gState.player = 0; return; }
    const int was = gState.player;
    const std::string wasName = gState.name;
    gState.player = playerFromString(f[0]);
    gState.name = f[1].UTF8String ?: "";
    if (gState.player != was || gState.name != wasName || gState.sinceT == 0) gState.sinceT = now;
    gState.artist = f[2].UTF8String ?: "";
    gState.album = f[3].UTF8String ?: "";
    gState.duration = f[4].doubleValue / 1000.0;
    // AppleScript writes the decimal the way the Mac's region does
    gState.position = [f[5] stringByReplacingOccurrencesOfString:@"," withString:@"."].doubleValue;
    gState.posT = now;
}

void spotifyCmd(int cmd, double arg) {
    if (!gQueue) return;
    NSString* verb = nil;
    switch (cmd) {
        case kSpotifyPlayPause: verb = @"playpause"; break;
        case kSpotifyNext: verb = @"next track"; break;
        case kSpotifyPrev: verb = @"previous track"; break;
        case kSpotifySeek: verb = [NSString stringWithFormat:@"set player position to %d", (int)(arg < 0 ? 0 : arg)]; break;
        default: return;
    }
    if (cmd == kSpotifySeek) {   // the playhead moves under the pointer at once
        std::lock_guard<std::mutex> lk(gMx);
        gState.position = arg < 0 ? 0 : arg;
        gState.posT = gState.sinceT = spotifyNow();
    }
    NSString* src = [NSString stringWithFormat:
        @"with timeout of 3 seconds\ntell application id \"com.spotify.client\" to %@\nend timeout", verb];
    dispatch_async(gQueue, ^{
        if (!spotifyIsOpen()) return;
        runScript(src, nil);
        [NSThread sleepForTimeInterval:0.25];
        queryNow();
    });
}

@interface AVASpotifyWatch : NSObject
@end
@implementation AVASpotifyWatch
// Spotify posts this on play, pause, a new track and a seek
- (void)changed:(NSNotification*)n {
    NSDictionary* u = n.userInfo;
    if (!u) return;
    double now = spotifyNow();
    std::lock_guard<std::mutex> lk(gMx);
    gState.running = true;
    gState.sinceT = now;
    gState.player = playerFromString([u[@"Player State"] description] ?: @"");
    if (NSString* s = u[@"Name"]) gState.name = [s description].UTF8String ?: "";
    if (NSString* s = u[@"Artist"]) gState.artist = [s description].UTF8String ?: "";
    if (NSString* s = u[@"Album"]) gState.album = [s description].UTF8String ?: "";
    if (id d = u[@"Duration"]) gState.duration = [d doubleValue] / 1000.0;
    if (id p = u[@"Playback Position"]) { gState.position = [p doubleValue]; gState.posT = now; }
    if (gState.player == 0) { gState.position = 0; gState.posT = now; }
}
- (void)launched:(NSNotification*)n {
    NSRunningApplication* app = n.userInfo[NSWorkspaceApplicationKey];
    if (![app.bundleIdentifier isEqualToString:kSpotifyBundle]) return;
    { std::lock_guard<std::mutex> lk(gMx); gState.running = true; }
    // it answers events a moment after its window is up
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(4 * NSEC_PER_SEC)), gQueue, ^{ queryNow(); });
}
- (void)quit:(NSNotification*)n {
    NSRunningApplication* app = n.userInfo[NSWorkspaceApplicationKey];
    if (![app.bundleIdentifier isEqualToString:kSpotifyBundle]) return;
    std::lock_guard<std::mutex> lk(gMx);
    bool denied = gState.denied;
    gState = SpotifyState();
    gState.denied = denied;
}
@end

void spotifyStart() {
    static AVASpotifyWatch* watch = nil;
    if (watch) return;
    watch = [[AVASpotifyWatch alloc] init];
    gQueue = dispatch_queue_create("com.avartifacts.os.spotify", DISPATCH_QUEUE_SERIAL);
    // deliver while AVA sits behind other apps too (the default holds them back)
    [[NSDistributedNotificationCenter defaultCenter]
        addObserver:watch selector:@selector(changed:)
               name:@"com.spotify.client.PlaybackStateChanged" object:nil
        suspensionBehavior:NSNotificationSuspensionBehaviorDeliverImmediately];
    NSNotificationCenter* wc = [NSWorkspace sharedWorkspace].notificationCenter;
    [wc addObserver:watch selector:@selector(launched:) name:NSWorkspaceDidLaunchApplicationNotification object:nil];
    [wc addObserver:watch selector:@selector(quit:) name:NSWorkspaceDidTerminateApplicationNotification object:nil];
    if (spotifyIsOpen()) {
        { std::lock_guard<std::mutex> lk(gMx); gState.running = true; }
        dispatch_async(gQueue, ^{ queryNow(); });
    }
}
