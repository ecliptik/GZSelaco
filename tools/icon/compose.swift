// compose.swift <scene.png> <logo.png> <ios-out.png> <mac-out.png>
// scene: the main menu key art (Graphics/main_menu/menu1, 3840x2160);
// logo: the SELACO wordmark (Graphics/main_menu/SELOGO01, with its shadow).
// The icon is a square crop of Dawn from the key art, the logo across its lower third.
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

let keyArt = load(args[1]), logo = load(args[2])
// Dawn's head sits near (1900, 970) in the 3840x2160 key art; crop a square with
// her head a third of the way down, scaled for other sizes of the art.
let k = CGFloat(keyArt.width) / 3840
let side = 760 * k
let scene = keyArt.cropping(to: CGRect(x: 1900 * k - side / 2, y: 970 * k - side * 0.30,
                                       width: side, height: side).integral)!

// Fills r with the scene, darkens its bottom for the logo, and lays the logo over it.
func compose(_ c: CGContext, _ r: CGRect) {
    let sc = scaled(scene, to: r.width)
    c.draw(sc, in: CGRect(x: r.minX, y: r.minY, width: r.width, height: r.width * CGFloat(sc.height) / CGFloat(sc.width)))
    let shade = CGGradient(colorsSpace: cs, colors: [CGColor(srgbRed: 0.02, green: 0.03, blue: 0.08, alpha: 0.75),
                                                    CGColor(srgbRed: 0.02, green: 0.03, blue: 0.08, alpha: 0)] as CFArray,
                           locations: [0, 1])!
    c.drawLinearGradient(shade, start: CGPoint(x: r.midX, y: r.minY), end: CGPoint(x: r.midX, y: r.minY + r.height * 0.55),
                         options: [])
    let lw = r.width * 0.88
    let lg = scaled(logo, to: lw)
    let lh = lw * CGFloat(lg.height) / CGFloat(lg.width)
    c.draw(lg, in: CGRect(x: r.midX - lw / 2, y: r.minY + r.height * 0.08, width: lw, height: lh))
}

// iOS: opaque, full bleed; the system rounds the corners.
do {
    let s = 1024, c = ctx(s), r = CGRect(x: 0, y: 0, width: s, height: s)
    compose(c, r)
    let o = CGContext(data: nil, width: s, height: s, bitsPerComponent: 8, bytesPerRow: 0, space: cs,
                      bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
    o.draw(c.makeImage()!, in: r)   // app icons must be opaque
    save(o.makeImage()!, args[3])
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
    compose(c, box)
    c.restoreGState()
    c.addPath(path); c.setStrokeColor(CGColor(gray: 1, alpha: 0.12)); c.setLineWidth(3); c.strokePath()
    save(c.makeImage()!, args[4])
}
