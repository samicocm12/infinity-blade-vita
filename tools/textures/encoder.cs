using System; using System.Threading.Tasks;
// PVRTC1 2 bpp encoder for opaque, square, power-of-two images (experimental).
public static class PvrEnc {
  static void Axis(byte[] s,int W,int H,int bx,int by,float[] A,float[] B,int o){ double[] m=new double[3]; double[] c=new double[6]; int n=0; for(int y=by*4-1;y<by*4+5;y++) for(int x=bx*8-2;x<bx*8+10;x++){ int i=4*(((y+H)%H)*W+(x+W)%W); double r=s[i],g=s[i+1],b=s[i+2]; m[0]+=r;m[1]+=g;m[2]+=b; c[0]+=r*r;c[1]+=r*g;c[2]+=r*b;c[3]+=g*g;c[4]+=g*b;c[5]+=b*b; n++; }
    for(int k=0;k<3;k++) m[k]/=n; c[0]=c[0]/n-m[0]*m[0]; c[1]=c[1]/n-m[0]*m[1]; c[2]=c[2]/n-m[0]*m[2]; c[3]=c[3]/n-m[1]*m[1]; c[4]=c[4]/n-m[1]*m[2]; c[5]=c[5]/n-m[2]*m[2];
    double u=.58,v=.58,w=.58; for(int t=0;t<8;t++){ double a=c[0]*u+c[1]*v+c[2]*w, d=c[1]*u+c[3]*v+c[4]*w, e=c[2]*u+c[4]*v+c[5]*w; double l=Math.Sqrt(a*a+d*d+e*e); if(l<1e-6) break; u=a/l; v=d/l; w=e/l; } if(u+v+w<0){ u=-u; v=-v; w=-w; }
    double lo=1e9,hi=-1e9; for(int y=by*4;y<by*4+4;y++) for(int x=bx*8;x<bx*8+8;x++){ int i=4*(y*W+x); double t=(s[i]-m[0])*u+(s[i+1]-m[1])*v+(s[i+2]-m[2])*w; if(t<lo) lo=t; if(t>hi) hi=t; }
    double[] ax={u,v,w}; for(int k=0;k<3;k++){ A[o+k]=Cl(m[k]+ax[k]*lo); B[o+k]=Cl(m[k]+ax[k]*hi); } }
  static float Cl(double v){ return (float)(v<0?0:v>255?255:v); }
  static readonly float[] RV={0,.375f,.625f,1};
  static void Up(float[] c,int nx,int ny,int x,int y,float[] r,int o){ int X=x-4,Y=y-2,bx=X>=0?X/8:-1,by=Y>=0?Y/4:-1; float fx=(X-bx*8)/8f,fy=(Y-by*4)/4f; int x0=(bx+nx)%nx,x1=(bx+1)%nx,y0=(by+ny)%ny,y1=(by+1)%ny; int a=3*(y0*nx+x0),b=3*(y0*nx+x1),d=3*(y1*nx+x0),e=3*(y1*nx+x1); for(int k=0;k<3;k++) r[o+k]=(c[a+k]*(1-fx)+c[b+k]*fx)*(1-fy)+(c[d+k]*(1-fx)+c[e+k]*fx)*fy; }
  // Chooses the per-block mode and per-pixel weights; fills ua/ub with the upsampled colours.
  static void Modulate(byte[] s,int W,int H,int nx,int ny,float[] A,float[] B,float[] ua,float[] ub,byte[] q,bool[] alt,float[] mod){
    var one=new byte[W*H];
    Parallel.For(0,H,y=>{ for(int x=0;x<W;x++){ int i=y*W+x; Up(A,nx,ny,x,y,ua,3*i); Up(B,nx,ny,x,y,ub,3*i); double num=0,den=0; for(int k=0;k<3;k++){ double d=ub[3*i+k]-ua[3*i+k]; num+=d*(s[4*i+k]-ua[3*i+k]); den+=d*d; } double t=den<1e-3?0:num/den; one[i]=(byte)(t>.5?1:0); int b=0; double be=9; for(int j=0;j<4;j++){ if(j!=0&&j!=3&&x%8==0&&y%4==0) continue; double e=Math.Abs(RV[j]-t); if(e<be){ be=e; b=j; } } q[i]=(byte)b; } });
    Parallel.For(0,ny,by=>{ for(int bx=0;bx<nx;bx++){ double e0=0,e1=0; for(int y=by*4;y<by*4+4;y++) for(int x=bx*8;x<bx*8+8;x++){ int i=y*W+x; float w0=one[i],w1=((x^y)&1)==0?RV[q[i]]:.25f*(RV[q[y*W+(x+W-1)%W]]+RV[q[y*W+(x+1)%W]]+RV[q[((y+H-1)%H)*W+x]]+RV[q[((y+1)%H)*W+x]]); for(int k=0;k<3;k++){ double a=ua[3*i+k],d=ub[3*i+k]-a,p=s[4*i+k]; double r0=a+d*w0-p,r1=a+d*w1-p; e0+=r0*r0; e1+=r1*r1; } } bool m=e1<e0; alt[by*nx+bx]=m; if(!m) for(int y=by*4;y<by*4+4;y++) for(int x=bx*8;x<bx*8+8;x++) one[y*W+x]|=2; } });
    Parallel.For(0,H,y=>{ for(int x=0;x<W;x++){ int i=y*W+x; if(!alt[(y/4)*nx+x/8]){ q[i]=(byte)((one[i]&1)*3); mod[i]=one[i]&1; } else if(((x^y)&1)==0) mod[i]=RV[q[i]]; } });
    Parallel.For(0,H,y=>{ for(int x=0;x<W;x++) if(alt[(y/4)*nx+x/8]&&((x^y)&1)==1) mod[y*W+x]=.25f*(mod[y*W+(x+W-1)%W]+mod[y*W+(x+1)%W]+mod[((y+H-1)%H)*W+x]+mod[((y+1)%H)*W+x]); }); }
  static void Fit(byte[] s,int W,int H,int nx,int ny,float[] A,float[] B,float[] ua,float[] ub,float[] mod){
    var res=new float[3*W*H]; for(int i=0;i<W*H;i++) for(int k=0;k<3;k++) res[3*i+k]=s[4*i+k]-(ua[3*i+k]*(1-mod[i])+ub[3*i+k]*mod[i]);
    for(int pass=0;pass<2;pass++) for(int by=0;by<ny;by++) for(int bx=0;bx<nx;bx++){ int cx=bx*8+4,cy=by*4+2; double aa=1e-3,ab=0,bb=1e-3; double[] ra=new double[3],rb=new double[3];
      for(int dy=-3;dy<4;dy++) for(int dx=-7;dx<8;dx++){ int i=((cy+dy+H)%H)*W+(cx+dx+W)%W; double g=(1-Math.Abs(dx)/8.0)*(1-Math.Abs(dy)/4.0),pa=g*(1-mod[i]),pb=g*mod[i]; aa+=pa*pa; ab+=pa*pb; bb+=pb*pb; for(int k=0;k<3;k++){ ra[k]+=pa*res[3*i+k]; rb[k]+=pb*res[3*i+k]; } }
      double det=aa*bb-ab*ab; if(det<1e-4) continue; int o=3*(by*nx+bx); double[] da=new double[3],db=new double[3]; for(int k=0;k<3;k++){ float na=Cl(A[o+k]+(ra[k]*bb-rb[k]*ab)/det),nb=Cl(B[o+k]+(rb[k]*aa-ra[k]*ab)/det); da[k]=na-A[o+k]; db[k]=nb-B[o+k]; A[o+k]=na; B[o+k]=nb; }
      for(int dy=-3;dy<4;dy++) for(int dx=-7;dx<8;dx++){ int i=((cy+dy+H)%H)*W+(cx+dx+W)%W; double g=(1-Math.Abs(dx)/8.0)*(1-Math.Abs(dy)/4.0); for(int k=0;k<3;k++) res[3*i+k]-=(float)(g*((1-mod[i])*da[k]+mod[i]*db[k])); } } }
  static int Q(float v,int bits){ int m=(1<<bits)-1; int r=(int)(v*m/255f+.5f); return r<0?0:r>m?m:r; }
  public static byte[] Encode2(byte[] s,int W,int H,int rounds){ int nx=W/8,ny=H/4; var A=new float[3*nx*ny]; var B=new float[3*nx*ny]; Parallel.For(0,ny,by=>{ for(int bx=0;bx<nx;bx++) Axis(s,W,H,bx,by,A,B,3*(by*nx+bx)); });
    var ua=new float[3*W*H]; var ub=new float[3*W*H]; var mod=new float[W*H]; var q=new byte[W*H]; var alt=new bool[nx*ny]; for(int r=0;r<rounds;r++){ Modulate(s,W,H,nx,ny,A,B,ua,ub,q,alt,mod); Fit(s,W,H,nx,ny,A,B,ua,ub,mod); }
    var ca=new uint[nx*ny]; var cb=new uint[nx*ny]; for(int n=0;n<nx*ny;n++){ int r=Q(A[3*n],5),g=Q(A[3*n+1],5),b=Q(A[3*n+2],4); ca[n]=(uint)(0x8000|(r<<10)|(g<<5)|(b<<1)); A[3*n]=r*255f/31; A[3*n+1]=g*255f/31; A[3*n+2]=((b<<1)|(b>>3))*255f/31; r=Q(B[3*n],5); g=Q(B[3*n+1],5); b=Q(B[3*n+2],5); cb[n]=(uint)(0x8000|(r<<10)|(g<<5)|b); B[3*n]=r*255f/31; B[3*n+1]=g*255f/31; B[3*n+2]=b*255f/31; }
    Modulate(s,W,H,nx,ny,A,B,ua,ub,q,alt,mod); var d=new byte[8*nx*ny];
    for(int by=0;by<ny;by++) for(int bx=0;bx<nx;bx++){ int n=by*nx+bx,sh=0; uint m=0; for(int y=0;y<4;y++) for(int x=0;x<8;x++){ int v=q[(by*4+y)*W+bx*8+x]; if(!alt[n]){ if(v!=0) m|=1u<<sh; sh++; } else if(((x^y)&1)==0){ m|=(uint)v<<sh; sh+=2; } } if(alt[n]) m&=~1u; uint c=ca[n]|(cb[n]<<16)|(alt[n]?1u:0u); int o=8*Pvr.Twiddle(bx,by,nx,ny); BitConverter.GetBytes(m).CopyTo(d,o); BitConverter.GetBytes(c).CopyTo(d,o+4); }
    return d; }
  public static byte[] Bgra(byte[] a,int W,int x0,int y0,int n){ var r=new byte[4*n*n]; for(int y=0;y<n;y++) for(int x=0;x<n;x++){ int s=4*((y+y0)*W+x+x0),d=4*(y*n+x); r[d]=a[s+2]; r[d+1]=a[s+1]; r[d+2]=a[s]; r[d+3]=255; } return r; }
}
