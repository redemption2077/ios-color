// SPDX-License-Identifier: MIT
// Render just the Android name for the existing 1200x2608 menu. The
// upstream background and its volume/power controls remain shared.
// Run on macOS and save stdout as coloros.h beside this file; the Linux/WSL
// build uses that checked-in header, so it does not need Swift or AppKit.
import AppKit
import CoreText

let width = 240, height = 58
let ctx = CGContext(data: nil, width: width, height: height, bitsPerComponent: 8,
                    bytesPerRow: width, space: CGColorSpaceCreateDeviceGray(),
                    bitmapInfo: CGImageAlphaInfo.none.rawValue)!
ctx.setFillColor(gray: 0, alpha: 1)
ctx.fill(CGRect(x: 0, y: 0, width: width, height: height))
let line = CTLineCreateWithAttributedString(NSAttributedString(string: "ColorOS", attributes: [
    .font: NSFont.systemFont(ofSize: 46.5), .foregroundColor: NSColor.white
]))
let bounds = CTLineGetImageBounds(line, ctx)
precondition(bounds.width < CGFloat(width - 10))
ctx.textPosition = CGPoint(x: 6 - bounds.minX, y: 16)
CTLineDraw(line, ctx)
let pixels = ctx.data!.assumingMemoryBound(to: UInt8.self)
var rle = [UInt8]()
for i in 0..<(width * height) {
    if rle.last == pixels[i] && rle[rle.count - 2] < 255 {
        rle[rle.count - 2] += 1
    } else {
        rle += [1, pixels[i]]
    }
}
let palette = (0...255).map { value -> String in
    let rg = 28 + 227 * value / 255, b = 30 + 225 * value / 255
    return String(format: "0x%02x%02x%02x", rg, rg, b)
}
print("static const uint32_t coloros_pal[] = {\(palette.joined(separator: ","))};")
print("static const uint8_t coloros_rle[] = {\(rle.map(String.init).joined(separator: ","))};")
print("static const struct menu_image img_coloros = {\(width), \(height), sizeof(coloros_rle), coloros_pal, coloros_rle};")
