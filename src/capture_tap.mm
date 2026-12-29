#import <Foundation/Foundation.h>
#import <CoreAudio/CoreAudio.h>
#import <CoreAudio/CATapDescription.h>
#import <CoreAudio/AudioHardwareTapping.h>
#include <unistd.h>
#include <vector>
#include <cmath>
#include <algorithm>
#include "capture_tap.h"

// The audio processes belonging to one app: its own and its helpers'
// (bundle ids that start with `prefix`). Only apps that have opened sound
// are in the Mac's list, so this is empty until the app first plays.
static std::vector<unsigned> procsForBundle(const std::string& prefix) {
    std::vector<unsigned> out;
    AudioObjectPropertyAddress addr = {kAudioHardwarePropertyProcessObjectList,
                                       kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    UInt32 sz = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &addr, 0, nullptr, &sz) != noErr || sz == 0) return out;
    std::vector<AudioObjectID> ids(sz / sizeof(AudioObjectID));
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr, 0, nullptr, &sz, ids.data()) != noErr) return out;
    ids.resize(sz / sizeof(AudioObjectID));
    for (AudioObjectID id : ids) {
        AudioObjectPropertyAddress ba = {kAudioProcessPropertyBundleID,
                                         kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
        CFStringRef bid = nullptr;
        UInt32 bs = sizeof(bid);
        if (AudioObjectGetPropertyData(id, &ba, 0, nullptr, &bs, &bid) != noErr || !bid) continue;
        char buf[256] = {0};
        if (CFStringGetCString(bid, buf, sizeof buf, kCFStringEncodingUTF8) &&
            std::string(buf).compare(0, prefix.size(), prefix) == 0) out.push_back(id);
        CFRelease(bid);
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool SystemTap::targetChanged() {
    if (onlyBundle.empty()) return false;
    return procsForBundle(onlyBundle) != tapped_;
}

static OSStatus tapIOProc(AudioObjectID inDevice, const AudioTimeStamp*,
                          const AudioBufferList* inInputData, const AudioTimeStamp*,
                          AudioBufferList*, const AudioTimeStamp*, void* clientData) {
    auto* self = (SystemTap*)clientData;
    if (!inInputData || inInputData->mNumberBuffers == 0) return noErr;

    const AudioBuffer& b = inInputData->mBuffers[0];
    const float* data = (const float*)b.mData;
    int ch = (int)b.mNumberChannels;
    int frames = (int)(b.mDataByteSize / sizeof(float) / (ch > 0 ? ch : 1));
    if (!data || frames <= 0) return noErr;

    float peak = 0;
    // build interleaved stereo regardless of source layout
    static thread_local std::vector<float> lr;
    lr.resize((size_t)frames * 2);
    if (ch >= 2) {
        for (int i = 0; i < frames; i++) {
            lr[i * 2] = data[i * ch];
            lr[i * 2 + 1] = data[i * ch + 1];
        }
    } else {
        // mono tap or planar multi-buffer: mix buffers
        for (int i = 0; i < frames; i++) { lr[i * 2] = data[i]; lr[i * 2 + 1] = data[i]; }
        if (inInputData->mNumberBuffers >= 2) {
            const float* d2 = (const float*)inInputData->mBuffers[1].mData;
            if (d2) for (int i = 0; i < frames; i++) lr[i * 2 + 1] = d2[i];
        }
    }
    for (int i = 0; i < frames; i++)
        peak = std::max(peak, std::max(std::fabs(lr[i * 2]), std::fabs(lr[i * 2 + 1])));
    self->inputPeak.store(std::max(peak, self->inputPeak.load() * 0.9f));

    self->histPush(lr.data(), frames);
    if (self->ring()) self->ring()->push(lr.data(), frames);
    return noErr;
}

bool SystemTap::start(StereoRing* ring) {
    if (running_.load()) return true;
    ring_ = ring;
    lastError.clear();

    @autoreleasepool {
        // translate our own PID to a process object so we can exclude it
        NSArray<NSNumber*>* excluded = @[];
        {
            AudioObjectPropertyAddress addr = {
                kAudioHardwarePropertyTranslatePIDToProcessObject,
                kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
            pid_t pid = getpid();
            AudioObjectID procObj = kAudioObjectUnknown;
            UInt32 sz = sizeof(procObj);
            if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr,
                                           sizeof(pid), &pid, &sz, &procObj) == noErr &&
                procObj != kAudioObjectUnknown) {
                excluded = @[@(procObj)];
            }
        }

        // told when an app opens or closes its sound, so a one-app tap can follow it
        static std::atomic<SystemTap*> all[4];      // every tap of the app, alive until exit
        for (auto& a : all) { SystemTap* at = a.load(); if (at == this) break; SystemTap* none = nullptr; if (!at && a.compare_exchange_strong(none, this)) break; }
        static dispatch_once_t once;
        dispatch_once(&once, ^{
            AudioObjectPropertyAddress la = {kAudioHardwarePropertyProcessObjectList,
                                             kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
            AudioObjectAddPropertyListenerBlock(kAudioObjectSystemObject, &la,
                dispatch_get_global_queue(QOS_CLASS_UTILITY, 0),
                ^(UInt32, const AudioObjectPropertyAddress*) { for (auto& a : all) if (SystemTap* t = a.load()) t->procsChanged.store(true); });
        });

        CATapDescription* desc = nil;
        waiting.store(false);
        if (!onlyBundle.empty()) {
            tapped_ = procsForBundle(onlyBundle);
            if (tapped_.empty()) { waiting.store(true); return false; }   // not an error: it just isn't playing yet
            NSMutableArray<NSNumber*>* only = [NSMutableArray array];
            for (unsigned id : tapped_) [only addObject:@(id)];
            desc = [[CATapDescription alloc] initStereoMixdownOfProcesses:only];
        } else {
            tapped_.clear();
            desc = [[CATapDescription alloc] initStereoGlobalTapButExcludeProcesses:excluded];
        }
        desc.name = @"AVASystemTap";
        desc.privateTap = YES;
        // Mute the source apps while tapped: the speakers then hear AVA OS's
        // copy, which leaves the interface in the same render as the
        // vibration — felt and heard land together instead of the direct
        // playback arriving one buffer ahead of the bed.
        desc.muteBehavior = muteSources ? CATapMutedWhenTapped : CATapUnmuted;

        AudioObjectID tapID = kAudioObjectUnknown;
        OSStatus err = AudioHardwareCreateProcessTap(desc, &tapID);
        if (err != noErr || tapID == kAudioObjectUnknown) {
            lastError = "AudioHardwareCreateProcessTap failed (" + std::to_string(err) +
                        ") — check System Audio Recording permission";
            return false;
        }
        tapID_ = tapID;

        NSDictionary* aggDesc = @{
            @(kAudioAggregateDeviceNameKey): @"AVA Tap Aggregate",
            @(kAudioAggregateDeviceUIDKey):
                [NSString stringWithFormat:@"com.avartifacts.tapagg.%d.%p", getpid(), (void*)this],
            @(kAudioAggregateDeviceIsPrivateKey): @YES,
            @(kAudioAggregateDeviceTapAutoStartKey): @YES,
            @(kAudioAggregateDeviceTapListKey): @[@{
                @(kAudioSubTapUIDKey): desc.UUID.UUIDString,
                @(kAudioSubTapDriftCompensationKey): @YES,
            }],
        };
        AudioObjectID aggID = kAudioObjectUnknown;
        err = AudioHardwareCreateAggregateDevice((__bridge CFDictionaryRef)aggDesc, &aggID);
        if (err != noErr || aggID == kAudioObjectUnknown) {
            lastError = "aggregate device failed (" + std::to_string(err) + ")";
            AudioHardwareDestroyProcessTap(tapID_);
            tapID_ = 0;
            return false;
        }
        aggID_ = aggID;

        // read aggregate rate for resample awareness (engine runs at 48k)
        {
            AudioObjectPropertyAddress addr = {kAudioDevicePropertyNominalSampleRate,
                                               kAudioObjectPropertyScopeGlobal,
                                               kAudioObjectPropertyElementMain};
            Float64 rate = 48000;
            UInt32 sz = sizeof(rate);
            if (AudioObjectGetPropertyData(aggID_, &addr, 0, nullptr, &sz, &rate) == noErr)
                tapSampleRate = rate;
        }

        if (hist.size() != (size_t)(40.0 * tapSampleRate) * 2) { hist.assign((size_t)(40.0 * tapSampleRate) * 2, 0.0f); histN.store(0); }
        AudioDeviceIOProcID procID = nullptr;
        err = AudioDeviceCreateIOProcID(aggID_, tapIOProc, this, &procID);
        if (err != noErr) {
            lastError = "IOProc create failed (" + std::to_string(err) + ")";
            stop();
            return false;
        }
        procID_ = (void*)procID;

        err = AudioDeviceStart(aggID_, procID);
        if (err != noErr) {
            lastError = "device start failed (" + std::to_string(err) + ")";
            stop();
            return false;
        }
    }
    running_.store(true);
    return true;
}

void SystemTap::stop() {
    if (aggID_) {
        if (procID_) {
            AudioDeviceStop(aggID_, (AudioDeviceIOProcID)procID_);
            AudioDeviceDestroyIOProcID(aggID_, (AudioDeviceIOProcID)procID_);
            procID_ = nullptr;
        }
        AudioHardwareDestroyAggregateDevice(aggID_);
        aggID_ = 0;
    }
    if (tapID_) {
        AudioHardwareDestroyProcessTap(tapID_);
        tapID_ = 0;
    }
    running_.store(false);
}
