// A PDF's pages as pictures on macOS, by Core Graphics.
#include "../platform/pdf_pages.hpp"
#include "../artwork/image_codec.hpp"

#include <CoreGraphics/CoreGraphics.h>

#include <algorithm>
#include <cmath>

namespace pdf_pages {
namespace {
CGPDFDocumentRef open(const std::filesystem::path& file) {
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(file.c_str()), static_cast<CFIndex>(file.string().size()), false);
    if (!url) return nullptr;
    CGPDFDocumentRef document = CGPDFDocumentCreateWithURL(url);
    CFRelease(url);
    if (document && CGPDFDocumentIsEncrypted(document) && !CGPDFDocumentUnlockWithPassword(document, "")) { CGPDFDocumentRelease(document); return nullptr; }
    return document;
}

Page draw(CGPDFDocumentRef document, int index, uint32_t width) {
    Page result;
    if (!document) { result.error = L"The document cannot be read"; return result; }
    result.count = static_cast<int>(CGPDFDocumentGetNumberOfPages(document));
    CGPDFPageRef page = index >= 0 && index < result.count ? CGPDFDocumentGetPage(document, static_cast<size_t>(index) + 1) : nullptr;
    if (!page || !width || width > 8192) { result.error = L"No such page"; return result; }
    CGRect box = CGPDFPageGetBoxRect(page, kCGPDFCropBox);
    if (CGPDFPageGetRotationAngle(page) % 180) std::swap(box.size.width, box.size.height);
    if (box.size.width <= 0 || box.size.height <= 0) { result.error = L"An empty page"; return result; }
    const double height = std::min(16384.0, std::ceil(box.size.height * width / box.size.width));
    image_codec::Image image;
    image.width = width;
    image.height = static_cast<uint32_t>(height);
    image.pixels.assign(static_cast<size_t>(image.width) * image.height * 4, 255);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef context = CGBitmapContextCreate(image.pixels.data(), image.width, image.height, 8, static_cast<size_t>(image.width) * 4, space,
                                                 static_cast<uint32_t>(kCGImageAlphaPremultipliedFirst) | static_cast<uint32_t>(kCGBitmapByteOrder32Little));
    CGColorSpaceRelease(space);
    if (!context) { result.error = L"Not enough memory"; return result; }
    CGContextSetInterpolationQuality(context, kCGInterpolationHigh);
    // The transform only ever shrinks a page: the scale to `width` comes first.
    const double scale = width / box.size.width;
    CGContextScaleCTM(context, scale, scale);
    CGContextConcatCTM(context, CGPDFPageGetDrawingTransform(page, kCGPDFCropBox, CGRectMake(0, 0, box.size.width, box.size.height), 0, true));
    CGContextDrawPDFPage(context, page);
    CGContextRelease(context);
    result.png = image_codec::encodePng(image);
    if (result.png.empty()) result.error = L"The page could not be encoded";
    return result;
}
} // namespace

bool available() { return true; }
Page render(const std::filesystem::path& file, int index, uint32_t width) {
    CGPDFDocumentRef document = open(file);
    Page page = draw(document, index, width);
    CGPDFDocumentRelease(document);
    return page;
}
void render(const std::filesystem::path& file, const std::vector<int>& indices, uint32_t width, const std::function<bool(int, Page)>& deliver) {
    CGPDFDocumentRef document = open(file);
    for (const int index : indices) if (!deliver(index, draw(document, index, width))) break;
    CGPDFDocumentRelease(document);
}
} // namespace pdf_pages
