param([string]$OutputPath = "$PSScriptRoot/../resources/app.ico")
# Author the artwork from Bezier curves. No external images or runtime dependency.
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
public static class AppIconArtwork {
    static GraphicsPath Drop() {
        var p = new GraphicsPath();
        p.AddBezier(128, 12, 118, 49, 48, 113, 44, 166);
        p.AddBezier(44, 166, 38, 212, 77, 242, 126, 242);
        p.AddBezier(126, 242, 179, 242, 216, 208, 211, 165);
        p.AddBezier(211, 165, 207, 113, 143, 57, 128, 12);
        p.CloseFigure();
        return p;
    }
    static void Glow(Graphics g, RectangleF area, Color center) {
        using (var p = new GraphicsPath()) {
            p.AddEllipse(area);
            using (var b = new PathGradientBrush(p)) {
                b.CenterColor = center;
                b.SurroundColors = new[] { Color.FromArgb(0, center) };
                g.FillPath(b, p);
            }
        }
    }
    static byte[] Frame(int size) {
        using (var image = new Bitmap(1024, 1024, PixelFormat.Format32bppArgb)) {
            using (var g = Graphics.FromImage(image)) {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.ScaleTransform(4, 4);
                using (var drop = Drop()) {
                    g.SetClip(drop);
                    using (var baseFill = new LinearGradientBrush(new PointF(80, 36), new PointF(165, 247), Color.FromArgb(232, 78, 201, 255), Color.FromArgb(246, 5, 48, 131)))
                        g.FillPath(baseFill, drop);
                    Glow(g, new RectangleF(41, 58, 158, 154), Color.FromArgb(205, 56, 184, 255));
                    Glow(g, new RectangleF(67, 177, 130, 75), Color.FromArgb(225, 58, 222, 255));
                    Glow(g, new RectangleF(112, 93, 113, 124), Color.FromArgb(100, 4, 30, 106));
                    using (var gloss = new GraphicsPath()) {
                        gloss.AddBezier(121, 49, 108, 81, 64, 124, 58, 159);
                        gloss.AddBezier(58, 159, 55, 181, 62, 194, 70, 196);
                        gloss.AddBezier(70, 196, 60, 148, 106, 107, 121, 49);
                        gloss.CloseFigure();
                        using (var shine = new LinearGradientBrush(new PointF(76, 80), new PointF(84, 199), Color.FromArgb(240, 241, 254, 255), Color.FromArgb(0, 187, 240, 255)))
                            g.FillPath(shine, gloss);
                    }
                    Glow(g, new RectangleF(75, 181, 90, 43), Color.FromArgb(160, 174, 250, 255));
                    g.ResetClip();
                    using (var edge = new Pen(Color.FromArgb(185, 140, 228, 255), 1.15f))
                        g.DrawPath(edge, drop);
                }
            }
            using (var small = new Bitmap(size, size, PixelFormat.Format32bppArgb)) {
                using (var g = Graphics.FromImage(small)) {
                    g.CompositingMode = CompositingMode.SourceCopy;
                    g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                    g.PixelOffsetMode = PixelOffsetMode.HighQuality;
                    g.DrawImage(image, new Rectangle(0, 0, size, size));
                }
                using (var stream = new MemoryStream()) {
                    small.Save(stream, ImageFormat.Png);
                    return stream.ToArray();
                }
            }
        }
    }
    public static void Write(string path) {
        var sizes = new[] {16, 20, 24, 32, 40, 48, 64, 96, 128, 256};
        var frames = Array.ConvertAll(sizes, Frame);
        using (var output = new BinaryWriter(File.Create(path))) {
            output.Write((ushort)0); output.Write((ushort)1); output.Write((ushort)sizes.Length);
            int offset = 6 + 16 * sizes.Length;
            for (int i = 0; i < sizes.Length; ++i) {
                output.Write((byte)(sizes[i] == 256 ? 0 : sizes[i]));
                output.Write((byte)(sizes[i] == 256 ? 0 : sizes[i]));
                output.Write((ushort)0); output.Write((ushort)1); output.Write((ushort)32);
                output.Write(frames[i].Length); output.Write(offset); offset += frames[i].Length;
            }
            foreach (var frame in frames) output.Write(frame);
        }
    }
}
'@
[AppIconArtwork]::Write([IO.Path]::GetFullPath($OutputPath))
