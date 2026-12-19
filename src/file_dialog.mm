#include "file_dialog.h"
#import <AppKit/AppKit.h>

std::string pickFolderDialog(const char* title) {
    @autoreleasepool {
        NSOpenPanel* p = [NSOpenPanel openPanel];
        p.canChooseDirectories = YES;
        p.canChooseFiles = YES;            // a stem file picks its folder
        p.allowsMultipleSelection = NO;
        p.canCreateDirectories = NO;
        p.title = [NSString stringWithUTF8String:title ? title : "Choose a set folder"];
        p.message = @"Pick the folder holding the exported stems (or any one stem in it)";
        if ([p runModal] != NSModalResponseOK) return "";
        NSURL* u = p.URLs.firstObject;
        return u ? std::string(u.path.UTF8String) : std::string();
    }
}

std::string pickAudioFileDialog(const char* title) {
    @autoreleasepool {
        NSOpenPanel* p = [NSOpenPanel openPanel];
        p.canChooseDirectories = NO;
        p.canChooseFiles = YES;
        p.allowsMultipleSelection = NO;
        p.title = [NSString stringWithUTF8String:title ? title : "Choose an audio file"];
        p.message = @"Any audio file: WAV, AIFF, MP3, M4A, FLAC";
        if ([p runModal] != NSModalResponseOK) return "";
        NSURL* u = p.URLs.firstObject;
        return u ? std::string(u.path.UTF8String) : std::string();
    }
}

std::string pickVideoFileDialog(const char* title) {
    @autoreleasepool {
        NSOpenPanel* p = [NSOpenPanel openPanel];
        p.canChooseDirectories = NO;
        p.canChooseFiles = YES;
        p.allowsMultipleSelection = NO;
        p.title = [NSString stringWithUTF8String:title ? title : "Choose a video"];
        p.message = @"Any video the Mac can play: MP4, MOV, M4V";
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        p.allowedFileTypes = @[@"mp4", @"mov", @"m4v"];
#pragma clang diagnostic pop
        if ([p runModal] != NSModalResponseOK) return "";
        NSURL* u = p.URLs.firstObject;
        return u ? std::string(u.path.UTF8String) : std::string();
    }
}
