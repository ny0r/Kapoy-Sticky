using System;
using System.IO;
using System.Windows.Media.Imaging;
public static partial class Program {
 static readonly Lazy<byte[]> brandBytes=new(()=>{using var s=typeof(Program).Assembly.GetManifestResourceStream("KapoySticky.BrandIcon")??throw new InvalidOperationException("Brand icon resource missing");using var m=new MemoryStream();s.CopyTo(m);return m.ToArray();});
 static readonly Lazy<BitmapSource> brandWindow=new(()=>{using var s=new MemoryStream(brandBytes.Value);var decoder=new IconBitmapDecoder(s,BitmapCreateOptions.PreservePixelFormat,BitmapCacheOption.OnLoad);var best=System.Linq.Enumerable.OrderByDescending(decoder.Frames,f=>f.PixelWidth);var frame=System.Linq.Enumerable.First(best);frame.Freeze();return frame;});
 static BitmapSource BrandWindowIcon()=>brandWindow.Value;
 static System.Drawing.Icon BrandTrayIcon(){using var s=new MemoryStream(brandBytes.Value);using var icon=new System.Drawing.Icon(s,32,32);return (System.Drawing.Icon)icon.Clone();}
 static void TestBranding(){using var s=new MemoryStream(brandBytes.Value);using var r=new BinaryReader(s);if(r.ReadUInt16()!=0||r.ReadUInt16()!=1||r.ReadUInt16()!=9)throw new Exception("Invalid icon directory");if(BrandWindowIcon().PixelWidth!=256)throw new Exception("High-resolution icon missing");using var trayIcon=BrandTrayIcon();if(trayIcon.Width!=32)throw new Exception("Tray icon resolution missing");}
}
