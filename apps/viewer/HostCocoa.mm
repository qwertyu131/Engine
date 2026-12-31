// The viewer on macOS (Host.h): main, and the --compare window painted with Core Graphics.
#include "Host.h"

#include "MetalValidation.h"

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

#include <algorithm>
#include <cmath>

namespace eng::viewer {

namespace {

void fill(CGContextRef context, CGRect rect, double grey) {
    CGColorRef colour = CGColorCreateSRGB(grey, grey, grey, 1.0);
    CGContextSetFillColorWithColor(context, colour);
    CGContextFillRect(context, rect);
    CGColorRelease(colour);
}

// `image` as large as it fits into the middle of `rect`. Its alpha is ignored.
void drawFitted(CGContextRef context, const golden::Image& image, CGRect rect, CGColorSpaceRef colours) {
    const size_t width = static_cast<size_t>(image.width), height = static_cast<size_t>(image.height);
    CGDataProviderRef bytes = CGDataProviderCreateWithData(nullptr, image.rgba8.data(), image.rgba8.size(), nullptr); // no copy
    CGImageRef picture = CGImageCreate(width, height, 8, 32, width * 4, colours,
                                       static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipLast) | kCGBitmapByteOrder32Big, bytes,
                                       nullptr, true, kCGRenderingIntentDefault);
    const double scale = std::min(rect.size.width / image.width, rect.size.height / image.height);
    const double w = std::max(1.0, std::floor(image.width * scale)), h = std::max(1.0, std::floor(image.height * scale));
    CGContextDrawImage(context,
                       CGRectMake(rect.origin.x + std::floor((rect.size.width - w) / 2),
                                  rect.origin.y + std::floor((rect.size.height - h) / 2), w, h),
                       picture);
    CGImageRelease(picture);
    CGDataProviderRelease(bytes);
}

// The layer that shows the panes: above the CAMetalLayer of the window, which has no drawable without a swapchain.
CALayer* paneLayer(CALayer* parent) {
    NSString* const name = @"eng.Viewer.Panes";
    for (CALayer* layer in parent.sublayers) {
        if ([layer.name isEqualToString:name]) {
            return layer;
        }
    }
    CALayer* layer = [CALayer layer];
    layer.name = name;
    layer.opaque = YES;
    [parent addSublayer:layer];
    return layer;
}

} // namespace

std::tm localTime(std::time_t t) {
    std::tm tm{};
    localtime_r(&t, &tm);
    return tm;
}

// Nobody reads it: a process cannot look into the window of another one without a permission of the user.
void publishFrameCount(const platform::Window&, uint64_t) {}

void paintPanes(const platform::Window& window, const std::vector<Pane>& panes, const std::string& wide) {
    const auto [width, height] = window.size();
    if (width == 0 || height == 0 || panes.empty()) {
        return;
    }
    @autoreleasepool {
        CGColorSpaceRef colours = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef context = CGBitmapContextCreate(nullptr, width, height, 8, 0, colours,
                                                     static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipLast) | kCGBitmapByteOrder32Big);
        if (context) { // its origin is the bottom left corner
            const double dpi = window.dpiScale(), line = std::floor(24.0 * dpi);
            const bool notes = std::any_of(panes.begin(), panes.end(), [](const Pane& p) { return !p.note.empty(); });
            const double titles = notes ? 2 * line : line; // the line `wide` is below them
            const double caption = std::min(titles + (wide.empty() ? 0.0 : line), double(height));
            const double columnWidth = double(width) / static_cast<double>(panes.size());
            CGContextSetInterpolationQuality(context, kCGInterpolationHigh);
            fill(context, CGRectMake(0, 0, width, height), 0.0);
            fill(context, CGRectMake(0, height - caption, width, caption), 30 / 255.0);
            NSDictionary* const style = @{
                NSFontAttributeName : [NSFont systemFontOfSize:12.0 * dpi],
                NSForegroundColorAttributeName : [NSColor colorWithSRGBRed:230 / 255.0 green:230 / 255.0 blue:230 / 255.0 alpha:1.0]
            };
            const auto textLine = [&](const std::string& text, double left, double top) {
                NSString* const string = [NSString stringWithUTF8String:text.c_str()]; // nil when it is not UTF-8
                [string drawAtPoint:NSMakePoint(left + 8 * dpi, height - top - line + 5 * dpi) withAttributes:style];
            };
            [NSGraphicsContext saveGraphicsState];
            NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:context flipped:NO];
            for (size_t i = 0; i < panes.size(); ++i) {
                const Pane& pane = panes[i];
                const double left = std::floor(columnWidth * static_cast<double>(i));
                const double right = std::floor(columnWidth * static_cast<double>(i + 1));
                CGContextSaveGState(context);
                CGContextClipToRect(context, CGRectMake(left, 0, right - left, height));
                if (pane.image && !pane.image->rgba8.empty() && height > caption) {
                    drawFitted(context, *pane.image, CGRectMake(left, 0, right - left, height - caption), colours);
                }
                textLine(pane.title, left, 0);
                if (notes) {
                    textLine(pane.note, left, line);
                }
                CGContextRestoreGState(context);
            }
            if (!wide.empty()) {
                textLine(wide, 0, titles);
            }
            [NSGraphicsContext restoreGraphicsState];

            CGImageRef picture = CGBitmapContextCreateImage(context);
            CALayer* const parent = (__bridge CALayer*)window.nativeHandle();
            [CATransaction begin];
            CATransaction.disableActions = YES; // no fade from one picture to the next
            CALayer* const layer = paneLayer(parent);
            layer.frame = parent.bounds;
            layer.contentsScale = dpi;
            layer.contents = (__bridge id)picture;
            [CATransaction commit];
            CGImageRelease(picture);
            CGContextRelease(context);
        }
        CGColorSpaceRelease(colours);
    }
}

platform::Window::Size workArea() {
    @autoreleasepool {
        // The primary screen, whose scale is that of the pixels in engine/Window.h; the default when there is no screen.
        NSScreen* const screen = NSScreen.screens.firstObject;
        const NSSize size = screen.visibleFrame.size;
        const double scale = screen.backingScaleFactor;
        if (!screen || size.width < 1 || size.height < 1) {
            return {1280, 720};
        }
        return {static_cast<uint32_t>(size.width * scale), static_cast<uint32_t>(size.height * scale)};
    }
}

} // namespace eng::viewer

int main(int argc, char** argv) {
    @autoreleasepool {
        eng::app::prepareMetalValidation(true); // before the first MTLDevice; the viewer has no option without validation
        return eng::viewer::runViewer(std::vector<std::string>(argv, argv + argc));
    }
}
