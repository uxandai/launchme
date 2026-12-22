// launchme-browser: the reader window on macOS (the WebView2 window of src/ui/browser_window.cpp on
// Windows, src/linux/browser/browser_main.cpp on Linux). One window with a WKWebView and the same
// toolbar: back, reload, play / pause on the TV video player, the page's title and address, close.
// The launcher drives it over the socket it passes as stdout (src/linux/browser/browser_protocol.hpp)
// and hears back its state; the helper ends with that socket.
//
// launchme-browser --profile <dir> [--title <text>] [--language <bcp47>] [--width <pt> --height <pt>]
//                  [--maximize] [--no-activate] [--low-memory] [--light]
// launchme-browser --check     exits 0: WebKit is part of the system.
#include "../../linux/browser/browser_protocol.hpp"

#import <AppKit/AppKit.h>
#import <CommonCrypto/CommonDigest.h>
#import <WebKit/WebKit.h>

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <map>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
namespace protocol = browser_protocol;

struct Options {
    std::string profile, title, language, parent;
    int width = 0, height = 0;
    bool maximize = false, activate = true, low_memory = false, light = false;
};
// Toolbar buttons by focus index, as on Windows: 0 back, 1 reload, 2 close, 3 play / pause.
enum ToolbarButton { back_button, reload_button, close_button, play_button, button_count };

struct App {
    Options options;
    int channel = -1;
    std::string input;
    std::map<std::string, std::string> texts, pages;
    std::string url, error, status, awaiting;
    bool loading = true, can_back = false, can_forward = false, closing = false, video = false, active = false, ready = false;
    int focus = close_button;
} app;

NSString* ns(const std::string& text) { return [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding] ?: @""; }
std::string utf8(NSString* text) { return text ? std::string(text.UTF8String ?: "") : std::string(); }
std::string text(const char* key, const char* fallback = "") {
    const auto found = app.texts.find(key);
    return found == app.texts.end() ? fallback : found->second;
}
bool playerUrl(std::string_view url) { return url.starts_with(protocol::player_origin); }

// ---- The launcher's channel ---------------------------------------------------------------------
void send(std::initializer_list<std::string_view> fields) {
    if (app.channel < 0) return;
    const auto line = protocol::message(fields);
    size_t sent = 0;
    while (sent < line.size()) {
        const ssize_t written = ::write(app.channel, line.data() + sent, line.size() - sent);
        if (written > 0) { sent += static_cast<size_t>(written); continue; }
        if (written < 0 && errno == EINTR) continue;
        if (written < 0 && errno == EAGAIN) { usleep(2000); continue; }
        return;
    }
}
}

// The interface's ink over the bar: white, or black in the launcher's light interface.
static NSColor* inkColour(CGFloat alpha) { return [NSColor colorWithWhite:app.options.light ? 0.08 : 1 alpha:alpha]; }

@interface Bar : NSView // The toolbar is the title bar: dragged it moves the window.
@end
@implementation Bar
- (BOOL)mouseDownCanMoveWindow { return YES; }
- (void)mouseDown:(NSEvent*)event {
    if (event.clickCount == 2) [self.window performZoom:nil]; else [self.window performWindowDragWithEvent:event];
}
- (void)drawRect:(NSRect)dirty {
    [(app.options.light ? [NSColor colorWithWhite:0.985 alpha:1] : [NSColor colorWithSRGBRed:24 / 255.0 green:27 / 255.0 blue:34 / 255.0 alpha:1]) setFill];
    NSRectFill(dirty);
}
@end

// A pill as the launcher draws its own: filled lightly, outlined when the pad's focus is on it.
@interface Pill : NSView
@property(nonatomic, copy) NSString* title;
@property(nonatomic) BOOL focused, enabled, hovered;
@property(nonatomic, copy) void (^pressed)(void);
@end
@implementation Pill
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    NSBezierPath* shape = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 2, 2) xRadius:12 yRadius:12];
    [inkColour(_focused ? 0.95 : _hovered && _enabled ? 0.16 : 0.08) setFill];
    [shape fill];
    NSColor* ink = _focused ? [NSColor colorWithWhite:app.options.light ? 0.97 : 0.08 alpha:1] : inkColour(_enabled ? 0.92 : 0.3);
    NSDictionary* style = @{NSFontAttributeName: [NSFont systemFontOfSize:14 weight:NSFontWeightSemibold], NSForegroundColorAttributeName: ink};
    const NSSize size = [_title sizeWithAttributes:style];
    [_title drawAtPoint:NSMakePoint((self.bounds.size.width - size.width) / 2, (self.bounds.size.height - size.height) / 2) withAttributes:style];
}
- (void)mouseDown:(NSEvent*)event { (void)event; }
- (void)mouseUp:(NSEvent*)event {
    if (_enabled && _pressed && NSPointInRect([self convertPoint:event.locationInWindow fromView:nil], self.bounds)) _pressed();
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea* area in self.trackingAreas) [self removeTrackingArea:area];
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:self.bounds options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInActiveApp owner:self userInfo:nil]];
}
- (void)mouseEntered:(NSEvent*)event { (void)event; _hovered = YES; self.needsDisplay = YES; }
- (void)mouseExited:(NSEvent*)event { (void)event; _hovered = NO; self.needsDisplay = YES; }
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityButtonRole; }
- (NSString*)accessibilityLabel { return _title; }
- (BOOL)accessibilityPerformPress { if (_enabled && _pressed) _pressed(); return YES; }
@end

@interface Reader : NSObject <NSApplicationDelegate, NSWindowDelegate, WKNavigationDelegate, WKUIDelegate>
@property(nonatomic) NSWindow* window;
@property(nonatomic) WKWebView* view;
@property(nonatomic) NSArray<Pill*>* buttons;
@property(nonatomic) NSTextField *heading, *address, *message, *footer;
@property(nonatomic) Bar* bar;
@property(nonatomic) dispatch_source_t source;
@property(nonatomic) WKNavigation* own; // The load we started last; a cancelled earlier one is not the end.
@end

static Reader* reader;

@implementation Reader
// ---- What the window shows ----------------------------------------------------------------------
- (void)refresh {
    const bool video = app.video && app.status == "ready";
    NSArray* titles = @[@"\u2039", ns(text("reload", "Reload")), ns(text("close", "Close \u00b7 Esc / B")), ns(text("play", "Play / Pause"))];
    for (int i = 0; i < button_count; ++i) {
        Pill* pill = _buttons[i];
        pill.title = titles[i];
        pill.enabled = i != back_button || app.can_back;
        pill.hidden = i == play_button && !video;
        pill.focused = app.focus == i;
        pill.needsDisplay = YES;
    }
    _message.hidden = app.status == "ready" && app.ready;
    _message.stringValue = ns(app.status == "failed" ? app.error : text("starting"));
    _footer.stringValue = ns(!app.error.empty() ? app.error : app.loading ? text("loading") : text("hint"));
    _footer.textColor = !app.error.empty() ? (app.options.light ? [NSColor colorWithSRGBRed:0.72 green:0.16 blue:0.11 alpha:1] : [NSColor colorWithSRGBRed:1 green:0.62 blue:0.55 alpha:1]) : inkColour(0.55);
    [self layout];
}
- (void)layout {
    const NSRect all = _window.contentView.bounds;
    const CGFloat bar = 64, foot = 34, gap = 12;
    _bar.frame = NSMakeRect(0, all.size.height - bar, all.size.width, bar);
    CGFloat left = gap;
    const auto place = [&](int index, CGFloat x, CGFloat width) { _buttons[index].frame = NSMakeRect(x, 11, width, 42); };
    const auto width = [&](int index) { return std::ceil([_buttons[index].title sizeWithAttributes:@{NSFontAttributeName: [NSFont systemFontOfSize:14 weight:NSFontWeightSemibold]}].width) + 40; };
    place(back_button, left, 50); left += 50 + gap;
    const CGFloat reload = width(reload_button); place(reload_button, left, reload); left += reload + gap;
    if (!_buttons[play_button].hidden) { const CGFloat play = width(play_button); place(play_button, left, play); left += play + gap; }
    const CGFloat close = width(close_button);
    place(close_button, all.size.width - close - gap, close);
    const CGFloat room = std::max<CGFloat>(0, all.size.width - close - gap * 3 - left);
    _heading.frame = NSMakeRect(left + 6, 32, room, 20);
    _address.frame = NSMakeRect(left + 6, 13, room, 17);
    _footer.frame = NSMakeRect(20, 8, std::max<CGFloat>(0, all.size.width - 40), 18);
    _view.frame = NSMakeRect(0, foot, all.size.width, std::max<CGFloat>(0, all.size.height - bar - foot));
    _message.frame = NSMakeRect(40, foot + _view.frame.size.height / 2 - 40, std::max<CGFloat>(0, all.size.width - 80), 80);
}
- (void)status:(const char*)status { if (app.status != status) { app.status = status; send({"status", status}); } [self refresh]; }
- (void)error:(const std::string&)error { if (app.error != error) { app.error = error; send({"error", error}); } [self refresh]; }
- (void)loading:(bool)loading { if (app.loading != loading) { app.loading = loading; send({"loading", loading ? "1" : "0"}); } [self refresh]; }
- (void)url:(const std::string&)url {
    if (app.url == url) return;
    const bool video = playerUrl(url);
    if (video != app.video) app.focus = video ? play_button : std::min(app.focus, static_cast<int>(close_button));
    app.url = url; app.video = video;
    _address.stringValue = app.video ? @"" : ns(url);
    send({"url", url});
    [self refresh];
}
- (void)history {
    const bool back = _view.canGoBack, forward = _view.canGoForward;
    if (back == app.can_back && forward == app.can_forward) return;
    app.can_back = back; app.can_forward = forward;
    if (!back && app.focus == back_button) app.focus = reload_button;
    send({"history", back ? "1" : "0", forward ? "1" : "0"});
    [self refresh];
}

// ---- Navigation -----------------------------------------------------------------------------------
// A launchme.invalid document (the TV video player) comes from the launcher and is loaded under its own
// https URL, so the YouTube embed sees a real origin and referrer.
- (void)loadPage:(const std::string&)url {
    [self loading:true];
    const auto found = app.pages.find(url);
    if (found == app.pages.end()) { app.awaiting = url; send({"player", url}); return; }
    if (found->second.empty()) { [self error:text("unsupported")]; [self loading:false]; return; }
    [self url:url];
    _own = [_view loadHTMLString:ns(found->second) baseURL:[NSURL URLWithString:ns(url)]];
}
- (void)navigate:(const std::string&)url {
    NSURL* target = protocol::supportedUrl(url) ? [NSURL URLWithString:ns(url)] : nil;
    if (!target) { [self error:text("unsupported")]; return; }
    if (app.status == "failed") [self status:"ready"];
    [self loading:true]; [self url:url]; [self error:{}];
    if (playerUrl(url)) [self loadPage:url]; else _own = [_view loadRequest:[NSURLRequest requestWithURL:target]];
}
- (void)reload {
    if (app.url.empty()) return;
    if (app.status == "failed") [self status:"ready"];
    [self error:{}];
    if (playerUrl(app.url)) { [self loadPage:app.url]; return; }
    [self loading:true];
    // After a failed load the view has no address of its own: the one asked for again.
    _own = _view.URL ? [_view reload] : [_view loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:ns(app.url)]]];
}
- (void)evaluate:(const std::string&)script { [_view evaluateJavaScript:ns(script) completionHandler:nil]; }
- (void)scroll:(int)pixels {
    if (app.status != "ready") return;
    // Follow an inner scroll container (Steam uses these), then the document itself.
    [self evaluate:"(()=>{const d=" + std::to_string(std::clamp(pixels, -1600, 1600)) +
        ";let e=document.elementFromPoint(innerWidth/2,innerHeight/2);while(e&&e!==document.body){if(e.scrollHeight>e.clientHeight+1&&"
        "/auto|scroll/.test(getComputedStyle(e).overflowY)&&(d>0?e.scrollTop+e.clientHeight<e.scrollHeight-1:e.scrollTop>0)){e.scrollBy(0,d);return;}"
        "e=e.parentElement;}(document.scrollingElement||document.documentElement).scrollBy(0,d);})()"];
}
- (void)closeWindow:(bool)notify {
    if (app.closing) return;
    app.closing = true;
    if (notify) send({"closed"});
    [_window orderOut:nil];
    [_view stopLoading];
    // Its cookies and storage are written by WebKit's own processes: a moment for them.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ std::_Exit(0); });
}
- (void)press:(int)which {
    if (which == play_button) { if (app.video && app.status == "ready") [self evaluate:"if(typeof launchmeToggle==='function')launchmeToggle();"]; }
    else if (which == back_button) [_view goBack];
    else if (which == reload_button) [self reload];
    else [self closeWindow:true];
}
- (void)button:(const std::string&)which {
    const bool video = app.video && app.status == "ready";
    if (which == "previous") {
        if (video && (app.focus == close_button || app.focus == play_button)) app.focus = app.focus == close_button ? play_button : reload_button;
        else app.focus = std::max(app.can_back ? 0 : 1, app.focus - 1);
    } else if (which == "next") {
        if (video && (app.focus == reload_button || app.focus == play_button)) app.focus = app.focus == reload_button ? play_button : close_button;
        else app.focus = std::min(static_cast<int>(close_button), app.focus + 1);
    } else if (which == "accept") { [self press:app.focus]; return; }
    [self refresh];
}

// ---- The launcher's messages ----------------------------------------------------------------------
- (void)receive:(const std::vector<std::string>&)fields {
    const auto field = [&](size_t index) { return index < fields.size() ? fields[index] : std::string(); };
    const auto verb = field(0);
    if (verb == "text") { app.texts[field(1)] = field(2); [self refresh]; }
    else if (verb == "page") {
        app.pages[field(1)] = field(2);
        if (app.awaiting == field(1)) { app.awaiting.clear(); [self loadPage:field(1)]; }
    } else if (verb == "navigate") [self navigate:field(1)];
    else if (verb == "show" || verb == "raise") {
        if (verb == "show") { app.ready = true; [self status:"ready"]; }
        if (verb == "raise" || app.options.activate) { [NSApp activateIgnoringOtherApps:YES]; [_window makeKeyAndOrderFront:nil]; [_window makeFirstResponder:_view]; }
        else [_window orderFront:nil];
    } else if (verb == "back") [_view goBack];
    else if (verb == "forward") [_view goForward];
    else if (verb == "reload") [self reload];
    else if (verb == "close") [self closeWindow:false];
    else if (verb == "scroll") [self scroll:std::atoi(field(1).c_str())];
    else if (verb == "button") [self button:field(1)];
    else if (verb == "script") {
        const std::string number = field(1);
        [_view evaluateJavaScript:ns(field(2)) completionHandler:^(id value, NSError* failure) {
            if (failure) { send({"result", number, "0", ""}); return; }
            NSData* json = [NSJSONSerialization dataWithJSONObject:@[value ?: NSNull.null] options:NSJSONWritingFragmentsAllowed error:nil];
            std::string text = json ? std::string(static_cast<const char*>(json.bytes), json.length) : "[null]";
            send({"result", number, "1", text.substr(1, text.size() - 2)}); // Without the array around it.
        }];
    } else if (verb == "snapshot") {
        const std::string number = field(1), path = field(3);
        const auto save = [number, path](NSBitmapImageRep* bitmap) {
            NSData* png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            send({"snapshot", number, png && [png writeToFile:ns(path) atomically:YES] ? "1" : "0"});
        };
        if (field(2) == "window") {
            NSView* content = _window.contentView;
            NSBitmapImageRep* bitmap = [content bitmapImageRepForCachingDisplayInRect:content.bounds];
            [content cacheDisplayInRect:content.bounds toBitmapImageRep:bitmap];
            save(bitmap);
        } else [_view takeSnapshotWithConfiguration:nil completionHandler:^(NSImage* image, NSError* failure) {
            save(failure ? nil : [[NSBitmapImageRep alloc] initWithData:image.TIFFRepresentation]);
        }];
    }
}
- (void)readChannel {
    char chunk[65536];
    for (;;) {
        const ssize_t got = ::read(app.channel, chunk, sizeof(chunk));
        if (got < 0 && errno == EINTR) continue;
        if (got < 0 && errno == EAGAIN) break;
        if (got <= 0) { dispatch_source_cancel(_source); [self closeWindow:false]; return; } // The launcher is gone.
        app.input.append(chunk, static_cast<size_t>(got));
        if (app.input.size() > protocol::max_line) { [self closeWindow:false]; return; }
    }
    size_t start = 0;
    for (size_t end; !app.closing && (end = app.input.find('\n', start)) != std::string::npos; start = end + 1)
        [self receive:protocol::fields(std::string_view(app.input).substr(start, end - start))];
    app.input.erase(0, start);
}

// ---- WebKit ---------------------------------------------------------------------------------------
- (void)webView:(WKWebView*)view decidePolicyForNavigationAction:(WKNavigationAction*)action decisionHandler:(void (^)(WKNavigationActionPolicy))decide {
    (void)view;
    const auto url = utf8(action.request.URL.absoluteString);
    const bool main_frame = !action.targetFrame || action.targetFrame.mainFrame;
    if (!action.targetFrame) { // target=_blank and window.open: a link the user followed opens in this window.
        decide(WKNavigationActionPolicyCancel);
        if (action.navigationType == WKNavigationTypeLinkActivated && protocol::supportedUrl(url)) [self navigate:url];
        return;
    }
    if (action.shouldPerformDownload) { decide(WKNavigationActionPolicyCancel); [self error:text("downloads")]; return; }
    if (main_frame && playerUrl(url) && url != app.url) { decide(WKNavigationActionPolicyCancel); [self loadPage:url]; return; }
    NSString* scheme = action.request.URL.scheme.lowercaseString;
    // Frames and the page's own documents use these; other schemes (mailto:, steam:, ...) are not opened from here.
    if (![@[@"http", @"https", @"about", @"data", @"blob", @"javascript"] containsObject:scheme ?: @""]) {
        decide(WKNavigationActionPolicyCancel); [self error:text("unsupported")]; return;
    }
    decide(WKNavigationActionPolicyAllow);
}
- (void)webView:(WKWebView*)view decidePolicyForNavigationResponse:(WKNavigationResponse*)response decisionHandler:(void (^)(WKNavigationResponsePolicy))decide {
    (void)view;
    NSString* disposition = [response.response isKindOfClass:NSHTTPURLResponse.class] ? [(NSHTTPURLResponse*)response.response valueForHTTPHeaderField:@"Content-Disposition"] : nil;
    const bool attachment = [disposition.lowercaseString hasPrefix:@"attachment"];
    if (!response.forMainFrame || (response.canShowMIMEType && !attachment)) { decide(WKNavigationResponsePolicyAllow); return; }
    decide(WKNavigationResponsePolicyCancel);
    [self error:text("downloads")];
}
- (void)webView:(WKWebView*)view didStartProvisionalNavigation:(WKNavigation*)navigation { (void)view; (void)navigation; [self error:{}]; [self loading:true]; }
- (void)webView:(WKWebView*)view didCommitNavigation:(WKNavigation*)navigation {
    (void)navigation;
    if (view.URL && !playerUrl(app.url)) [self url:utf8(view.URL.absoluteString)];
    [self history];
}
- (void)webView:(WKWebView*)view didFinishNavigation:(WKNavigation*)navigation { (void)view; (void)navigation; [self loading:false]; [self history]; }
- (void)failed:(WKNavigation*)navigation error:(NSError*)failure {
    if (failure.code == NSURLErrorCancelled || (_own && navigation != _own && _view.loading)) return; // Replaced by the next one.
    if ([failure.domain isEqualToString:@"WebKitErrorDomain"] && failure.code == 102) { [self loading:false]; return; } // Refused above, and said there.
    [self error:text("load-failed")];
    [self loading:false];
}
- (void)webView:(WKWebView*)view didFailNavigation:(WKNavigation*)navigation withError:(NSError*)failure { (void)view; [self failed:navigation error:failure]; }
- (void)webView:(WKWebView*)view didFailProvisionalNavigation:(WKNavigation*)navigation withError:(NSError*)failure { (void)view; [self failed:navigation error:failure]; }
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)view { (void)view; [self error:text("crashed")]; [self loading:false]; [self status:"failed"]; }
- (WKWebView*)webView:(WKWebView*)view createWebViewWithConfiguration:(WKWebViewConfiguration*)configuration
    forNavigationAction:(WKNavigationAction*)action windowFeatures:(WKWindowFeatures*)features { (void)view; (void)configuration; (void)action; (void)features; return nil; }
// No page dialogs, no camera or microphone.
- (void)webView:(WKWebView*)view runJavaScriptAlertPanelWithMessage:(NSString*)message initiatedByFrame:(WKFrameInfo*)frame completionHandler:(void (^)(void))done { (void)view; (void)message; (void)frame; done(); }
- (void)webView:(WKWebView*)view runJavaScriptConfirmPanelWithMessage:(NSString*)message initiatedByFrame:(WKFrameInfo*)frame completionHandler:(void (^)(BOOL))done { (void)view; (void)message; (void)frame; done(NO); }
- (void)webView:(WKWebView*)view runJavaScriptTextInputPanelWithPrompt:(NSString*)prompt defaultText:(NSString*)text initiatedByFrame:(WKFrameInfo*)frame completionHandler:(void (^)(NSString*))done { (void)view; (void)prompt; (void)text; (void)frame; done(nil); }
- (void)webView:(WKWebView*)view requestMediaCapturePermissionForOrigin:(WKSecurityOrigin*)origin initiatedByFrame:(WKFrameInfo*)frame type:(WKMediaCaptureType)type
    decisionHandler:(void (^)(WKPermissionDecision))decide { (void)view; (void)origin; (void)frame; (void)type; decide(WKPermissionDecisionDeny); }
- (void)observeValueForKeyPath:(NSString*)path ofObject:(id)object change:(NSDictionary*)change context:(void*)context {
    (void)object; (void)change; (void)context;
    if ([path isEqualToString:@"title"]) {
        const auto title = utf8(_view.title);
        _heading.stringValue = ns(title); send({"title", title});
    } else if ([path isEqualToString:@"URL"]) { // Also history.pushState, which has no navigation events.
        if (_view.URL && !_view.loading && !playerUrl(app.url)) [self url:utf8(_view.URL.absoluteString)];
        [self history];
    } else [self history];
}

// ---- The window -------------------------------------------------------------------------------------
- (void)windowDidResize:(NSNotification*)note { (void)note; [self layout]; }
- (BOOL)windowShouldClose:(NSWindow*)window { (void)window; [self closeWindow:true]; return NO; }
- (void)windowDidBecomeKey:(NSNotification*)note { (void)note; if (!app.active) { app.active = true; send({"focus", "1"}); } }
- (void)windowDidResignKey:(NSNotification*)note { (void)note; if (app.active) { app.active = false; send({"focus", "0"}); } }
- (NSTextField*)label:(CGFloat)size weight:(NSFontWeight)weight alpha:(CGFloat)alpha {
    NSTextField* label = [NSTextField labelWithString:@""];
    label.font = [NSFont systemFontOfSize:size weight:weight];
    label.textColor = inkColour(alpha);
    label.lineBreakMode = NSLineBreakByTruncatingTail;
    return label;
}
- (void)applicationDidFinishLaunching:(NSNotification*)note {
    (void)note;
    const NSRect screen = NSScreen.mainScreen.visibleFrame;
    const CGFloat width = std::min<CGFloat>(app.options.width > 0 ? app.options.width : 1280, screen.size.width);
    const CGFloat height = std::min<CGFloat>(app.options.height > 0 ? app.options.height : 800, screen.size.height);
    const NSRect frame = app.options.maximize ? screen : NSMakeRect(NSMidX(screen) - width / 2, NSMidY(screen) - height / 2, width, height);
    _window = [[NSWindow alloc] initWithContentRect:frame
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView
        backing:NSBackingStoreBuffered defer:NO];
    _window.releasedWhenClosed = NO;
    _window.titlebarAppearsTransparent = YES;
    _window.titleVisibility = NSWindowTitleHidden;
    for (const auto kind : {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) [_window standardWindowButton:kind].hidden = YES;
    _window.appearance = [NSAppearance appearanceNamed:app.options.light ? NSAppearanceNameAqua : NSAppearanceNameDarkAqua];
    _window.backgroundColor = app.options.light ? [NSColor colorWithSRGBRed:244 / 255.0 green:244 / 255.0 blue:245 / 255.0 alpha:1] :
                                                  [NSColor colorWithSRGBRed:17 / 255.0 green:19 / 255.0 blue:24 / 255.0 alpha:1];
    _window.title = ns(app.options.title);
    _window.minSize = NSMakeSize(700, 450);
    // Over a launcher in full screen, on its own space.
    _window.collectionBehavior = NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorMoveToActiveSpace;
    if (app.options.maximize) _window.level = NSFloatingWindowLevel;
    _window.delegate = self;

    WKWebViewConfiguration* configuration = [[WKWebViewConfiguration alloc] init];
    if (@available(macOS 14.0, *)) { // A store of its own for each profile folder.
        unsigned char digest[CC_SHA256_DIGEST_LENGTH];
        CC_SHA256(app.options.profile.data(), static_cast<CC_LONG>(app.options.profile.size()), digest);
        configuration.websiteDataStore = [WKWebsiteDataStore dataStoreForIdentifier:[[NSUUID alloc] initWithUUIDBytes:digest]];
    }
    configuration.preferences.javaScriptCanOpenWindowsAutomatically = NO;
    configuration.mediaTypesRequiringUserActionForPlayback = app.options.low_memory ? WKAudiovisualMediaTypeAll : WKAudiovisualMediaTypeNone;
    _view = [[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration];
    _view.navigationDelegate = self; _view.UIDelegate = self;
    _view.allowsBackForwardNavigationGestures = YES;
    _view.underPageBackgroundColor = _window.backgroundColor;
    for (NSString* path in @[@"title", @"URL", @"canGoBack", @"canGoForward"]) [_view addObserver:self forKeyPath:path options:0 context:nil];

    _bar = [[Bar alloc] init];
    NSMutableArray* buttons = [NSMutableArray array];
    for (int i = 0; i < button_count; ++i) {
        Pill* pill = [[Pill alloc] init];
        pill.title = @"";
        pill.pressed = ^{ app.focus = i; [reader press:i]; [reader refresh]; };
        [buttons addObject:pill]; [_bar addSubview:pill];
    }
    _buttons = buttons;
    _heading = [self label:14 weight:NSFontWeightSemibold alpha:0.95];
    _address = [self label:12 weight:NSFontWeightRegular alpha:0.55];
    _footer = [self label:12 weight:NSFontWeightRegular alpha:0.55];
    _message = [self label:18 weight:NSFontWeightRegular alpha:0.8];
    _message.alignment = NSTextAlignmentCenter; _message.maximumNumberOfLines = 3; _message.lineBreakMode = NSLineBreakByWordWrapping;
    [_bar addSubview:_heading]; [_bar addSubview:_address];
    for (NSView* part in @[_view, _message, _footer, _bar]) [_window.contentView addSubview:part];
    [self refresh];

    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent*(NSEvent* event) {
        const bool command = (event.modifierFlags & NSEventModifierFlagCommand) != 0, option = (event.modifierFlags & NSEventModifierFlagOption) != 0;
        NSString* key = event.charactersIgnoringModifiers.lowercaseString;
        const bool full = reader.view.fullscreenState != WKFullscreenStateNotInFullscreen;
        if (event.keyCode == 53 && !full) { [reader closeWindow:true]; return nil; }                         // Escape
        if (event.keyCode == 96 || (command && [key isEqualToString:@"r"])) { [reader reload]; return nil; } // F5, ⌘R
        if (command && ([key isEqualToString:@"w"] || [key isEqualToString:@"q"])) { [reader closeWindow:true]; return nil; }
        if ((option || command) && event.keyCode == 123) { [reader.view goBack]; return nil; }
        if ((option || command) && event.keyCode == 124) { [reader.view goForward]; return nil; }
        // Editing works without a menu bar of our own.
        if (command) for (NSArray* pair in @[@[@"c", @"copy:"], @[@"v", @"paste:"], @[@"x", @"cut:"], @[@"a", @"selectAll:"], @[@"z", @"undo:"]])
            if ([key isEqualToString:pair[0]] && [NSApp sendAction:NSSelectorFromString(pair[1]) to:nil from:nil]) return nil;
        return event;
    }];
    NSOperatingSystemVersion system = NSProcessInfo.processInfo.operatingSystemVersion;
    send({"hello", std::to_string(getpid()), std::to_string(system.majorVersion) + "." + std::to_string(system.minorVersion)});
    send({"status", "starting"});
    _source = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, static_cast<uintptr_t>(app.channel), 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(_source, ^{ [reader readChannel]; });
    dispatch_resume(_source);
}
@end

static bool parse(int argc, char** argv, Options& options, bool& check) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        const auto value = [&](std::string& target) { if (i + 1 >= argc) return false; target = argv[++i]; return true; };
        const auto number = [&](int& target) { std::string text; if (!value(text)) return false; target = std::atoi(text.c_str()); return true; };
        if (argument == "--check") check = true;
        else if (argument == "--profile") { if (!value(options.profile)) return false; }
        else if (argument == "--title") { if (!value(options.title)) return false; }
        else if (argument == "--language") { if (!value(options.language)) return false; }
        else if (argument == "--parent") { if (!value(options.parent)) return false; }
        else if (argument == "--width") { if (!number(options.width)) return false; }
        else if (argument == "--height") { if (!number(options.height)) return false; }
        else if (argument == "--maximize") options.maximize = true;
        else if (argument == "--no-activate") options.activate = false;
        else if (argument == "--low-memory") options.low_memory = true;
        else if (argument == "--light") options.light = true;
        else return false;
    }
    return check || (!options.profile.empty() && std::filesystem::path(options.profile).is_absolute());
}

int main(int argc, char** argv) {
    bool check = false;
    if (!parse(argc, argv, app.options, check)) {
        std::fprintf(stderr, "usage: launchme-browser --profile <absolute dir> [options]  (driven by launchme)\n");
        return protocol::exit_usage;
    }
    if (check) return 0;
    std::signal(SIGPIPE, SIG_IGN);
    // The launcher's socket arrives as stdout: keep it off fd 1 (and out of WebKit's processes).
    struct stat channel_info{};
    if (fstat(STDOUT_FILENO, &channel_info) != 0 || !S_ISSOCK(channel_info.st_mode)) {
        std::fprintf(stderr, "launchme-browser: stdout must be the launcher's socket\n");
        return protocol::exit_usage;
    }
    app.channel = fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3);
    if (app.channel < 0 || dup2(STDERR_FILENO, STDOUT_FILENO) < 0) return protocol::exit_usage;
    fcntl(app.channel, F_SETFL, fcntl(app.channel, F_GETFL) | O_NONBLOCK);
    @autoreleasepool {
        if (!app.options.language.empty()) // What pages are asked for in (Accept-Language).
            [NSUserDefaults.standardUserDefaults setVolatileDomain:@{@"AppleLanguages": @[ns(app.options.language)]} forName:NSArgumentDomain];
        [NSApplication sharedApplication];
        NSApp.activationPolicy = NSApplicationActivationPolicyAccessory; // One icon in the Dock: the launcher's.
        reader = [[Reader alloc] init];
        NSApp.delegate = reader;
        [NSApp run];
    }
    return 0;
}
