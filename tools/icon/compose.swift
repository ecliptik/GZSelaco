// compose.swift <art.png> <ios-out.png> <mac-out.png>
import Foundation
import CoreGraphics
import CoreImage
import ImageIO
import UniformTypeIdentifiers

let args = CommandLine.arguments
func load(_ p: String) -> CGImage {
    let src = CGImageSourceCreateWithURL(URL(fileURLWithPath: p) as CFURL, nil)!
    return CGImageSourceCreateImageAtIndex(src, 0, nil)!
}
func save(_ img: CGImage, _ p: String) {
    let d = CGImageDestinationCreateWithURL(URL(fileURLWithPath: p) as CFURL, UTType.png.identifier as CFString, 1, nil)!
    CGImageDestinationAddImage(d, img, nil); CGImageDestinationFinalize(d)
}
let ciCtx = CIContext()
func scaled(_ img: CGImage, to w: CGFloat) -> CGImage {
    let f = CIFilter(name: "CILanczosScaleTransform")!
    f.setValue(CIImage(cgImage: img), forKey: kCIInputImageKey)
    f.setValue(w / CGFloat(img.width), forKey: kCIInputScaleKey)
    f.setValue(1.0, forKey: kCIInputAspectRatioKey)
    let out = f.outputImage!
    return ciCtx.createCGImage(out, from: out.extent)!
}
let cs = CGColorSpace(name: CGColorSpace.sRGB)!
func ctx(_ s: Int) -> CGContext {
    CGContext(data: nil, width: s, height: s, bitsPerComponent: 8, bytesPerRow: 0, space: cs,
              bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
}
// Dark navy, lighter behind her head; a faint warm glow low on the right, under the pistol.
func background(_ c: CGContext, _ r: CGRect) {
    let g = CGGradient(colorsSpace: cs, colors: [CGColor(srgbRed: 0.16, green: 0.25, blue: 0.38, alpha: 1),
                                                CGColor(srgbRed: 0.03, green: 0.05, blue: 0.09, alpha: 1)] as CFArray,
                       locations: [0, 1])!
    c.drawRadialGradient(g, startCenter: CGPoint(x: r.midX - r.width * 0.08, y: r.minY + r.height * 0.62), startRadius: 0,
                         endCenter: CGPoint(x: r.midX, y: r.midY), endRadius: r.width * 0.78,
                         options: [.drawsAfterEndLocation])
    let warm = CGGradient(colorsSpace: cs, colors: [CGColor(srgbRed: 0.95, green: 0.45, blue: 0.12, alpha: 0.22),
                                                   CGColor(srgbRed: 0.95, green: 0.45, blue: 0.12, alpha: 0)] as CFArray,
                          locations: [0, 1])!
    c.drawRadialGradient(warm, startCenter: CGPoint(x: r.minX + r.width * 0.85, y: r.minY + r.height * 0.55), startRadius: 0,
                         endCenter: CGPoint(x: r.minX + r.width * 0.85, y: r.minY + r.height * 0.55), endRadius: r.width * 0.45,
                         options: [])
}
let art = load(args[1])

// iOS: opaque, full bleed; the system rounds the corners.
do {
    let s = 1024, c = ctx(s), r = CGRect(x: 0, y: 0, width: s, height: s)
    background(c, r)
    let a = scaled(art, to: CGFloat(s))
    c.draw(a, in: CGRect(x: 0, y: 0, width: a.width, height: a.height))
    let opaque = c.makeImage()!
    // Drop the alpha channel: App icons must be opaque.
    let o = CGContext(data: nil, width: s, height: s, bitsPerComponent: 8, bytesPerRow: 0, space: cs,
                      bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
    o.draw(opaque, in: r)
    save(o.makeImage()!, args[2])
}
// macOS: the standard 824 px rounded square inside 1024, with a soft shadow.
do {
    let s = 1024, c = ctx(s)
    let box = CGRect(x: 100, y: 100, width: 824, height: 824)
    let path = CGPath(roundedRect: box, cornerWidth: 185, cornerHeight: 185, transform: nil)
    c.saveGState()
    c.setShadow(offset: CGSize(width: 0, height: -10), blur: 28, color: CGColor(gray: 0, alpha: 0.45))
    c.addPath(path); c.setFillColor(CGColor(gray: 0.05, alpha: 1)); c.fillPath()
    c.restoreGState()
    c.saveGState()
    c.addPath(path); c.clip()
    background(c, box)
    let a = scaled(art, to: box.width)
    c.draw(a, in: CGRect(x: box.minX, y: box.minY, width: CGFloat(a.width), height: CGFloat(a.height)))
    c.restoreGState()
    // A thin light edge, as macOS icons have.
    c.addPath(path); c.setStrokeColor(CGColor(gray: 1, alpha: 0.12)); c.setLineWidth(3); c.strokePath()
    save(c.makeImage()!, args[3])
}
