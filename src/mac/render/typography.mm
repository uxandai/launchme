// Paragraphs on macOS, by Core Text: shaping, fallback fonts and line breaks are the system's; lines,
// alignment and the "…" of cut text follow what the Direct2D port expects of kernel.hpp.
#include "internal.hpp"

#include <cmath>
#include <map>
#include <mutex>
#include <set>

namespace lm_impeller {
namespace {
struct Attributed {
    CFMutableAttributedStringRef text = CFAttributedStringCreateMutable(nullptr, 0);
    ~Attributed() { CFRelease(text); }
};
CFStringRef const style_key = CFSTR("LaunchmeStyle");

double coreTextWeight(int weight) {
    // CSS weights as Core Text's -1..1 (NSFontWeight's values).
    static constexpr double steps[] = {-0.8, -0.6, -0.4, 0, 0.23, 0.3, 0.4, 0.56, 0.62};
    const double at = std::clamp((weight - 100) / 100.0, 0.0, 8.0);
    const int low = std::min(7, static_cast<int>(at));
    return steps[low] + (steps[low + 1] - steps[low]) * (at - low);
}

struct FontName {
    std::string family; float size; int weight; bool italic;
    auto operator<=>(const FontName&) const = default;
};
int os2Weight(CTFontRef font) {
    CFDataRef table = CTFontCopyTable(font, kCTFontTableOS2, kCTFontTableOptionNoOptions);
    if (!table) return 0;
    const auto* bytes = CFDataGetBytePtr(table);
    const int weight = CFDataGetLength(table) > 5 ? bytes[4] << 8 | bytes[5] : 0;
    CFRelease(table);
    return weight;
}

// The face of a family whose own weight is the nearest: Core Text takes a Thin one for an ExtraLight when both are installed.
CTFontRef lightFace(NSString* family, const TextStyle& style) {
    CTFontDescriptorRef any = CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)@{(id)kCTFontFamilyNameAttribute: family});
    CFArrayRef faces = CTFontDescriptorCreateMatchingFontDescriptors(any, nullptr);
    CFRelease(any);
    CTFontRef best = nullptr;
    int nearest = 1000;
    for (CFIndex i = 0; faces && i < CFArrayGetCount(faces); ++i) {
        CTFontRef face = CTFontCreateWithFontDescriptor(static_cast<CTFontDescriptorRef>(CFArrayGetValueAtIndex(faces, i)), style.size, nullptr);
        const int away = std::abs(os2Weight(face) - style.weight);
        const bool slanted = CTFontGetSymbolicTraits(face) & kCTFontTraitItalic;
        if (slanted == style.italic && away < nearest) { std::swap(best, face); nearest = away; }
        if (face) CFRelease(face);
    }
    if (faces) CFRelease(faces);
    return best;
}

// Fonts by what was asked for (kept: a launcher uses a few dozen).
CTFontRef fontFor(const TextStyle& style) {
    static std::mutex mutex;
    static std::map<FontName, CTFontRef> fonts;
    std::lock_guard lock(mutex);
    CTFontRef& slot = fonts[{style.family, style.size, style.weight, style.italic}];
    if (slot) return slot;
    NSDictionary* traits = @{(id)kCTFontWeightTrait: @(coreTextWeight(style.weight)), (id)kCTFontSlantTrait: @(style.italic ? 0.07 : 0.0)};
    NSDictionary* attributes = @{(id)kCTFontFamilyNameAttribute: @(style.family.c_str()), (id)kCTFontTraitsAttribute: traits};
    CTFontDescriptorRef descriptor = nullptr;
    if (style.family == "System Font") { // San Francisco is not to be had by name, only as the interface's font.
        CTFontRef system = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, style.size, nullptr);
        CTFontDescriptorRef plain = CTFontCopyFontDescriptor(system);
        descriptor = CTFontDescriptorCreateCopyWithAttributes(plain, (__bridge CFDictionaryRef)@{(id)kCTFontTraitsAttribute: traits});
        CFRelease(plain);
        CFRelease(system);
    } else descriptor = CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)attributes);
    slot = CTFontCreateWithFontDescriptor(descriptor, style.size, nullptr);
    CFRelease(descriptor);
    if (style.weight < 300 && style.family != "System Font" && os2Weight(slot) != style.weight)
        if (CTFontRef face = lightFace(@(style.family.c_str()), style)) { CFRelease(slot); slot = face; }
    return slot;
}

bool blank(char16_t c) { return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == 0x2028 || c == 0x2029 || c == 0x3000; }

struct Builder {
    const ParagraphSpec& spec;
    ParagraphData& out;
    Attributed attributed;
    std::vector<CTFontRef> fonts;          // By style.
    std::vector<std::pair<size_t, size_t>> ends; // Where each run of a style ends, and the style.

    size_t styleAt(size_t unit) const {
        for (const auto& [end, style] : ends) if (unit < end) return style;
        return ends.empty() ? 0 : ends.back().second;
    }

    void text() {
        for (const auto& run : spec.runs) {
            const size_t style = out.inks.size();
            out.inks.push_back(run.style.ink);
            CTFontRef font = fontFor(run.style);
            fonts.push_back(font);
            NSString* piece = [[NSString alloc] initWithBytes:run.utf8.data() length:run.utf8.size() encoding:NSUTF8StringEncoding];
            if (!piece.length) continue;
            NSMutableDictionary* attributes = [@{(id)kCTFontAttributeName: (__bridge id)font, (__bridge NSString*)style_key: @(style)} mutableCopy];
            if (!run.style.locale.empty()) attributes[(id)kCTLanguageAttributeName] = @(run.style.locale.c_str());
            if (run.style.spacing != 0) attributes[(id)kCTKernAttributeName] = @(run.style.spacing);
            if (run.style.underline) attributes[@"LaunchmeUnderline"] = @YES;
            CFAttributedStringRef styled = CFAttributedStringCreate(nullptr, (__bridge CFStringRef)piece, (__bridge CFDictionaryRef)attributes);
            CFAttributedStringReplaceAttributedString(attributed.text, CFRangeMake(CFAttributedStringGetLength(attributed.text), 0), styled);
            CFRelease(styled);
            const size_t at = out.text.size();
            out.text.resize(at + piece.length);
            [piece getCharacters:reinterpret_cast<unichar*>(out.text.data() + at) range:NSMakeRange(0, piece.length)];
            ends.push_back({out.text.size(), style});
        }
    }

    // The lines' heights come from the fonts asked for, not from a fallback font of one character.
    void metrics(size_t first, size_t last, float& ascent, float& descent) const {
        ascent = descent = 0;
        size_t from = 0;
        for (const auto& [end, style] : ends) {
            if ((from < last && end > first) || (first == last && first >= from && first <= end)) {
                const float half = static_cast<float>(CTFontGetLeading(fonts[style])) * 0.5f;
                ascent = std::max(ascent, static_cast<float>(CTFontGetAscent(fonts[style])) + half);
                descent = std::max(descent, static_cast<float>(CTFontGetDescent(fonts[style])) + half);
            }
            from = end;
        }
        if (ascent == 0 && !fonts.empty()) {
            ascent = static_cast<float>(CTFontGetAscent(fonts[0]));
            descent = static_cast<float>(CTFontGetDescent(fonts[0]));
        }
    }

    CTLineRef sign(size_t unit) const {
        const size_t style = styleAt(unit ? unit - 1 : 0);
        NSDictionary* attributes = @{(id)kCTFontAttributeName: (__bridge id)fonts[style], (__bridge NSString*)style_key: @(style)};
        CFAttributedStringRef dots = CFAttributedStringCreate(nullptr, CFSTR("…"), (__bridge CFDictionaryRef)attributes);
        CTLineRef line = CTLineCreateWithAttributedString(dots);
        CFRelease(dots);
        return line;
    }

    // One line: text [first, end) and the newline after it up to `next`.
    void line(CTLineRef made, size_t first, size_t end, size_t next, bool hard, bool last, float& top) {
        size_t kept = end;
        while (kept > first && blank(out.text[kept - 1])) --kept;
        double trailing = CTLineGetTrailingWhitespaceWidth(made);
        double width = CTLineGetTypographicBounds(made, nullptr, nullptr, nullptr) - trailing;
        if (spec.align == TextAlign::justify && !hard && !last && width > 0) {
            if (CTLineRef even = CTLineCreateJustifiedLine(made, 1, spec.width)) { CFRelease(made); made = even; width = spec.width; }
        }
        TextLine item;
        auto& info = item.info;
        metrics(first, std::max(end, first), info.ascent, info.descent);
        info.start = first;
        info.end = end;
        info.end_excluding_whitespace = kept;
        info.end_including_newline = next;
        info.width = static_cast<float>(std::max(0.0, width));
        info.height = info.ascent + info.descent;
        info.left = spec.align == TextAlign::right ? spec.width - info.width : spec.align == TextAlign::center ? (spec.width - info.width) * 0.5f : 0;
        info.baseline = top + info.ascent;
        info.hard_break = hard;
        item.top = top;
        item.x = info.left;
        item.line = made;
        out.longest = std::max(out.longest, info.width);
        for (id object in (__bridge NSArray*)CTLineGetGlyphRuns(made)) {
            CTRunRef run = (__bridge CTRunRef)object;
            const CFIndex count = CTRunGetGlyphCount(run);
            if (!count) continue;
            NSDictionary* attributes = (__bridge NSDictionary*)CTRunGetAttributes(run);
            GlyphRun glyphs;
            glyphs.style = [attributes[(__bridge NSString*)style_key] unsignedLongValue];
            glyphs.font = static_cast<CTFontRef>(CFRetain((__bridge CFTypeRef)attributes[(id)kCTFontAttributeName]));
            glyphs.color = (CTFontGetSymbolicTraits(glyphs.font) & kCTFontTraitColorGlyphs) != 0;
            glyphs.glyphs.resize(count);
            std::vector<CGPoint> at(count);
            CTRunGetGlyphs(run, CFRangeMake(0, 0), glyphs.glyphs.data());
            CTRunGetPositions(run, CFRangeMake(0, 0), at.data());
            for (const CGPoint& p : at) glyphs.at.push_back({item.x + static_cast<float>(p.x), info.baseline - static_cast<float>(p.y)});
            if (attributes[@"LaunchmeUnderline"]) {
                const float left = glyphs.at.front().x, across = static_cast<float>(CTRunGetTypographicBounds(run, CFRangeMake(0, 0), nullptr, nullptr, nullptr));
                const float thick = std::max(1.0f, static_cast<float>(CTFontGetUnderlineThickness(glyphs.font)));
                out.rules.push_back({Rect::XYWH(left, info.baseline - static_cast<float>(CTFontGetUnderlinePosition(glyphs.font)) - thick * 0.5f, across, thick), glyphs.style});
            }
            out.runs.push_back(std::move(glyphs));
        }
        top += info.height;
        out.lines.push_back(item);
    }

    void build() {
        text();
        const auto& all = out.text;
        CTTypesetterRef setter = CTTypesetterCreateWithAttributedString(attributed.text);
        float top = 0;
        size_t at = 0;
        const bool one_line_each = spec.ellipsis && !spec.max_lines; // Every line cut by itself.
        bool more = true;
        while (more) {
            size_t end = at;
            while (end < all.size() && all[end] != u'\n' && all[end] != 0x2028 && all[end] != 0x2029) ++end;
            const bool newline = end < all.size();
            const size_t next = end + (newline ? 1 : 0);
            size_t shown = end;
            if (shown > at && all[shown - 1] == u'\r') --shown;
            more = newline;
            if (shown == at) {
                Attributed nothing;
                line(CTLineCreateWithAttributedString(nothing.text), at, at, next, newline, !newline, top);
                if (spec.max_lines && out.lines.size() >= spec.max_lines) break;
                at = next;
                continue;
            }
            for (size_t first = at; first < shown;) {
                const bool final = spec.max_lines && out.lines.size() + 1 >= spec.max_lines;
                size_t count = shown - first;
                if (!one_line_each && !(final && spec.ellipsis))
                    count = std::clamp<size_t>(CTTypesetterSuggestLineBreak(setter, first, spec.width + 0.01), 1, shown - first);
                CTLineRef made = CTTypesetterCreateLine(setter, CFRangeMake(first, count));
                const double width = CTLineGetTypographicBounds(made, nullptr, nullptr, nullptr) - CTLineGetTrailingWhitespaceWidth(made);
                const bool cut = spec.ellipsis && (final || one_line_each) && width > spec.width + 0.01;
                size_t last = first + count;
                if (cut) {
                    CTLineRef dots = sign(last);
                    if (CTLineRef shorter = CTLineCreateTruncatedLine(made, spec.width, kCTLineTruncationEnd, dots)) {
                        CFRelease(made);
                        made = shorter;
                        last = shownEnd(made, first, last);
                    }
                    CFRelease(dots);
                }
                const bool ends_here = first + count >= shown;
                line(made, first, last, ends_here ? (cut ? last : next) : last, ends_here && newline, ends_here, top);
                first += count;
                if (final) { more = false; break; }
            }
            at = next;
        }
        CFRelease(setter);
        out.height = top;
    }

    // The end of the text a cut line still shows.
    static size_t shownEnd(CTLineRef made, size_t first, size_t last) {
        size_t end = first;
        NSArray* runs = (__bridge NSArray*)CTLineGetGlyphRuns(made);
        for (NSUInteger i = 0; i + 1 < runs.count; ++i) { // The sign is the last run.
            const CFRange range = CTRunGetStringRange((__bridge CTRunRef)runs[i]);
            end = std::max(end, static_cast<size_t>(range.location + range.length));
        }
        return std::min(end, last);
    }
};
} // namespace

ParagraphData::~ParagraphData() {
    for (auto& run : runs) CFRelease(run.font);
    for (auto& line : lines) if (line.line) CFRelease(line.line);
}

ImpellerTypographyContext typography() { return nullptr; }

bool registerFontFile(const char* path) {
    static std::mutex mutex;
    static std::set<std::string> known;
    std::lock_guard lock(mutex);
    if (!known.insert(path).second) return true;
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:@(path)];
        return CTFontManagerRegisterFontsForURL((__bridge CFURLRef)url, kCTFontManagerScopeProcess, nullptr);
    }
}

TextParagraph::TextParagraph(const ParagraphSpec& spec) {
    if (spec.runs.empty()) return;
    @autoreleasepool {
        auto data = std::make_shared<ParagraphData>();
        Builder{spec, *data, {}, {}, {}}.build();
        paragraph_ = new ImpellerParagraph_{std::move(data)};
    }
}
TextParagraph::~TextParagraph() { delete paragraph_; }

float TextParagraph::height() const { return paragraph_ ? paragraph_->data->height : 0; }
float TextParagraph::longestLine() const { return paragraph_ ? paragraph_->data->longest : 0; }

std::vector<LineInfo> TextParagraph::lines() const {
    std::vector<LineInfo> result;
    if (paragraph_) for (const auto& line : paragraph_->data->lines) result.push_back(line.info);
    return result;
}

bool TextParagraph::glyphAt(size_t unit, GlyphBox& box) const {
    if (!paragraph_) return false;
    const auto& data = *paragraph_->data;
    for (const auto& line : data.lines) {
        if (unit < line.info.start || unit >= std::max(line.info.end, line.info.end_including_newline)) continue;
        // The whole character the unit belongs to.
        size_t begin = unit, end = unit + 1;
        const auto low = [&](size_t i) { return i < data.text.size() && data.text[i] >= 0xDC00 && data.text[i] < 0xE000; };
        if (low(begin) && begin > line.info.start) --begin;
        if (low(end)) ++end;
        const float a = static_cast<float>(CTLineGetOffsetForStringIndex(line.line, begin, nullptr));
        const float b = unit >= line.info.end ? a : static_cast<float>(CTLineGetOffsetForStringIndex(line.line, end, nullptr));
        box.bounds = Rect::LTRB(line.x + std::min(a, b), line.top, line.x + std::max(a, b), line.top + line.info.height);
        box.begin = begin;
        box.end = end;
        box.ellipsis = false;
        return true;
    }
    return false;
}

void TextParagraph::draw(Canvas& canvas, Point origin) const { canvas.drawParagraph(paragraph_, origin); }
} // namespace lm_impeller
