# Adds to menufont.bin the letters of source\menutext.h that the Latin set (menufont-latin.bin) has not.
# Russian from Bahnschrift, Japanese from Yu Gothic UI, Korean from Malgun Gothic, Chinese from Microsoft YaHei UI.
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @"
using System; using System.IO; using System.Text; using System.Drawing; using System.Drawing.Text; using System.Drawing.Drawing2D; using System.Collections.Generic;
public static class MenuFont {
  static float Advance(Graphics g, Font f, string s) { return g.MeasureString(s, f, 9999, StringFormat.GenericTypographic).Width; }
  static Font Choose(int c, string code, float px) {
    string n = c >= 0x400 && c < 0x500 ? "Bahnschrift" : c >= 0xac00 && c < 0xd7b0 ? "Malgun Gothic" : code == "CHN" ? "Microsoft YaHei UI" : "Yu Gothic UI";
    return new Font(n, px * (n == "Bahnschrift" ? 1f : 0.9f), FontStyle.Bold, GraphicsUnit.Pixel);
  }
  public static string Make(string latin, string text, string result) {
    byte[] b = File.ReadAllBytes(latin); int n = BitConverter.ToUInt16(b, 6);
    var have = new HashSet<int>(); for (int i = 0; i < n; i++) have.Add(BitConverter.ToUInt16(b, 8 + 2 * i));
    var add = new List<KeyValuePair<int,string>>(); string code = "";
    foreach (string l in File.ReadAllLines(text, Encoding.UTF8)) {
      int k = l.IndexOf("{ \""); if (k >= 0 && l.IndexOf("\", {") == k + 6) code = l.Substring(k + 3, 3);
      if (code == "") continue;
      foreach (char c in l) if (c > 126 && have.Add(c)) add.Add(new KeyValuePair<int,string>(c, code));
    }
    int m = n + add.Count, head = 8 + 2 * m + 3 * (4 + 8 * m), oldCover = 8 + 2 * n + 3 * (4 + 8 * n);
    var o = new MemoryStream(); var w = new BinaryWriter(o); var cover = new MemoryStream(); cover.Write(b, oldCover, b.Length - oldCover);
    w.Write(b, 0, 6); w.Write((ushort)m); w.Write(b, 8, 2 * n); foreach (var a in add) w.Write((ushort)a.Key);
    var log = new StringBuilder(add.Count + " letters added;");
    for (int s = 0; s < 3; s++) {
      int t = 8 + 2 * n + s * (4 + 8 * n), h = BitConverter.ToUInt16(b, t), H = t + 4 + 8 * ('H' - 32), hw = b[H], ho = oldCover + BitConverter.ToInt32(b, H + 4), line = 0;
      for (int y = 0; y < h; y++) for (int x = 0; x < hw; x++) if (b[ho + y * hw + x] > 128) line = y + 1; // the foot of the H
      w.Write(b, t, 4 + 8 * n);
      using (var bmp = new Bitmap(120, 120)) using (var g = Graphics.FromImage(bmp)) {
        g.TextRenderingHint = TextRenderingHint.AntiAlias;
        float px; using (var f = new Font("Bahnschrift", 100, FontStyle.Regular, GraphicsUnit.Pixel)) px = 100 * BitConverter.ToUInt16(b, H + 2) / 16f / Advance(g, f, "H");
        log.Append(string.Format(" size {0}: {1:0.0} px, line {2} of {3};", s, px, line, h));
        foreach (var a in add) using (var f = Choose(a.Key, a.Value, px)) {
          if (f.OriginalFontName != null && f.Name != f.OriginalFontName) log.Append(" MISSING " + f.OriginalFontName);
          var fam = f.FontFamily; float up = f.Size * fam.GetCellAscent(f.Style) / fam.GetEmHeight(f.Style); string c = ((char)a.Key).ToString(); up -= a.Key >= 0x2000 ? (int)(h * 0.08f + 0.5f) : c == "\u0419" ? 2 + s : c == "\u0439" ? 1 : 0; // Asian letters fill the whole line
          g.Clear(Color.Black); g.DrawString(c, f, Brushes.White, 20, 20 + line - up, StringFormat.GenericTypographic); g.Flush();
          int x0 = 120, x1 = -1;
          for (int y = 0; y < h; y++) for (int x = 0; x < 120; x++) if (bmp.GetPixel(x, 20 + y).R > 8) { x0 = Math.Min(x0, x); x1 = Math.Max(x1, x); }
          for (int x = 0; x < 120; x++) if (bmp.GetPixel(x, 19).R > 100 || bmp.GetPixel(x, 20 + h).R > 100) { log.Append(" CUT " + c); break; }
          int gw = x1 < 0 ? 0 : x1 - x0 + 1;
          w.Write((byte)gw); w.Write((sbyte)(gw == 0 ? 0 : x0 - 20)); w.Write((ushort)Math.Round(16 * Advance(g, f, c))); w.Write((uint)cover.Length);
          for (int y = 0; y < h; y++) for (int x = 0; x < gw; x++) cover.WriteByte(bmp.GetPixel(x0 + x, 20 + y).R);
        }
      }
    }
    w.Flush(); if (o.Length != head) return "header " + o.Length + " instead of " + head;
    cover.WriteTo(o); File.WriteAllBytes(result, o.ToArray()); return log + " " + o.Length + " bytes";
  }
}
"@
[MenuFont]::Make("$PSScriptRoot\menufont-latin.bin", "$(Split-Path $PSScriptRoot)\source\menutext.h", "$PSScriptRoot\menufont.bin")
