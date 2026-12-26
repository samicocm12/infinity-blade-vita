# For each package of the game, the pictures it needs from textures.bin, so that the loader can read them
# from the card while the package itself is loading (source/ahead.c). Only names and content hashes go in the file.
#   head: 'AHD1', packages, pictures;  package: hash of the name (FNV-1a, lower case, no extension), first, count;
#   picture: upper 32 bits of its hash in textures.tbl
param([Parameter(Mandatory)]$All, $Out = "$PSScriptRoot\..\..\assets\ahead.bin") # $All: the folder of the game's files, unpacked
$ErrorActionPreference = 'Stop'
$own = @'
using System; using System.Collections.Generic; using System.IO; using System.Linq; using System.Threading.Tasks;
public static class Ahead {
  public static uint Name(string s) { uint h = 2166136261; foreach (char c in s.ToLowerInvariant()) { h ^= (byte)c; h *= 16777619; } return h; }
  public static string Run(string all, string outFile) {
    var size = new Dictionary<ulong, long[]>();
    using (var r = new BinaryReader(File.OpenRead(Path.Combine(all, "textures.tbl")))) { r.ReadUInt32(); int n = r.ReadInt32(); for (int i = 0; i < n; i++) { ulong h = r.ReadUInt64(); uint o = r.ReadUInt32(), s = r.ReadUInt32(); size[h] = new long[] { o, s & 0xfffffff }; } }
    if (size.Keys.Select(h => (uint)(h >> 32)).Distinct().Count() != size.Count) throw new Exception("two pictures share the same short hash");
    var files = Directory.GetFiles(Path.Combine(all, "SwordGame", "CookedAndroid"), "*.xxx").OrderBy(f => f, StringComparer.OrdinalIgnoreCase).ToArray();
    var found = new List<ulong>[files.Length];
    Parallel.For(0, files.Length, new ParallelOptions { MaxDegreeOfParallelism = 4 }, i => {
      string p = Path.GetFileNameWithoutExtension(files[i]); var l = new List<ulong>(); found[i] = l;
      if (p.StartsWith("B_Wp_", StringComparison.OrdinalIgnoreCase)) return; // pieces for the hero's clothes, never sent as they are
      var b = File.ReadAllBytes(files[i]); var seen = new HashSet<ulong>();
      foreach (var t in Tex.Parse(p, b, null)) { if (t.Fmt == null || !t.Fmt.StartsWith("PF_ASTC")) continue;
        foreach (var v in t.Levels) { if ((v[4] & 0x21) != 0 || v[1] <= 0) continue;
          byte[] d; if ((v[4] & 2) != 0) d = Tex.Chunk(b, v[0]); else if ((v[4] & 0x1E) != 0) continue; else { d = new byte[v[1]]; Array.Copy(b, v[0], d, 0, v[1]); }
          if (d == null) continue; ulong h = Conv.Hash(d, 0, d.Length); long[] e; if (size.TryGetValue(h, out e) && e[0] != 0xffffffffL && seen.Add(h)) l.Add(h); } } });
    var keep = Enumerable.Range(0, files.Length).Where(i => found[i].Count > 0).ToArray();
    using (var w = new BinaryWriter(File.Create(outFile))) { w.Write(0x31444841u); w.Write(keep.Length); w.Write(keep.Sum(i => found[i].Count)); int at = 0;
      foreach (int i in keep) { w.Write(Name(Path.GetFileNameWithoutExtension(files[i]))); w.Write(at); w.Write(found[i].Count); at += found[i].Count; }
      foreach (int i in keep) foreach (ulong h in found[i]) w.Write((uint)(h >> 32)); }
    var used = new HashSet<ulong>(found.SelectMany(x => x));
    return string.Join("\n", keep.OrderByDescending(i => found[i].Sum(h => size[h][1])).Take(24).Select(i => string.Format("{0,9:n0} Ko {1,5} niveaux  {2}", found[i].Sum(h => size[h][1]) / 1024, found[i].Count, Path.GetFileNameWithoutExtension(files[i]))))
      + "\n" + files.Length + " paquets, " + keep.Length + " avec images, " + used.Count + " images du fichier atteintes sur " + size.Values.Count(e => e[0] != 0xffffffffL);
  }
}
'@ -split "`n"
# one source text, as in prepare.ps1: every "using" line first
$using = @(); $code = @()
foreach ($l in @(Get-ChildItem -LiteralPath $PSScriptRoot -Filter *.cs | ForEach-Object { [IO.File]::ReadAllLines($_.FullName) }) + $own) { if ($l -match '^using ') { $using += $l -split '(?<=;)' | ForEach-Object Trim | Where-Object { $_ } } else { $code += $l } }
Add-Type -TypeDefinition ((($using | Select-Object -Unique) + $code) -join "`n") -ReferencedAssemblies 'System.Core', 'System.IO.Compression', 'System.IO.Compression.FileSystem'
[Ahead]::Run($All, $Out); "$((Get-Item $Out).Length) octets"
