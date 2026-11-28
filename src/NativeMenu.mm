// System (NSMenu) pop-up menus for the whole app.
#import <Cocoa/Cocoa.h>
#import <AVFoundation/AVFoundation.h>
#include "NativeMenu.h"

@interface OverdubMenuTarget : NSObject { @public int chosen; }
- (void) picked: (NSMenuItem*) item;
@end
@implementation OverdubMenuTarget
- (void) picked: (NSMenuItem*) item { chosen = (int) item.tag; }
@end

static void fill (NSMenu* menu, const std::vector<NativeMenuItem>& items, OverdubMenuTarget* target)
{
    for (auto& i : items)
    {
        if (i.separator) { [menu addItem: [NSMenuItem separatorItem]]; continue; }
        NSString* title = [NSString stringWithUTF8String: i.text.toRawUTF8()];
        if (i.header) { NSMenuItem* h = [[NSMenuItem alloc] initWithTitle: title action: nil keyEquivalent: @""]; h.enabled = NO; [menu addItem: h]; continue; }
        NSMenuItem* mi = [[NSMenuItem alloc] initWithTitle: title action: @selector (picked:) keyEquivalent: @""];
        mi.target = target; mi.tag = i.id; mi.enabled = i.enabled && (i.id != 0 || ! i.sub.empty());
        if (i.ticked) mi.state = NSControlStateValueOn;
        if (! i.sub.empty())
        {
            NSMenu* sub = [[NSMenu alloc] initWithTitle: title]; sub.autoenablesItems = NO; fill (sub, i.sub, target);
            mi.submenu = sub; mi.action = nil; mi.enabled = i.enabled;
        }
        [menu addItem: mi];
    }
}

int overdubShowNativeMenu (const std::vector<NativeMenuItem>& items, juce::Point<int> p, int minWidth, const juce::String& title)
{
    @autoreleasepool
    {
        OverdubMenuTarget* target = [[OverdubMenuTarget alloc] init]; target->chosen = 0;
        NSMenu* menu = [[NSMenu alloc] initWithTitle: [NSString stringWithUTF8String: title.toRawUTF8()]];
        menu.autoenablesItems = NO; if (minWidth > 0) menu.minimumWidth = minWidth;
        fill (menu, items, target);
        const CGFloat screenH = [[NSScreen screens] firstObject].frame.size.height;
        [menu popUpMenuPositioningItem: nil atLocation: NSMakePoint (p.x, screenH - p.y) inView: nil];
        return target->chosen;
    }
}

void overdubShareFile (const juce::String& path, int kind)
{
    @autoreleasepool
    {
        NSURL* url = [NSURL fileURLWithPath: [NSString stringWithUTF8String: path.toRawUTF8()]];
        NSSharingService* svc = [NSSharingService sharingServiceNamed: kind == 0 ? NSSharingServiceNameComposeEmail : NSSharingServiceNameSendViaAirDrop];
        if (svc != nil && [svc canPerformWithItems: @[url]]) [svc performWithItems: @[url]];
    }
}

std::vector<double> overdubDetectScenes (const juce::String& moviePath, double fromSec, double toSec)
{
    std::vector<double> cuts;
    @autoreleasepool
    {
        AVAsset* asset = [AVAsset assetWithURL: [NSURL fileURLWithPath: [NSString stringWithUTF8String: moviePath.toRawUTF8()]]];
        AVAssetImageGenerator* gen = [[AVAssetImageGenerator alloc] initWithAsset: asset]; gen.appliesPreferredTrackTransform = YES; gen.maximumSize = CGSizeMake (64, 36);
        gen.requestedTimeToleranceBefore = kCMTimeZero; gen.requestedTimeToleranceAfter = kCMTimeZero;
        const double dur = CMTimeGetSeconds (asset.duration), end = toSec > 0 ? juce::jmin (toSec, dur) : dur; std::vector<float> prev;
        for (double t = fromSec; t < end; t += 0.1)
        {
            NSError* err = nil; CMTime actual; CGImageRef img = [gen copyCGImageAtTime: CMTimeMakeWithSeconds (t, 600) actualTime: &actual error: &err];
            if (img == nullptr) continue;
            const size_t w = CGImageGetWidth (img), h = CGImageGetHeight (img); std::vector<uint8_t> px (w * h * 4);
            CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB(); CGContextRef ctx = CGBitmapContextCreate (px.data(), w, h, 8, w * 4, cs, kCGImageAlphaPremultipliedLast); CGContextDrawImage (ctx, CGRectMake (0, 0, w, h), img);
            std::vector<float> hist (16, 0.0f); for (size_t i = 0; i < w * h; ++i) hist[(size_t) ((0.299f * px[i * 4] + 0.587f * px[i * 4 + 1] + 0.114f * px[i * 4 + 2]) / 16.0f)] += 1.0f / (float) (w * h);
            if (! prev.empty()) { float d = 0; for (size_t i = 0; i < 16; ++i) d += std::abs (hist[i] - prev[i]); if (d > 0.45f) cuts.push_back (t); }
            prev = hist; CGContextRelease (ctx); CGColorSpaceRelease (cs); CGImageRelease (img);
        }
    }
    return cuts;
}

bool overdubMuxMovie (const juce::String& moviePath, const juce::String& audioPath, const juce::String& outPath)
{
    @autoreleasepool
    {
        AVAsset* movie = [AVAsset assetWithURL: [NSURL fileURLWithPath: [NSString stringWithUTF8String: moviePath.toRawUTF8()]]];
        AVAsset* audio = [AVAsset assetWithURL: [NSURL fileURLWithPath: [NSString stringWithUTF8String: audioPath.toRawUTF8()]]];
        AVMutableComposition* comp = [AVMutableComposition composition];
        AVAssetTrack* vt = [[movie tracksWithMediaType: AVMediaTypeVideo] firstObject]; AVAssetTrack* at = [[audio tracksWithMediaType: AVMediaTypeAudio] firstObject];
        if (vt == nil || at == nil) return false;
        NSError* err = nil;
        AVMutableCompositionTrack* cv = [comp addMutableTrackWithMediaType: AVMediaTypeVideo preferredTrackID: kCMPersistentTrackID_Invalid];
        [cv insertTimeRange: CMTimeRangeMake (kCMTimeZero, movie.duration) ofTrack: vt atTime: kCMTimeZero error: &err];
        AVMutableCompositionTrack* ca = [comp addMutableTrackWithMediaType: AVMediaTypeAudio preferredTrackID: kCMPersistentTrackID_Invalid];
        [ca insertTimeRange: CMTimeRangeMake (kCMTimeZero, CMTimeMinimum (audio.duration, movie.duration)) ofTrack: at atTime: kCMTimeZero error: &err];
        if (err != nil) return false;
        NSURL* out = [NSURL fileURLWithPath: [NSString stringWithUTF8String: outPath.toRawUTF8()]]; [[NSFileManager defaultManager] removeItemAtURL: out error: nil];
        AVAssetExportSession* ex = [[AVAssetExportSession alloc] initWithAsset: comp presetName: AVAssetExportPresetPassthrough]; ex.outputURL = out; ex.outputFileType = AVFileTypeQuickTimeMovie;
        dispatch_semaphore_t sem = dispatch_semaphore_create (0); [ex exportAsynchronouslyWithCompletionHandler: ^{ dispatch_semaphore_signal (sem); }]; dispatch_semaphore_wait (sem, DISPATCH_TIME_FOREVER);
        return ex.status == AVAssetExportSessionStatusCompleted;
    }
}
