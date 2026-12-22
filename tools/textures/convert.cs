using System; using System.IO; using System.IO.Compression; using System.Linq; using System.Collections.Generic; using System.Threading; using System.Threading.Tasks;

// PVRTC1 4 bpp encoder with alpha, for square power-of-two images.
public static class Pvr4Enc {
  static readonly float[] RV = { 0, .375f, .625f, 1 };
  static float Cl(double v) { return (float)(v < 0 ? 0 : v > 255 ? 255 : v); }
  static void Init(byte[] s, int W, int H, int bx, int by, float[] A, float[] B, int o) {
    var m = new double[4]; var c = new double[16]; int n = 0;
    for (int y = by * 4 - 1; y < by * 4 + 5; y++) for (int x = bx * 4 - 1; x < bx * 4 + 5; x++) {
      int i = 4 * (((y + H) % H) * W + (x + W) % W); n++;
      for (int j = 0; j < 4; j++) { m[j] += s[i + j]; for (int k = 0; k < 4; k++) c[4 * j + k] += s[i + j] * s[i + k]; } }
    for (int j = 0; j < 4; j++) m[j] /= n;
    for (int j = 0; j < 4; j++) for (int k = 0; k < 4; k++) c[4 * j + k] = c[4 * j + k] / n - m[j] * m[k];
    var v = new[] { .5, .5, .5, .5 };
    for (int t = 0; t < 8; t++) { var u = new double[4]; double l = 0; for (int j = 0; j < 4; j++) { for (int k = 0; k < 4; k++) u[j] += c[4 * j + k] * v[k]; l += u[j] * u[j]; } l = Math.Sqrt(l); if (l < 1e-6) break; for (int j = 0; j < 4; j++) v[j] = u[j] / l; }
    double lo = 1e9, hi = -1e9;
    for (int y = by * 4; y < by * 4 + 4; y++) for (int x = bx * 4; x < bx * 4 + 4; x++) { int i = 4 * (y * W + x); double t = 0; for (int k = 0; k < 4; k++) t += (s[i + k] - m[k]) * v[k]; if (t < lo) lo = t; if (t > hi) hi = t; }
    for (int k = 0; k < 4; k++) { A[o + k] = Cl(m[k] + v[k] * lo); B[o + k] = Cl(m[k] + v[k] * hi); } }
  static void Up(float[] c, int nx, int ny, int x, int y, float[] r, int o) {
    int X = x - 2, Y = y - 2, bx = X >= 0 ? X / 4 : -1, by = Y >= 0 ? Y / 4 : -1; float fx = (X - bx * 4) / 4f, fy = (Y - by * 4) / 4f;
    int x0 = (bx + nx) % nx, x1 = (bx + 1) % nx, y0 = (by + ny) % ny, y1 = (by + 1) % ny, a = 4 * (y0 * nx + x0), b = 4 * (y0 * nx + x1), d = 4 * (y1 * nx + x0), e = 4 * (y1 * nx + x1);
    for (int k = 0; k < 4; k++) r[o + k] = (c[a + k] * (1 - fx) + c[b + k] * fx) * (1 - fy) + (c[d + k] * (1 - fx) + c[e + k] * fx) * fy; }
  // Colour matters less where the picture is transparent.
  static float Wt(byte a) { return .08f + .92f * a / 255f; }
  static void Modulate(byte[] s, int W, int H, int nx, int ny, float[] A, float[] B, float[] ua, float[] ub, byte[] q) {
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      int i = 4 * (y * W + x); Up(A, nx, ny, x, y, ua, i); Up(B, nx, ny, x, y, ub, i); double num = 0, den = 0; float w = Wt(s[i + 3]);
      for (int k = 0; k < 4; k++) { double d = ub[i + k] - ua[i + k], g = k == 3 ? 1 : w; num += g * d * (s[i + k] - ua[i + k]); den += g * d * d; }
      double t = den < 1e-3 ? 0 : num / den; q[i / 4] = (byte)(t < .1875 ? 0 : t < .5 ? 1 : t < .8125 ? 2 : 3); } }
  static void Fit(byte[] s, int W, int H, int nx, int ny, float[] A, float[] B, float[] ua, float[] ub, byte[] q) {
    var res = new float[4 * W * H]; for (int i = 0; i < W * H; i++) for (int k = 0; k < 4; k++) res[4 * i + k] = s[4 * i + k] - (ua[4 * i + k] * (1 - RV[q[i]]) + ub[4 * i + k] * RV[q[i]]);
    for (int pass = 0; pass < 2; pass++) for (int by = 0; by < ny; by++) for (int bx = 0; bx < nx; bx++) {
      int cx = bx * 4 + 2, cy = by * 4 + 2; var aa = new[] { 1e-3, 1e-3 }; var ab = new double[2]; var bb = new[] { 1e-3, 1e-3 }; var ra = new double[4]; var rb = new double[4];
      for (int dy = -3; dy < 4; dy++) for (int dx = -3; dx < 4; dx++) { int i = ((cy + dy + H) % H) * W + (cx + dx + W) % W; double g = (1 - Math.Abs(dx) / 4.0) * (1 - Math.Abs(dy) / 4.0), pa = g * (1 - RV[q[i]]), pb = g * RV[q[i]]; float w = Wt(s[4 * i + 3]);
        for (int z = 0; z < 2; z++) { double f = z == 1 ? 1 : w; aa[z] += f * pa * pa; ab[z] += f * pa * pb; bb[z] += f * pb * pb; }
        for (int k = 0; k < 4; k++) { double f = k == 3 ? 1 : w; ra[k] += f * pa * res[4 * i + k]; rb[k] += f * pb * res[4 * i + k]; } }
      int o = 4 * (by * nx + bx); var da = new double[4]; var db = new double[4];
      for (int k = 0; k < 4; k++) { int z = k == 3 ? 1 : 0; double det = aa[z] * bb[z] - ab[z] * ab[z]; if (det < 1e-4) continue; float na = Cl(A[o + k] + (ra[k] * bb[z] - rb[k] * ab[z]) / det), nb = Cl(B[o + k] + (rb[k] * aa[z] - ra[k] * ab[z]) / det); da[k] = na - A[o + k]; db[k] = nb - B[o + k]; A[o + k] = na; B[o + k] = nb; }
      for (int dy = -3; dy < 4; dy++) for (int dx = -3; dx < 4; dx++) { int i = ((cy + dy + H) % H) * W + (cx + dx + W) % W; double g = (1 - Math.Abs(dx) / 4.0) * (1 - Math.Abs(dy) / 4.0); float t = RV[q[i]]; for (int k = 0; k < 4; k++) res[4 * i + k] -= (float)(g * ((1 - t) * da[k] + t * db[k])); } } }
  static int Q(float v, int max) { int r = (int)(v * max / 255f + .5f); return r < 0 ? 0 : r > max ? max : r; }
  // Quantises one end colour in place and returns its 16 bits (bit 0 left clear for A).
  static uint End(float[] c, int o, bool isA) {
    int r, g, b;
    if (c[o + 3] >= 246) { r = Q(c[o], 31); g = Q(c[o + 1], 31); b = isA ? Q(c[o + 2], 15) : Q(c[o + 2], 31); int b5 = isA ? (b << 1) | (b >> 3) : b; c[o] = r * 255f / 31; c[o + 1] = g * 255f / 31; c[o + 2] = b5 * 255f / 31; c[o + 3] = 255; return (uint)(0x8000 | (r << 10) | (g << 5) | (isA ? b << 1 : b)); }
    int a = Q(c[o + 3] * 15 / 14, 7); r = Q(c[o], 15); g = Q(c[o + 1], 15); b = isA ? Q(c[o + 2], 7) : Q(c[o + 2], 15); int B5 = isA ? (b << 2) | (b >> 1) : (b << 1) | (b >> 3);
    c[o] = ((r << 1) | (r >> 3)) * 255f / 31; c[o + 1] = ((g << 1) | (g >> 3)) * 255f / 31; c[o + 2] = B5 * 255f / 31; c[o + 3] = a * 34f; return (uint)((a << 12) | (r << 8) | (g << 4) | (isA ? b << 1 : b)); }
  public static byte[] Encode(byte[] s, int W, int H, int rounds) {
    int nx = W / 4, ny = H / 4, N = nx * ny; var A = new float[4 * N]; var B = new float[4 * N]; for (int by = 0; by < ny; by++) for (int bx = 0; bx < nx; bx++) Init(s, W, H, bx, by, A, B, 4 * (by * nx + bx));
    var ua = new float[4 * W * H]; var ub = new float[4 * W * H]; var q = new byte[W * H];
    for (int r = 0; r < rounds; r++) { Modulate(s, W, H, nx, ny, A, B, ua, ub, q); Fit(s, W, H, nx, ny, A, B, ua, ub, q); }
    var c = new uint[N]; for (int n = 0; n < N; n++) c[n] = End(A, 4 * n, true) | (End(B, 4 * n, false) << 16);
    Modulate(s, W, H, nx, ny, A, B, ua, ub, q); var d = new byte[8 * N];
    for (int by = 0; by < ny; by++) for (int bx = 0; bx < nx; bx++) { uint m = 0; int sh = 0; for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++, sh += 2) m |= (uint)q[(by * 4 + y) * W + bx * 4 + x] << sh; int o = 8 * Pvr.Twiddle(bx, by, nx, ny); BitConverter.GetBytes(m).CopyTo(d, o); BitConverter.GetBytes(c[by * nx + bx]).CopyTo(d, o + 4); }
    return d; }
}

// DXT1 (opaque) and DXT5 (alpha), any size.
public static class Dxt {
  static int P565(double[] c) { return ((int)(Cl(c[0]) * 31 / 255 + .5) << 11) | ((int)(Cl(c[1]) * 63 / 255 + .5) << 5) | (int)(Cl(c[2]) * 31 / 255 + .5); }
  static double Cl(double v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
  static void U565(int c, int[] r, int o) { int a = c >> 11, b = (c >> 5) & 63, d = c & 31; r[o] = (a << 3) | (a >> 2); r[o + 1] = (b << 2) | (b >> 4); r[o + 2] = (d << 3) | (d >> 2); }
  static void Pal(int c0, int c1, int[] p) { U565(c0, p, 0); U565(c1, p, 3); for (int k = 0; k < 3; k++) { p[6 + k] = (2 * p[k] + p[3 + k]) / 3; p[9 + k] = (p[k] + 2 * p[3 + k]) / 3; } }
  static double Try(byte[] b, double[] e0, double[] e1, int[] p, out int c0, out int c1, out uint idx) {
    c0 = P565(e0); c1 = P565(e1); if (c0 < c1) { int t = c0; c0 = c1; c1 = t; } Pal(c0, c1, p); idx = 0; double err = 0;
    for (int i = 0; i < 16; i++) { double w = .05 + b[4 * i + 3] / 255.0, be = 1e18; int bj = 0; for (int j = 0; j < (c0 == c1 ? 1 : 4); j++) { double e = 0; for (int k = 0; k < 3; k++) { double d = p[3 * j + k] - b[4 * i + k]; e += d * d; } if (e < be) { be = e; bj = j; } } err += w * be; idx |= (uint)bj << (2 * i); }
    return err; }
  static readonly double[] TW = { 1, 0, 2 / 3.0, 1 / 3.0 };
  static void Color(byte[] b, byte[] d, int o) {
    var m = new double[3]; var c = new double[9]; double n = 0;
    for (int i = 0; i < 16; i++) { double w = .05 + b[4 * i + 3] / 255.0; n += w; for (int j = 0; j < 3; j++) { m[j] += w * b[4 * i + j]; for (int k = 0; k < 3; k++) c[3 * j + k] += w * b[4 * i + j] * b[4 * i + k]; } }
    for (int j = 0; j < 3; j++) m[j] /= n; for (int j = 0; j < 3; j++) for (int k = 0; k < 3; k++) c[3 * j + k] = c[3 * j + k] / n - m[j] * m[k];
    var v = new[] { .58, .58, .58 }; for (int t = 0; t < 8; t++) { var u = new double[3]; double l = 0; for (int j = 0; j < 3; j++) { for (int k = 0; k < 3; k++) u[j] += c[3 * j + k] * v[k]; l += u[j] * u[j]; } l = Math.Sqrt(l); if (l < 1e-6) break; for (int j = 0; j < 3; j++) v[j] = u[j] / l; }
    double lo = 1e9, hi = -1e9; for (int i = 0; i < 16; i++) { double t = 0; for (int k = 0; k < 3; k++) t += (b[4 * i + k] - m[k]) * v[k]; if (t < lo) lo = t; if (t > hi) hi = t; }
    var e0 = new double[3]; var e1 = new double[3]; for (int k = 0; k < 3; k++) { e0[k] = m[k] + v[k] * hi; e1[k] = m[k] + v[k] * lo; }
    var p = new int[12]; int c0, c1; uint ix; double best = Try(b, e0, e1, p, out c0, out c1, out ix);
    for (int r = 0; r < 3 && c0 != c1; r++) { double aa = 1e-6, ab = 0, bb = 1e-6; var ra = new double[3]; var rb = new double[3]; for (int i = 0; i < 16; i++) { double w = .05 + b[4 * i + 3] / 255.0, x = TW[(ix >> (2 * i)) & 3], y = 1 - x; aa += w * x * x; ab += w * x * y; bb += w * y * y; for (int k = 0; k < 3; k++) { ra[k] += w * x * b[4 * i + k]; rb[k] += w * y * b[4 * i + k]; } }
      double det = aa * bb - ab * ab; if (det < 1e-4) break; for (int k = 0; k < 3; k++) { e0[k] = (ra[k] * bb - rb[k] * ab) / det; e1[k] = (rb[k] * aa - ra[k] * ab) / det; } int n0, n1; uint ni; double e = Try(b, e0, e1, p, out n0, out n1, out ni); if (e >= best) break; best = e; c0 = n0; c1 = n1; ix = ni; }
    d[o] = (byte)c0; d[o + 1] = (byte)(c0 >> 8); d[o + 2] = (byte)c1; d[o + 3] = (byte)(c1 >> 8); BitConverter.GetBytes(ix).CopyTo(d, o + 4); }
  static void Alpha(byte[] b, byte[] d, int o) { int lo = 255, hi = 0; for (int i = 0; i < 16; i++) { int a = b[4 * i + 3]; if (a < lo) lo = a; if (a > hi) hi = a; } d[o] = (byte)hi; d[o + 1] = (byte)lo; if (hi == lo) return; ulong bits = 0;
    for (int i = 0; i < 16; i++) { int t = ((b[4 * i + 3] - lo) * 14 + (hi - lo)) / (2 * (hi - lo)); int ix = t == 7 ? 0 : t == 0 ? 1 : 8 - t; bits |= (ulong)ix << (3 * i); } for (int k = 0; k < 6; k++) d[o + 2 + k] = (byte)(bits >> (8 * k)); }
  public static byte[] Encode(byte[] s, int W, int H, bool alpha) { int nx = (W + 3) / 4, ny = (H + 3) / 4, z = alpha ? 16 : 8; var d = new byte[nx * ny * z]; var b = new byte[64];
    for (int by = 0; by < ny; by++) for (int bx = 0; bx < nx; bx++) { for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) Buffer.BlockCopy(s, 4 * (Math.Min(by * 4 + y, H - 1) * W + Math.Min(bx * 4 + x, W - 1)), b, 4 * (4 * y + x), 4); int o = z * (by * nx + bx); if (alpha) Alpha(b, d, o); else for (int i = 0; i < 16; i++) b[4 * i + 3] = 255; Color(b, d, o + z - 8); } return d; }
  public static byte[] Decode(byte[] d, int W, int H, bool alpha) { var r = new byte[4 * W * H]; int nx = (W + 3) / 4, z = alpha ? 16 : 8; var p = new int[12];
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { int o = z * ((y / 4) * nx + x / 4), i = (y & 3) * 4 + (x & 3), a = 255; if (alpha) { int a0 = d[o], a1 = d[o + 1]; ulong bits = 0; for (int k = 0; k < 6; k++) bits |= (ulong)d[o + 2 + k] << (8 * k); int t = (int)(bits >> (3 * i)) & 7; a = t == 0 ? a0 : t == 1 ? a1 : a0 > a1 ? ((8 - t) * a0 + (t - 1) * a1) / 7 : a0; o += 8; }
      Pal(d[o] | (d[o + 1] << 8), d[o + 2] | (d[o + 3] << 8), p); int j = (int)(BitConverter.ToUInt32(d, o + 4) >> (2 * i)) & 3, q = 4 * (y * W + x); for (int k = 0; k < 3; k++) r[q + k] = (byte)p[3 * j + k]; r[q + 3] = (byte)a; } return r; }
}

// Converts whole packages. Formats: 1 PVRTC 2 bpp, 2 PVRTC 4 bpp, 3 DXT1, 4 DXT5.
public static class Conv {
  public class Item { public string Name; public int W, H, Fmt; public double Rgb, Alpha; }
  public static readonly object Gate = new object();
  public static List<Item> Report = new List<Item>(); public static List<string> Errors = new List<string>();
  public static string Cache; public static long Pixels;
  static Dictionary<ulong, long[]> table = new Dictionary<ulong, long[]>(); // hash -> format, offset (-1: in place), size
  static FileStream side; static HashSet<ulong> busy = new HashSet<ulong>();
  // Same function as tex_hash() in the loader.
  public static ulong Hash(byte[] b, int o, int n) { ulong h = 14695981039346656037UL ^ (ulong)n; int k = n & ~7; for (int i = 0; i < k; i += 8) { h ^= BitConverter.ToUInt64(b, o + i); h *= 1099511628211UL; h ^= h >> 29; } return h; }
  static byte[] Enc(int f, byte[] px, int w, int h) { return f == 1 ? PvrEnc.Encode2(px, w, h, 3) : f == 2 ? Pvr4Enc.Encode(px, w, h, 3) : Dxt.Encode(px, w, h, f == 4); }
  static byte[] Dec(int f, byte[] d, int w, int h) { return f == 1 ? Pvr.Decode(d, w, h, 2) : f == 2 ? Pvr.Decode(d, w, h, 4) : Dxt.Decode(d, w, h, f == 4); }
  static bool Fits(int f, int w, int h) { return f == 1 ? w >= 16 && h >= 16 : f == 2 ? w >= 8 && h >= 8 : w >= 4 && h >= 4; }
  static byte[] Payload(byte[] b, int[] l) { if ((l[4] & 0x21) != 0 || l[1] <= 0) return null; if ((l[4] & 2) != 0) return Tex.Chunk(b, l[0]); if ((l[4] & 0x1E) != 0) return null; var d = new byte[l[1]]; Array.Copy(b, l[0], d, 0, l[1]); return d; }
  // Chooses the format once per texture from its first available mip.
  public static int Choose(int bs, int W, int H, bool alpha, bool compressed) { if (W != H || bs != 8) return alpha ? 4 : 3; return alpha ? 2 : 1; }
  public static void Texture(string pkg, TexInfo t, byte[] b, bool write, bool measure) {
    int bs = t.Fmt.EndsWith("8x8") ? 8 : 6; int a = 0; while (a < t.Levels.Count && Payload(b, t.Levels[a]) == null) a++; if (a == t.Levels.Count) return;
    int s = a; while (s + 1 < t.Levels.Count && (t.Levels[s][2] > 256 || t.Levels[s][3] > 256)) s++;
    var pr = Payload(b, t.Levels[s]); if (pr == null) return; var ap = Astc.Decode(pr, t.Levels[s][2], t.Levels[s][3], bs, bs); bool alpha = false; for (int k = 3; k < ap.Length; k += 4) if (ap[k] < 250) { alpha = true; break; }
    int W = t.Levels[a][2], H = t.Levels[a][3], f = Choose(bs, W, H, alpha, false);
    for (int i = a; i < t.Levels.Count; i++) { var l = t.Levels[i]; int w = l[2], h = l[3]; if (!Fits(f, w, h)) break; var src = Payload(b, l); if (src == null) continue;
      bool inplace = f == 1 && (l[4] & 2) == 0; ulong hs = Hash(src, 0, src.Length); string file = System.IO.Path.Combine(Cache, hs.ToString("x16") + "." + f); byte[] enc = null;
      while (true) { lock (busy) if (busy.Add(hs)) break; Thread.Sleep(5); }
      try {
        if (File.Exists(file)) enc = File.ReadAllBytes(file);
        else { var px = Astc.Decode(src, w, h, bs, bs); enc = Enc(f, px, w, h); Interlocked.Add(ref Pixels, w * h); var tmp = file + ".tmp"; File.WriteAllBytes(tmp, enc); File.Move(tmp, file);
          if (measure && i == s) { var back = Dec(f, enc, w, h); lock (Gate) Report.Add(new Item { Name = pkg + "." + t.Path, W = W, H = H, Fmt = f, Rgb = Img.Psnr(px, back, 0), Alpha = Img.Psnr(px, back, 3) }); } }
      } finally { lock (busy) busy.Remove(hs); }
      if (inplace) { if (enc.Length != l[1]) throw new Exception("size " + enc.Length + " for " + l[1]); if (write) { Array.Copy(enc, 0, b, l[0], enc.Length); ulong hn = Hash(enc, 0, enc.Length); lock (Gate) table[hn] = new long[] { f, -1, enc.Length }; } }
      else if (write) lock (Gate) if (!table.ContainsKey(hs)) { table[hs] = new long[] { f, side.Position, enc.Length }; side.Write(enc, 0, enc.Length); } } }
  public static int Done, Count;
  public static void Run(string apk, string outDir, string cache, string[] pkgs, int threads) {
    Cache = cache; Directory.CreateDirectory(cache); string cooked = System.IO.Path.Combine(outDir, "SwordGame", "CookedAndroid"); Directory.CreateDirectory(cooked); side = File.Create(System.IO.Path.Combine(outDir, "textures.bin"));
    List<string> names; using (var z = ZipFile.OpenRead(apk)) names = z.Entries.Where(e => e.FullName.Contains("CookedAndroid/") && e.FullName.EndsWith(".xxx") && (pkgs == null || pkgs.Contains(System.IO.Path.GetFileNameWithoutExtension(e.Name), StringComparer.OrdinalIgnoreCase))).OrderByDescending(e => e.Length).Select(e => e.FullName).ToList();
    Count = names.Count; int next = -1;
    var ts = Enumerable.Range(0, threads).Select(_ => Task.Factory.StartNew(() => { using (var z = ZipFile.OpenRead(apk)) { int i; while ((i = Interlocked.Increment(ref next)) < names.Count) { string p = System.IO.Path.GetFileNameWithoutExtension(names[i]);
      try { var b = Survey.Entry(z, names[i]); foreach (var t in Tex.Parse(p, b, null)) { if (t.Fmt == null || !t.Fmt.StartsWith("PF_ASTC") || t.Levels.Count == 0) continue; try { Texture(p, t, b, true, true); } catch (Exception e) { lock (Gate) Errors.Add(p + " " + t.Path + ": " + e.Message); } }
        File.WriteAllBytes(System.IO.Path.Combine(cooked, p + ".xxx"), b); } catch (Exception e) { lock (Gate) Errors.Add(p + ": " + e.Message); } Interlocked.Increment(ref Done); } } }, TaskCreationOptions.LongRunning)).ToArray();
    Task.WaitAll(ts); side.Close();
    using (var w = new BinaryWriter(File.Create(System.IO.Path.Combine(outDir, "textures.tbl")))) { w.Write(0x58455442u); w.Write(table.Count); foreach (var e in table.OrderBy(e => e.Key)) { w.Write(e.Key); w.Write((uint)(e.Value[1] < 0 ? 0xffffffffu : (uint)e.Value[1])); w.Write((uint)e.Value[2] | ((uint)e.Value[0] << 28)); } } }
}
