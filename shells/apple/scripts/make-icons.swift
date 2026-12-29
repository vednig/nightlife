// Draws assets/nightword-icon.svg's geometry into the two app icon sets.
// Run from shells/apple:  swift scripts/make-icons.swift
import AppKit

func png(_ pixels: Int, fullBleed: Bool, to path: String) throws {
    let context = CGContext(data: nil, width: pixels, height: pixels, bitsPerComponent: 8, bytesPerRow: 0,
                            space: CGColorSpace(name: CGColorSpace.sRGB)!,
                            bitmapInfo: (fullBleed ? CGImageAlphaInfo.noneSkipLast : .premultipliedLast).rawValue)!
    let scale = CGFloat(pixels) / 1024
    context.scaleBy(x: scale, y: -scale)
    context.translateBy(x: 0, y: -1024)
    context.setFillColor(CGColor(srgbRed: 0x3F / 255, green: 0x3A / 255, blue: 0xA8 / 255, alpha: 1))
    if fullBleed { // iOS applies its own mask
        context.fill(CGRect(x: 0, y: 0, width: 1024, height: 1024))
        context.translateBy(x: 512, y: 512); context.scaleBy(x: 1.2, y: 1.2); context.translateBy(x: -512, y: -512)
    } else {
        context.addPath(CGPath(roundedRect: CGRect(x: 100, y: 100, width: 824, height: 824), cornerWidth: 185, cornerHeight: 185, transform: nil))
        context.fillPath()
    }
    context.setFillColor(CGColor(srgbRed: 1, green: 1, blue: 1, alpha: 1))
    let n: [(Int, Int)] = [(340, 712), (340, 312), (434, 312), (590, 560), (590, 312), (684, 312), (684, 712), (590, 712), (434, 464), (434, 712)]
    context.addLines(between: n.map { CGPoint(x: $0.0, y: $0.1) })
    context.closePath()
    context.fillPath()
    try NSBitmapImageRep(cgImage: context.makeImage()!).representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: path))
}

func set(_ directory: String, _ images: [[String: String]]) throws {
    try FileManager.default.createDirectory(atPath: directory + "/AppIcon.appiconset", withIntermediateDirectories: true)
    let info: [String: Any] = ["author": "xcode", "version": 1]
    try JSONSerialization.data(withJSONObject: ["info": info], options: [.prettyPrinted, .sortedKeys]).write(to: URL(fileURLWithPath: directory + "/Contents.json"))
    try JSONSerialization.data(withJSONObject: ["info": info, "images": images], options: [.prettyPrinted, .sortedKeys])
        .write(to: URL(fileURLWithPath: directory + "/AppIcon.appiconset/Contents.json"))
}

var mac: [[String: String]] = []
let macSet = "macOS/Assets.xcassets", iosSet = "iOS/Assets.xcassets"
for size in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        mac.append(["idiom": "mac", "size": "\(size)x\(size)", "scale": "\(scale)x", "filename": "icon-\(size * scale).png"])
    }
}
try set(macSet, mac)
for pixels in [16, 32, 64, 256, 512, 1024, 128] { try png(pixels, fullBleed: false, to: "\(macSet)/AppIcon.appiconset/icon-\(pixels).png") }
try set(iosSet, [["idiom": "universal", "platform": "ios", "size": "1024x1024", "filename": "icon-1024.png"]])
try png(1024, fullBleed: true, to: "\(iosSet)/AppIcon.appiconset/icon-1024.png")
