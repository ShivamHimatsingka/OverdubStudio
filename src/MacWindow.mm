// Native window chrome for macOS: a transparent, unified title bar (the traffic lights sit inside the control bar),
// dark Aqua appearance, and no title text. Everything else about the window stays a regular NSWindow.
#import <Cocoa/Cocoa.h>
#import <PDFKit/PDFKit.h>
#import "OverdubUI-Swift.h"

void overdubApplyNativeChrome (void* nsViewHandle, bool glass)
{
    NSView* view = (__bridge NSView*) nsViewHandle;
    NSWindow* w = view.window;
    if (w == nil) return;
    w.titlebarAppearsTransparent = YES;
    w.titleVisibility = NSWindowTitleHidden;
    w.styleMask |= NSWindowStyleMaskFullSizeContentView;
    w.appearance = [NSAppearance appearanceNamed: NSAppearanceNameDarkAqua];
    w.movableByWindowBackground = NO;
    w.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;
    // real macOS material behind the interface: panels that are painted with some transparency show the blurred desktop through them
    if (! glass) return;
    w.opaque = NO;
    w.backgroundColor = [NSColor clearColor];
    NSView* frameView = view.superview;
    if (frameView != nil)
    {
        for (NSView* sub in frameView.subviews) if ([sub isKindOfClass: [NSVisualEffectView class]]) return;
        NSVisualEffectView* fx = [[NSVisualEffectView alloc] initWithFrame: frameView.bounds];
        fx.material = NSVisualEffectMaterialHUDWindow;
        fx.blendingMode = NSVisualEffectBlendingModeBehindWindow;
        fx.state = NSVisualEffectStateActive;
        fx.appearance = [NSAppearance appearanceNamed: NSAppearanceNameDarkAqua];
        fx.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [frameView addSubview: fx positioned: NSWindowBelow relativeTo: view];
    }
}

/** The window's own title (Mission Control, the Window menu and the Dock use it) and the "edited" dot in the close button. */
void overdubSetWindowState (void* nsViewHandle, const char* title, bool edited)
{
    NSView* view = (__bridge NSView*) nsViewHandle;
    NSWindow* w = view.window;
    if (w == nil) return;
    NSString* t = [NSString stringWithUTF8String: title];
    if (! [w.title isEqualToString: t]) w.title = t;
    if (w.documentEdited != (BOOL) edited) w.documentEdited = edited;
}

/** Real macOS full screen (its own Space, the green button), not a borderless kiosk window. */
void overdubToggleFullScreen (void* nsViewHandle)
{
    NSView* view = (__bridge NSView*) nsViewHandle;
    [view.window toggleFullScreen: nil];
}

/** Draws an SF Symbol (the system's own icon set, as in Logic and Finder) into a premultiplied BGRA bitmap of px x px pixels, tinted with rgba. Returns false if the symbol does not exist. */
bool overdubRenderSymbol (const char* name, int px, float pointSize, float weight, const float* rgba, unsigned char* out)
{
    @autoreleasepool
    {
        if (@available (macOS 11.0, *))
        {
            NSImage* img = [NSImage imageWithSystemSymbolName: [NSString stringWithUTF8String: name] accessibilityDescription: nil];
            if (img == nil) return false;
            NSImageSymbolConfiguration* cfg = [NSImageSymbolConfiguration configurationWithPointSize: pointSize weight: weight scale: NSImageSymbolScaleLarge];
            if (@available (macOS 12.0, *))
            {
                NSColor* c = [NSColor colorWithSRGBRed: rgba[0] green: rgba[1] blue: rgba[2] alpha: rgba[3]];
                cfg = [cfg configurationByApplyingConfiguration: [NSImageSymbolConfiguration configurationWithPaletteColors: @[ c, c, c ]]];
            }
            img = [img imageWithSymbolConfiguration: cfg];
            NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes: nil pixelsWide: px pixelsHigh: px bitsPerSample: 8 samplesPerPixel: 4 hasAlpha: YES isPlanar: NO
                                                                        colorSpaceName: NSDeviceRGBColorSpace bytesPerRow: px * 4 bitsPerPixel: 32];
            NSGraphicsContext* ctx = [NSGraphicsContext graphicsContextWithBitmapImageRep: rep];
            [NSGraphicsContext saveGraphicsState]; [NSGraphicsContext setCurrentContext: ctx];
            [[NSColor clearColor] set]; NSRectFill (NSMakeRect (0, 0, px, px));
            const NSSize sz = img.size; const double sc = fmin ((double) px / sz.width, (double) px / sz.height);
            const double w = sz.width * sc, h = sz.height * sc;
            [img drawInRect: NSMakeRect ((px - w) * 0.5, (px - h) * 0.5, w, h) fromRect: NSZeroRect operation: NSCompositingOperationSourceOver fraction: 1.0];
            [NSGraphicsContext restoreGraphicsState];
            // RGBA (premultiplied) to BGRA for JUCE, flipped to the top-left origin
            const unsigned char* src = [rep bitmapData];
            for (int y = 0; y < px; ++y)
                for (int x = 0; x < px; ++x)
                {
                    const unsigned char* sp = src + ((px - 1 - y) * px + x) * 4; unsigned char* dp = out + (y * px + x) * 4;
                    dp[0] = sp[2]; dp[1] = sp[1]; dp[2] = sp[0]; dp[3] = sp[3];
                }
            return true;
        }
    }
    return false;
}

/** Makes a PDF with one page for each PNG file. */
bool overdubWritePdf (const char* const* pngPaths, int count, const char* outPath)
{
    @autoreleasepool
    {
        PDFDocument* doc = [[PDFDocument alloc] init];
        for (int i = 0; i < count; ++i)
        {
            NSImage* img = [[NSImage alloc] initWithContentsOfFile: [NSString stringWithUTF8String: pngPaths[i]]];
            if (img == nil) return false;
            PDFPage* page = [[PDFPage alloc] initWithImage: img];
            if (page == nil) return false;
            [doc insertPage: page atIndex: (NSUInteger) i];
        }
        return [doc writeToFile: [NSString stringWithUTF8String: outPath]] ? true : false;
    }
}


// ---- the SwiftUI control bar (src/swiftui/ControlBarView.swift) ----
void* overdubControlBarCreate (void (*cb) (void*, int, double), void* ctx)
{
    ODControlBar* bar = [[ODControlBar alloc] init];
    bar.onAction = ^(NSInteger id, double v) { cb (ctx, (int) id, v); };
    return (void*) CFBridgingRetain (bar);
}
void* overdubControlBarView (void* h) { return (__bridge void*) ((__bridge ODControlBar*) h).view; }
void overdubControlBarSet (void* h, const char* json)
{
    NSData* data = [NSData dataWithBytes: json length: strlen (json)];
    id obj = [NSJSONSerialization JSONObjectWithData: data options: 0 error: nil];
    if ([obj isKindOfClass: [NSDictionary class]]) [((__bridge ODControlBar*) h) setState: (NSDictionary*) obj];
}
void overdubControlBarDestroy (void* h)
{
    ODControlBar* bar = (__bridge ODControlBar*) h; bar.onAction = nil; CFRelease (h);
}

// ---- the SwiftUI tracks toolbar (src/swiftui/ToolbarView.swift) ----
void* overdubToolbarCreate (void (*cb) (void*, int, double), void* ctx)
{
    ODToolbar* bar = [[ODToolbar alloc] init];
    bar.onAction = ^(NSInteger id, double v) { cb (ctx, (int) id, v); };
    return (void*) CFBridgingRetain (bar);
}
void* overdubToolbarView (void* h) { return (__bridge void*) ((__bridge ODToolbar*) h).view; }
void overdubToolbarSet (void* h, const char* json)
{
    NSData* data = [NSData dataWithBytes: json length: strlen (json)];
    id obj = [NSJSONSerialization JSONObjectWithData: data options: 0 error: nil];
    if ([obj isKindOfClass: [NSDictionary class]]) [((__bridge ODToolbar*) h) setState: (NSDictionary*) obj];
}
void overdubToolbarDestroy (void* h) { ODToolbar* bar = (__bridge ODToolbar*) h; bar.onAction = nil; CFRelease (h); }

// ---- SwiftUI dialogs (src/swiftui/Dialogs.swift): described by JSON, reporting back through a callback ----
void* overdubDialogCreate (const char* kind, const char* configJson, void (*cb) (void*, const char*, const char*), void* ctx)
{
    NSData* data = [NSData dataWithBytes: configJson length: strlen (configJson)];
    id obj = [NSJSONSerialization JSONObjectWithData: data options: 0 error: nil];
    NSDictionary* cfg = [obj isKindOfClass: [NSDictionary class]] ? (NSDictionary*) obj : @{};
    ODDialog* d = [[ODDialog alloc] initWithKind: [NSString stringWithUTF8String: kind] config: cfg];
    d.onEvent = ^(NSString* name, NSString* json) { cb (ctx, name.UTF8String, json.UTF8String); };
    return (void*) CFBridgingRetain (d);
}
void* overdubDialogView (void* h) { return (__bridge void*) ((__bridge ODDialog*) h).view; }
void overdubDialogUpdate (void* h, const char* json)
{
    NSData* data = [NSData dataWithBytes: json length: strlen (json)];
    id obj = [NSJSONSerialization JSONObjectWithData: data options: 0 error: nil];
    if ([obj isKindOfClass: [NSDictionary class]]) [((__bridge ODDialog*) h) update: (NSDictionary*) obj];
}
void overdubDialogDestroy (void* h) { ODDialog* d = (__bridge ODDialog*) h; d.onEvent = nil; CFRelease (h); }
