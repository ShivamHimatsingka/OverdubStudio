// Native window chrome for macOS: a transparent, unified title bar (the traffic lights sit inside the control bar),
// dark Aqua appearance, and no title text. Everything else about the window stays a regular NSWindow.
#import <Cocoa/Cocoa.h>

void overdubApplyNativeChrome (void* nsViewHandle)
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
