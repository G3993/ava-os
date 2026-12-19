#include "video_src.h"
#import <AVFoundation/AVFoundation.h>
#import <CoreVideo/CoreVideo.h>
#import <QuartzCore/QuartzCore.h>
#include <algorithm>

@interface AVAVideoImpl : NSObject
@property(strong) AVPlayer* player;
@property(strong) AVPlayerItem* item;
@property(strong) AVPlayerItemVideoOutput* output;
@end
@implementation AVAVideoImpl
@end

static AVAVideoImpl* I(void* p) { return (__bridge AVAVideoImpl*)p; }

bool VideoSrc::open(const std::string& path) {
    close();
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        NSArray* tracks = [asset tracksWithMediaType:AVMediaTypeVideo];
        const double dur = CMTimeGetSeconds(asset.duration);
#pragma clang diagnostic pop
        if (tracks.count == 0 || !(dur > 0)) { err = "no picture in this file (or it cannot be read)"; return false; }
        AVAVideoImpl* im = [AVAVideoImpl new];
        im.item = [AVPlayerItem playerItemWithAsset:asset];
        im.output = [[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:@{
            (id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA)}];
        [im.item addOutput:im.output];
        im.player = [AVPlayer playerWithPlayerItem:im.item];
        im.player.muted = YES;                               // the sound of the room is the music, not the clip
        im.player.actionAtItemEnd = AVPlayerActionAtItemEndPause;
        duration = dur;
        if (outSec <= 0 || outSec > dur) outSec = dur;
        inSec = std::min(std::max(0.0, inSec), std::max(0.0, outSec - 0.1));
        impl_ = (__bridge_retained void*)im;
        paused_ = false; ended_ = false; err.clear();
        seek(inSec);
        [im.player play];
    }
    return true;
}

void VideoSrc::close() {
    if (impl_) {
        AVAVideoImpl* im = (__bridge_transfer AVAVideoImpl*)impl_;
        [im.player pause];
        [im.item removeOutput:im.output];
        im = nil; impl_ = nullptr;
    }
    if (tex_) { glDeleteTextures(1, &tex_); tex_ = 0; }
    w = h = 0;
}

double VideoSrc::pos() const { return impl_ ? CMTimeGetSeconds(I(impl_).player.currentTime) : 0.0; }

void VideoSrc::seek(double sec) {
    if (!impl_) return;
    ended_ = false;
    [I(impl_).player seekToTime:CMTimeMakeWithSeconds(std::min(std::max(0.0, sec), duration), 600) toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];
}

void VideoSrc::setPaused(bool p) {
    if (!impl_) return;
    paused_ = p;
    if (p) [I(impl_).player pause];
    else { if (ended_ || pos() >= outSec - 0.03) seek(inSec); [I(impl_).player play]; }
}

void VideoSrc::update() {
    if (!impl_) return;
    @autoreleasepool {
        AVAVideoImpl* im = I(impl_);
        const double end = outSec > 0 ? std::min(outSec, duration) : duration;
        const double t = pos();
        if (!paused_) {
            if (t >= end - 0.02 || (im.player.rate == 0 && t >= duration - 0.05)) {
                if (loop) { seek(inSec); [im.player play]; }
                else if (!ended_) { ended_ = true; [im.player pause]; }
            } else if (t < inSec - 0.05) seek(inSec);
            else if (!ended_ && im.player.rate == 0) [im.player play];
        }
        CMTime it = [im.output itemTimeForHostTime:CACurrentMediaTime()];
        if (![im.output hasNewPixelBufferForItemTime:it]) return;
        CVPixelBufferRef pb = [im.output copyPixelBufferForItemTime:it itemTimeForDisplay:nil];
        if (!pb) return;
        CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
        const int pw = (int)CVPixelBufferGetWidth(pb), ph = (int)CVPixelBufferGetHeight(pb);
        const int row = (int)CVPixelBufferGetBytesPerRow(pb);
        const void* px = CVPixelBufferGetBaseAddress(pb);
        if (px && pw > 0 && ph > 0) {
            const bool fresh = !tex_ || pw != w || ph != h;
            if (!tex_) glGenTextures(1, &tex_);
            glBindTexture(GL_TEXTURE_2D, tex_);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, row / 4);
            if (fresh) {
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, pw, ph, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, px);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                w = pw; h = ph;
            } else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, pw, ph, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, px);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            glBindTexture(GL_TEXTURE_2D, 0);
        }
        CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
        CVBufferRelease(pb);
    }
}

bool videoStill(const std::string& path, double sec, int tw, int th, std::vector<unsigned char>& rgb, double* duration) {
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        const double dur = CMTimeGetSeconds(asset.duration);
        if (duration) *duration = dur > 0 ? dur : 0;
        AVAssetImageGenerator* gen = [AVAssetImageGenerator assetImageGeneratorWithAsset:asset];
        gen.appliesPreferredTrackTransform = YES;
        gen.maximumSize = CGSizeMake(tw * 2, th * 2);
        CGImageRef img = [gen copyCGImageAtTime:CMTimeMakeWithSeconds(std::max(0.0, std::min(sec, dur > 0 ? dur : sec)), 600) actualTime:nil error:nil];
#pragma clang diagnostic pop
        if (!img) return false;
        std::vector<unsigned char> rgba((size_t)tw * th * 4, 0);
        CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
        CGContextRef ctx = CGBitmapContextCreate(rgba.data(), tw, th, 8, tw * 4, cs, kCGImageAlphaNoneSkipLast | kCGBitmapByteOrder32Big);
        CGColorSpaceRelease(cs);
        if (!ctx) { CGImageRelease(img); return false; }
        // fill the tile (cover), centred
        const double iw = CGImageGetWidth(img), ih = CGImageGetHeight(img), k = std::max(tw / iw, th / ih);
        CGContextDrawImage(ctx, CGRectMake((tw - iw * k) / 2, (th - ih * k) / 2, iw * k, ih * k), img);
        CGContextRelease(ctx); CGImageRelease(img);
        rgb.resize((size_t)tw * th * 3);
        for (int y = 0; y < th; y++)             // the bitmap's first row is the top: GL wants the bottom first
            for (int x = 0; x < tw; x++) {
                const unsigned char* s = &rgba[((size_t)(th - 1 - y) * tw + x) * 4];
                unsigned char* d = &rgb[((size_t)y * tw + x) * 3];
                d[0] = s[0]; d[1] = s[1]; d[2] = s[2];
            }
        return true;
    }
}
