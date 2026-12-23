// macOS side of achievement_card.hpp: a glass panel that takes no focus, in every space and over full-screen games.
// Its movement is the Windows card's (ui/achievement_toast_view.hpp), drawn here frame by frame.
#include "../platform/achievement_card.hpp"
#include "../platform/text_encoding.hpp"
#include "../ui/achievement_toast_view.hpp"

#import <AppKit/AppKit.h>

#include <deque>

namespace achievement_card {
namespace {
using namespace achievement_toast;

struct Look { Card card; NSImage* picture = nil; }; // The picture belongs to the view.

NSString* text(const std::wstring& value) { return [NSString stringWithUTF8String:text_encoding::utf8Lenient(value).c_str()]; }
NSRect rect(const Box& box) { return NSMakeRect(box.left, box.top, box.right - box.left, box.bottom - box.top); }
NSBezierPath* rounded(NSRect box, CGFloat corner, bool square) {
    const CGFloat r = square ? 0 : corner;
    return [NSBezierPath bezierPathWithRoundedRect:box xRadius:r yRadius:r];
}
NSColor* gold(CGFloat alpha) { return [NSColor colorWithSRGBRed:0.98 green:0.80 blue:0.34 alpha:alpha]; }

void write(const std::wstring& words, CGFloat x, CGFloat y, CGFloat width, NSFont* font, NSColor* colour, bool trailing = false) {
    NSMutableParagraphStyle* style = [[[NSMutableParagraphStyle alloc] init] autorelease];
    style.lineBreakMode = NSLineBreakByTruncatingTail;
    style.alignment = trailing ? NSTextAlignmentRight : NSTextAlignmentLeft;
    const CGFloat height = std::ceil(font.ascender - font.descender + font.leading);
    [text(words) drawInRect:NSMakeRect(x, y - height / 2, width, height + 1)
             withAttributes:@{NSFontAttributeName: font, NSForegroundColorAttributeName: colour, NSParagraphStyleAttributeName: style}];
}

// A cup with two handles on a stem and a base, as Renderer::drawTrophy.
void cup(NSPoint at, CGFloat size, NSColor* ink) {
    [ink set];
    const auto box = [&](CGFloat l, CGFloat t, CGFloat r, CGFloat b) { return NSMakeRect(at.x + l * size, at.y + t * size, (r - l) * size, (b - t) * size); };
    NSBezierPath* bowl = [NSBezierPath bezierPath];
    [bowl moveToPoint:NSMakePoint(at.x - 6 * size, at.y - 8 * size)];
    [bowl lineToPoint:NSMakePoint(at.x + 6 * size, at.y - 8 * size)];
    [bowl lineToPoint:NSMakePoint(at.x + 6 * size, at.y - 3 * size)];
    [bowl appendBezierPathWithArcWithCenter:NSMakePoint(at.x, at.y - 3 * size) radius:6 * size startAngle:0 endAngle:180 clockwise:NO];
    [bowl closePath];
    [bowl fill];
    for (const CGFloat side : {-7.0, 7.0}) {
        NSBezierPath* handle = [NSBezierPath bezierPathWithOvalInRect:box(side - 2.6, -7.5, side + 2.6, -1.5)];
        handle.lineWidth = 1.5 * size;
        [handle stroke];
    }
    NSRectFill(box(-1.2, 2, 1.2, 6));
    [[NSBezierPath bezierPathWithRoundedRect:box(-5, 5.5, 5, 8.5) xRadius:1.2 * size yRadius:1.2 * size] fill];
}

// Everything but the glass; the context is flipped, its origin the window's top left.
void paint(const Look& look, const Pose& pose) {
    const Card& card = look.card;
    const auto at = cardBox(static_cast<Place>(card.place), pose);
    const NSRect box = rect(at);
    const CGFloat alpha = pose.seen;
    const auto light = [&](CGFloat strength) { return card.rare ? [NSColor colorWithSRGBRed:1 green:0.87 blue:0.5 alpha:strength * alpha] : [NSColor colorWithWhite:1 alpha:strength * alpha]; };
    NSColor* const accent = card.rare || !card.accent ? gold(1) : [NSColor colorWithSRGBRed:((card.accent >> 16) & 255) / 255.0 green:((card.accent >> 8) & 255) / 255.0
                                                                                      blue:(card.accent & 255) / 255.0 alpha:1];
    NSBezierPath* const shape = rounded(box, radius, card.square);
    [[NSColor colorWithSRGBRed:0.07 green:0.075 blue:0.09 alpha:0.5 * alpha] set];
    [shape fill];
    [NSGraphicsContext saveGraphicsState];
    [shape addClip];
    NSGradient* sheen = [[[NSGradient alloc] initWithStartingColor:light(card.rare ? 0.14 : 0.07) endingColor:light(0)] autorelease];
    [sheen drawInRect:NSMakeRect(box.origin.x, box.origin.y, box.size.width, box.size.height / 2) angle:90];
    if (pose.sweep >= 0) {
        const CGFloat middle = at.left - 90 + (at.right - at.left + 180) * pose.sweep, fade = std::min(1.0f, std::min(pose.sweep, 1 - pose.sweep) * 5);
        NSGradient* band = [[[NSGradient alloc] initWithColors:@[light(0), light((card.rare ? 0.34 : 0.2) * fade), light(0)]] autorelease];
        [band drawFromPoint:NSMakePoint(middle - 62, at.top + 30) toPoint:NSMakePoint(middle + 62, at.top + 66) options:0];
    }
    [NSGraphicsContext restoreGraphicsState];
    NSBezierPath* rim = rounded(NSInsetRect(box, 0.5, 0.5), radius - 0.5, card.square);
    rim.lineWidth = card.rare ? 1.5 : 1;
    [(card.rare ? gold(0.62 * alpha) : [NSColor colorWithWhite:1 alpha:0.14 * alpha]) set];
    [rim stroke];

    const NSRect tile = rect(iconBox(at, pose));
    const NSPoint centre = NSMakePoint(NSMidX(tile), NSMidY(tile));
    if (pose.ring >= 0) {
        const CGFloat out = 4 + 24 * easeOut(pose.ring), fade = 1 - pose.ring;
        NSBezierPath* ring = rounded(NSInsetRect(tile, -out, -out), icon_radius + out, card.square);
        ring.lineWidth = 0.8 + 2.4 * fade;
        [light(0.6 * fade * fade) set];
        [ring stroke];
    }
    if (look.picture) {
        // Whole, in its own shape: some stores' pictures are not square.
        const NSSize size = look.picture.size;
        const CGFloat fit = std::min(tile.size.width / std::max<CGFloat>(1, size.width), tile.size.height / std::max<CGFloat>(1, size.height));
        const NSRect inside = NSMakeRect(centre.x - size.width * fit / 2, centre.y - size.height * fit / 2, size.width * fit, size.height * fit);
        [NSGraphicsContext saveGraphicsState];
        [rounded(inside, icon_radius, card.square) addClip];
        [look.picture drawInRect:inside fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:alpha respectFlipped:YES
                           hints:@{NSImageHintInterpolation: @(NSImageInterpolationHigh)}];
        [NSGraphicsContext restoreGraphicsState];
        NSBezierPath* edge = rounded(inside, icon_radius, card.square);
        edge.lineWidth = card.rare ? 2 : 1;
        [(card.rare ? gold(0.9 * alpha) : [NSColor colorWithWhite:1 alpha:0.12 * alpha]) set];
        [edge stroke];
    } else {
        [(card.rare ? gold(0.2 * alpha) : [NSColor colorWithWhite:1 alpha:0.1 * alpha]) set];
        [rounded(tile, icon_radius, card.square) fill];
        cup(centre, 1.9 * tile.size.width / icon, gold(alpha));
    }
    if (pose.spark >= 0)
        for (int i = 0; i < spark_count; ++i) {
            const auto spark = sparkAt(i, pose.spark);
            if (spark.alpha <= 0.01f) continue;
            const CGFloat x = centre.x + spark.x, y = centre.y + spark.y, thin = spark.size * 0.24f;
            [[NSColor colorWithSRGBRed:1 green:0.9 blue:0.6 alpha:spark.alpha * alpha] set];
            [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x - spark.size, y - thin, spark.size * 2, thin * 2)] fill];
            [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x - thin, y - spark.size, thin * 2, spark.size * 2)] fill];
        }
    if (pose.words <= 0) return;
    const CGFloat left = at.left + icon_pad + icon + 16, width = at.left + card_width - 20 - left, middle = at.top + card_height / 2;
    const bool described = !card.description.empty();
    [NSGraphicsContext saveGraphicsState];
    NSRectClip(NSMakeRect(at.left, at.top, std::max(0.0f, at.right - 8 - at.left), card_height));
    const auto ink = [&](int line, NSColor* colour, CGFloat strength) { return [colour colorWithAlphaComponent:strength * pose.line(line) * alpha]; };
    const auto start = [&](int line) { return left + 10 * (1 - easeOut(pose.line(line))); };
    NSFont* const heading = [NSFont systemFontOfSize:12.5 weight:NSFontWeightSemibold];
    NSFont* const body = [NSFont systemFontOfSize:12.5];
    const CGFloat top = middle + (described ? line_heading : -13);
    const CGFloat note = card.note.empty() ? 0 : std::min<CGFloat>(140, std::ceil([text(card.note) sizeWithAttributes:@{NSFontAttributeName: body}].width) + 2);
    write(card.heading, start(0), top, width - (note > 0 ? note + 12 : 0), heading, ink(0, accent, 1));
    if (note > 0) write(card.note, left + width - note, top, note, body, ink(0, NSColor.whiteColor, 0.68), true);
    write(card.name, start(1), middle + (described ? line_name : 11), width, [NSFont systemFontOfSize:16 weight:NSFontWeightSemibold], ink(1, NSColor.whiteColor, 0.98));
    if (described) write(card.description, start(2), middle + line_description, width, body, ink(2, NSColor.whiteColor, 0.72));
    [NSGraphicsContext restoreGraphicsState];
}

NSImage* decoded(const Card& card) {
    if (!card.icon || card.icon->empty()) return nil;
    NSImage* image = [[[NSImage alloc] initWithData:[NSData dataWithBytes:card.icon->data() length:card.icon->size()]] autorelease];
    return image.size.width > 0 && image.size.height > 0 ? image : nil;
}

std::deque<Card> waiting;
bool showing = false;
void next();
}
}

@interface LaunchmeCardPanel : NSPanel
@end
@implementation LaunchmeCardPanel
- (BOOL)canBecomeKeyWindow { return NO; }
- (BOOL)canBecomeMainWindow { return NO; }
@end

@interface LaunchmeCardView : NSView {
@public
    achievement_card::Look look;
    achievement_toast::Pose pose;
}
@end
@implementation LaunchmeCardView
- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return NO; }
- (void)drawRect:(NSRect)dirty { (void)dirty; achievement_card::paint(look, pose); }
- (void)dealloc { [look.picture release]; [super dealloc]; }
@end

namespace achievement_card {
namespace {
void present(const Card& card) {
    const auto place = static_cast<Place>(card.place);
    const NSRect room = (NSScreen.mainScreen ?: NSScreen.screens.firstObject).frame; // The screen of the window in front.
    if (room.size.width <= 0) { waiting.clear(); return; }
    const auto corner = windowAt(place, static_cast<float>(room.size.width), static_cast<float>(room.size.height), 1);
    const NSRect frame = NSMakeRect(NSMinX(room) + corner.x, NSMaxY(room) - corner.y - window_height, window_width, window_height);

    LaunchmeCardPanel* panel = [[LaunchmeCardPanel alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                                                      backing:NSBackingStoreBuffered defer:NO];
    panel.releasedWhenClosed = NO;
    panel.level = NSStatusWindowLevel;
    panel.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorStationary |
                               NSWindowCollectionBehaviorIgnoresCycle;
    panel.hidesOnDeactivate = NO;
    panel.ignoresMouseEvents = YES;
    panel.opaque = NO;
    panel.backgroundColor = NSColor.clearColor;
    panel.hasShadow = NO; // It would keep the first frame's outline.
    panel.appearance = [NSAppearance appearanceNamed:NSAppearanceNameVibrantDark];

    NSView* content = panel.contentView;
    content.wantsLayer = YES;
    NSVisualEffectView* glass = [[[NSVisualEffectView alloc] initWithFrame:NSZeroRect] autorelease];
    glass.material = NSVisualEffectMaterialHUDWindow;
    glass.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    glass.state = NSVisualEffectStateActive;
    glass.wantsLayer = YES;
    glass.layer.cornerRadius = card.square ? 0 : radius;
    glass.layer.masksToBounds = YES;
    [content addSubview:glass];
    LaunchmeCardView* face = [[[LaunchmeCardView alloc] initWithFrame:content.bounds] autorelease];
    face->look.card = card;
    face->look.picture = [decoded(card) retain];
    [content addSubview:face];

    const auto stand = [](LaunchmeCardView* view, NSVisualEffectView* pane, const Pose& pose) {
        const NSRect box = rect(cardBox(static_cast<Place>(view->look.card.place), pose));
        pane.frame = NSMakeRect(box.origin.x, window_height - NSMaxY(box), box.size.width, box.size.height); // Not flipped.
        pane.alphaValue = pose.seen;
        view->pose = pose;
        view.needsDisplay = YES;
    };
    const bool rare = card.rare, calm = card.calm;
    stand(face, glass, *poseAt(0, rare, calm));
    showing = true;
    [panel orderFrontRegardless];
    if (card.shown) card.shown();
    const NSTimeInterval began = NSProcessInfo.processInfo.systemUptime;
    __block bool resting = false;
    NSTimer* timer = [NSTimer timerWithTimeInterval:1.0 / 60 repeats:YES block:^(NSTimer* tick) {
        const auto elapsed = static_cast<uint64_t>((NSProcessInfo.processInfo.systemUptime - began) * 1000);
        if (const auto pose = poseAt(elapsed, rare, calm)) {
            const bool moves = moving(elapsed, rare, calm);
            if (moves || !resting) stand(face, glass, *pose); // The resting pose is drawn once.
            resting = !moves;
            return;
        }
        [tick invalidate];
        [panel orderOut:nil];
        [panel close];
        [panel release];
        showing = false;
        next();
    }];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
}

void next() {
    if (showing || waiting.empty()) return;
    const Card card = std::move(waiting.front());
    waiting.pop_front();
    @autoreleasepool { present(card); }
}
}

bool show(const Card& card) {
    if (![NSThread isMainThread] || !NSApp) return false;
    waiting.push_back(card);
    next();
    return true;
}
}
