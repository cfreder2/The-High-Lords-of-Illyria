// The intro film on macOS (film.h): AVPlayer decodes the .mp4 on the machine's own video hardware and plays its sound; the
// picture that belongs to this moment is copied into a texture. Built with ARC.

#include "../render/gl.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreVideo/CoreVideo.h>
#import <QuartzCore/QuartzCore.h>

#include <string>

#include "assets.h"
#include "film.h"

namespace illyria::native::film {

namespace {

AVPlayer* player = nil;
AVPlayerItem* item = nil;
AVPlayerItemVideoOutput* output = nil;
id ended = nil;  // the watch for its end
bool over = true, muted = false;
GLuint texture = 0;
int texW = 0, texH = 0;

std::string file() { return assetRoot() + "/film/intro.mp4"; }

}  // namespace

bool available() { return [[NSFileManager defaultManager] fileExistsAtPath:[NSString stringWithUTF8String:file().c_str()]]; }

void setMuted(bool on) { muted = on; }

void open(float volume) {
    close();
    @autoreleasepool {
        item = [AVPlayerItem playerItemWithURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:file().c_str()]]];
        output = [[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:@{(id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA)}];
        [item addOutput:output];
        player = [AVPlayer playerWithPlayerItem:item];
        player.volume = volume;
        player.muted = muted;
        player.actionAtItemEnd = AVPlayerActionAtItemEndPause;
        over = false;
        ended = [[NSNotificationCenter defaultCenter] addObserverForName:AVPlayerItemDidPlayToEndTimeNotification
                                                                  object:item
                                                                   queue:[NSOperationQueue mainQueue]
                                                              usingBlock:^(NSNotification*) { over = true; }];
        [player play];
    }
}

void resume() {}

void close() {
    if (ended != nil) [[NSNotificationCenter defaultCenter] removeObserver:ended];
    [player pause];
    ended = nil, player = nil, item = nil, output = nil;
    over = true;
    if (texture) glDeleteTextures(1, &texture);
    texture = 0, texW = texH = 0;
}

State state() {
    if (over || player == nil || item.status == AVPlayerItemStatusFailed) return State::Over;
    return texture ? State::Playing : State::Opening;
}

unsigned picture(int& w, int& h) {
    if (output != nil) {
        const CMTime now = [output itemTimeForHostTime:CACurrentMediaTime()];
        if ([output hasNewPixelBufferForItemTime:now]) {
            if (CVPixelBufferRef px = [output copyPixelBufferForItemTime:now itemTimeForDisplay:nullptr]) {
                CVPixelBufferLockBaseAddress(px, kCVPixelBufferLock_ReadOnly);
                const int pw = static_cast<int>(CVPixelBufferGetWidth(px)), ph = static_cast<int>(CVPixelBufferGetHeight(px));
                const bool made = !texture;
                if (made) glGenTextures(1, &texture);
                glBindTexture(GL_TEXTURE_2D, texture);
                if (made) {
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                }
                if (pw != texW || ph != texH) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, texW = pw, texH = ph, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, nullptr);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(CVPixelBufferGetBytesPerRow(px) / 4));
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, pw, ph, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, CVPixelBufferGetBaseAddress(px));
                glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
                glBindTexture(GL_TEXTURE_2D, 0);
                CVPixelBufferUnlockBaseAddress(px, kCVPixelBufferLock_ReadOnly);
                CVPixelBufferRelease(px);
            }
        }
    }
    w = texW, h = texH;
    return texture;
}

}  // namespace illyria::native::film
