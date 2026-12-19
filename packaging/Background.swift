// Draw the Finder backdrop in points and export both Retina representations.
import AppKit
import CoreText

let root = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
let output = URL(fileURLWithPath: CommandLine.arguments[2], isDirectory: true)
for face in ["Tektur", "Play-Regular"] {
    let url = root.appendingPathComponent("Fonts/\(face).ttf")
    CTFontManagerRegisterFontsForURL(url as CFURL, .process, nil)
}

func rgb(_ hex: Int, _ alpha: Double = 1) -> NSColor {
    NSColor(srgbRed: Double(hex >> 16) / 255, green: Double(hex >> 8 & 255) / 255,
            blue: Double(hex & 255) / 255, alpha: alpha)
}

func render(_ factor: Int) throws {
    let width = 704, height = 524
    let image = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: width * factor,
        pixelsHigh: height * factor, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true,
        isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    image.size = NSSize(width: width, height: height)
    NSGraphicsContext.saveGraphicsState()
    defer { NSGraphicsContext.restoreGraphicsState() }
    let surface = NSGraphicsContext(bitmapImageRep: image)!
    NSGraphicsContext.current = surface
    let ctx = surface.cgContext
    ctx.setFillColor(rgb(0x191a18).cgColor)
    ctx.fill(CGRect(origin: .zero, size: image.size))

    func label(_ text: String, _ top: Double, _ face: String, _ size: Double, _ color: Int) {
        let attrs: [NSAttributedString.Key: Any] = [
            .font: NSFont(name: face, size: size)!, .foregroundColor: rgb(color)
        ]
        let bounds = text.size(withAttributes: attrs)
        text.draw(at: CGPoint(x: (704 - bounds.width)/2, y: 524 - top - bounds.height/2),
                  withAttributes: attrs)
    }

    // Echo the disk engraving with two off-centre sets of thin wave lines.
    func orbit(_ x: Double, _ y: Double, _ phase: Double) {
        ctx.setLineWidth(0.82)
        for k in 0...45 {
            let u = Double(k)/45, w = sin(u * .pi)
            let intensity = 0.18 + 0.62 * pow(sin(.pi * u), 1.4)
            let tint = rgb(0xff9b58).blended(withFraction: u, of: rgb(0xfc4d29))!
            ctx.setStrokeColor(tint.withAlphaComponent(intensity).cgColor)
            ctx.beginPath()
            for i in 0...560 {
                let t = Double(i) * .pi / 280, a = t + phase
                let lobe = 0.104 * cos(3*a + 3.8*u - 0.75) + 0.043 * sin(2*a + 0.28 - 2.7*u)
                let ripple = 0.017 * sin(5*a + 1.6*u + 0.15)
                let r = 290 * (0.48 + 0.41*u + w * (lobe + ripple))
                let p = CGPoint(x: x + r * cos(t), y: y + r * sin(t))
                if i == 0 { ctx.move(to: p) } else { ctx.addLine(to: p) }
            }
            ctx.strokePath()
        }
    }
    orbit(-105, 578, 0.44)
    orbit(812, 47, .pi + 0.44)

    func line(_ p: [CGPoint], _ width: Double, _ color: NSColor) {
        ctx.setStrokeColor(color.cgColor)
        ctx.setLineWidth(width)
        ctx.addLines(between: p)
        ctx.strokePath()
    }
    for (x,y) in [(55.0,137.0),(649.0,468.0)] {
        line([CGPoint(x:x-5,y:y),CGPoint(x:x+5,y:y)], 1, rgb(0x767266))
        line([CGPoint(x:x,y:y-5),CGPoint(x:x,y:y+5)], 1, rgb(0x767266))
    }
    for x in [188.0,516.0] {
        // Finder supplies the localized name, using the system appearance.
        // Leave contrast for both black and white labels.
        let plate = CGRect(x: x - 76, y: 524 - 275 - 15, width: 152, height: 30)
        ctx.setFillColor(rgb(0x838179).cgColor)
        ctx.addPath(CGPath(roundedRect: plate, cornerWidth: 15, cornerHeight: 15, transform: nil))
        ctx.fillPath()
        for k in -32...32 {
            let t = Double(k) * .pi / 48, r = k % 8 == 0 ? 85.0 : 80.0
            line([CGPoint(x:x+77*sin(t),y:324+77*cos(t)),
                  CGPoint(x:x+r*sin(t),y:324+r*cos(t))],
                  1, rgb(k % 8 == 0 ? 0x787468 : 0x464841))
        }
    }
    ctx.setLineJoin(.round)
    ctx.setLineCap(.round)
    for k in 0..<4 {
        let x = 300 + 9 * Double(k)
        line([CGPoint(x:x,y:324),CGPoint(x:x+2,y:324)], 3, rgb(0xff633f,0.2+0.19*Double(k)))
    }
    line([CGPoint(x:337,y:324),CGPoint(x:401,y:324)], 3, rgb(0xff633f))
    line([CGPoint(x:385,y:340),CGPoint(x:401,y:324),CGPoint(x:385,y:308)], 3, rgb(0xff633f))
    label("OrbitDisk", 64, "Tektur-Regular", 42, 0xf4eedd)
    label("Apple Silicon", 350, "Play-Regular", 15, 0xa6a39a)
    let name = factor == 1 ? "orbit.png" : "orbit@2x.png"
    try image.representation(using: .png, properties: [:])!.write(to: output.appendingPathComponent(name))
}

try render(1)
try render(2)
