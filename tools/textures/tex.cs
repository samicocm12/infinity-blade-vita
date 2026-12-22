using System; using System.IO; using System.IO.Compression; using System.Linq; using System.Text; using System.Collections.Generic; using System.Threading; using System.Threading.Tasks;
// Read-only listing and extraction of UE3 (v788) Texture2D data from an APK/IPA.
public class TexInfo { public string Pkg, Path, Fmt, Err, Entry; public int W, H, Mips, Flags, Size; public long Off, Total; public byte[] Data; public List<int[]> Levels=new List<int[]>(); }
public static class Tex {
  class R { public byte[] b; public int p;
    public int I(){ int v=BitConverter.ToInt32(b,p); p+=4; return v; }
    public string S(){ int n=I(); if(n==0) return ""; if(n>0){ if(n>4096) throw new Exception("bad str"); var s=Encoding.ASCII.GetString(b,p,n-1); p+=n; return s; } n=-n; if(n>4096) throw new Exception("bad wstr"); var w=Encoding.Unicode.GetString(b,p,2*n-2); p+=2*n; return w; } }
  static byte[] Unpack(R r, byte[] b, int cf, int cc) {
    if(cc==0) return b; if(cf!=1) throw new Exception("compression "+cf);
    var ch=new int[cc][]; long max=0; for(int i=0;i<cc;i++){ ch[i]=new[]{r.I(),r.I(),r.I(),r.I()}; max=Math.Max(max,(long)ch[i][0]+ch[i][1]); }
    var d=new byte[max]; foreach(var c in ch){ var q=new R{b=b,p=c[2]}; q.I(); int bs=q.I(); q.I(); int ut=q.I(); int nb=(ut+bs-1)/bs; var cs=new int[nb]; var us=new int[nb]; for(int i=0;i<nb;i++){cs[i]=q.I(); us[i]=q.I();}
      int op=c[0], ip=q.p; for(int i=0;i<nb;i++){ using(var ds=new DeflateStream(new MemoryStream(b,ip+2,cs[i]-2),CompressionMode.Decompress)){ int got=0; while(got<us[i]){ int k=ds.Read(d,op+got,us[i]-got); if(k<=0) break; got+=k; } } ip+=cs[i]; op+=us[i]; } }
    return d; }
  // want: null lists everything; otherwise returns top-mip bytes for matching object paths.
  public static int MaxDim=4096; public static byte[] Chunk(byte[] b,int at){ var q=new R{b=b,p=at}; q.I(); int bs=q.I(); q.I(); int ut=q.I(); int nb=(ut+bs-1)/bs; var cs=new int[nb]; var us=new int[nb]; for(int i=0;i<nb;i++){cs[i]=q.I(); us[i]=q.I();} var d=new byte[ut]; int op=0, ip=q.p; for(int i=0;i<nb;i++){ using(var ds=new DeflateStream(new MemoryStream(b,ip+2,cs[i]-2),CompressionMode.Decompress)){ int got=0; while(got<us[i]){ int k=ds.Read(d,op+got,us[i]-got); if(k<=0) break; got+=k; } } ip+=cs[i]; op+=us[i]; } return d; }
  public static List<TexInfo> Parse(string pkg, byte[] b, HashSet<string> want) {
    var res=new List<TexInfo>();
    try {
      var r=new R{b=b}; if((uint)r.I()!=0x9E2A83C1u) throw new Exception("not a package");
      int v=r.I()&0xffff; r.I(); r.S(); r.I(); int nc=r.I(), no=r.I(), ec=r.I(), eo=r.I(), ic=r.I(), io=r.I(); r.I();
      if(v>=623){ r.I(); r.I(); r.I(); } if(v>=584) r.I(); r.p+=16; int g=r.I(); r.p+=12*g; r.I(); r.I(); int cf=r.I(), cc=r.I();
      var d=Unpack(r,b,cf,cc);
      r=new R{b=d,p=no}; var nm=new string[nc]; for(int i=0;i<nc;i++){ nm[i]=r.S(); r.p+=8; }
      r.p=io; var imp=new string[ic]; for(int i=0;i<ic;i++){ r.p+=20; int n=r.I(); r.I(); imp[i]=nm[n]; }
      r.p=eo; var cl=new int[ec]; var ou=new int[ec]; var en=new string[ec]; var sz=new int[ec]; var of=new int[ec];
      for(int i=0;i<ec;i++){ cl[i]=r.I(); r.I(); ou[i]=r.I(); int n=r.I(); int num=r.I(); en[i]=nm[n]+(num>0?"_"+(num-1):""); r.I(); r.p+=8; sz[i]=r.I(); of[i]=r.I(); r.I(); int k=r.I(); r.p+=4*k+20; }
      for(int i=0;i<ec;i++){
        string c=cl[i]<0?imp[-cl[i]-1]:cl[i]>0?en[cl[i]-1]:""; if(c!="Texture2D"&&c!="LightMapTexture2D"&&c!="ShadowMapTexture2D"&&c!="TerrainWeightMapTexture") continue;
        string path=en[i]; for(int o=ou[i];o>0;o=ou[o-1]) path=en[o-1]+"."+path;
        if(want!=null&&!want.Contains(path)) continue;
        var t=new TexInfo{Pkg=pkg,Path=path,Fmt="(default)",Entry=c}; res.Add(t);
        try {
          r.p=of[i]; int end=of[i]+sz[i]; r.I();
          while(true){ string pn=nm[r.I()]; r.I(); if(pn=="None") break; string pt=nm[r.I()]; r.I(); int ps=r.I(); r.I();
            if(pt=="BoolProperty"){ r.p+=1; continue; } if(pt=="StructProperty"){ r.p+=8; } if(pt=="ByteProperty"){ r.p+=8; if(ps==8){ string ev=nm[BitConverter.ToInt32(d,r.p)]; if(pn=="Format") t.Fmt=ev; } }
            r.p+=ps; if(r.p>end) throw new Exception("property overrun"); }
          for(int m=-1,mips=0;m<mips;m++){ // m==-1: source art bulk
            int fl=r.I(), cnt=r.I(), disk=r.I(), off=r.I(); int at=r.p; bool inl=(fl&0x21)==0; if(inl) r.p+=disk; if(r.p>end) throw new Exception("bulk overrun flags="+fl.ToString("X"));
            if(m<0){ mips=r.I(); if(mips<0||mips>16) throw new Exception("mips "+mips); t.Mips=mips; continue; }
            int w=r.I(), h=r.I(); t.Total+=cnt; t.Levels.Add(new[]{at,disk,w,h,fl,cnt}); if((want==null&&t.W==0)||(want!=null&&t.Data==null&&w<=MaxDim&&h<=MaxDim&&inl)){ t.W=w; t.H=h; t.Flags=fl; t.Size=cnt; t.Off=off; if(want!=null){ if((fl&0x1E)==0){ t.Data=new byte[disk]; Array.Copy(d,at,t.Data,0,disk); } else if((fl&2)!=0) t.Data=Chunk(d,at); } } }
        } catch(Exception e){ t.Err=e.Message; } }
    } catch(Exception e){ res.Add(new TexInfo{Pkg=pkg,Path="",Err=e.Message}); }
    return res; }
  public static List<TexInfo> Scan(string zip, string[] pkgs, string[] want, int threads) {
    var w=want==null?null:new HashSet<string>(want); var all=new List<TexInfo>(); List<string> names;
    using(var z=ZipFile.OpenRead(zip)) names=z.Entries.Where(e=>e.FullName.EndsWith(".xxx",StringComparison.OrdinalIgnoreCase)&&(pkgs==null||pkgs.Contains(System.IO.Path.GetFileNameWithoutExtension(e.Name),StringComparer.OrdinalIgnoreCase))).OrderByDescending(e=>e.Length).Select(e=>e.FullName).ToList();
    int next=-1; var ts=Enumerable.Range(0,threads).Select(_=>Task.Factory.StartNew(()=>{ using(var z=ZipFile.OpenRead(zip)){ int i; while((i=Interlocked.Increment(ref next))<names.Count){ var e=z.GetEntry(names[i]); var buf=new byte[e.Length]; using(var s=e.Open()){ int g=0; while(g<buf.Length){ int k=s.Read(buf,g,buf.Length-g); if(k<=0) break; g+=k; } } var l=Parse(System.IO.Path.GetFileNameWithoutExtension(e.Name),buf,w); lock(all) all.AddRange(l); } } },TaskCreationOptions.LongRunning)).ToArray(); Task.WaitAll(ts); return all; }
}
