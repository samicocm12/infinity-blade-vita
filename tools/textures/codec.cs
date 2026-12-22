using System; using System.Collections.Generic;
// ASTC LDR 2D decoder and PVRTC1 decoder. Output: RGBA8, row major.
public static class Astc {
  static readonly int[] L={2,3,4,5,6,8,10,12,16,20,24,32,40,48,64,80,96,128,160,192,256};
  static readonly int[] T={0,1,0,0,1,0,0,1,0,0,1,0,0,1,0,0,1,0,0,1,0}, Q={0,0,0,1,0,0,1,0,0,1,0,0,1,0,0,1,0,0,1,0,0}, B={1,0,2,0,1,3,1,2,4,2,3,5,3,4,6,4,5,7,5,6,8};
  static int IseBits(int n,int q){ return n*B[q]+(T[q]==1?(8*n+4)/5:0)+(Q[q]==1?(7*n+2)/3:0); }
  static int Get(byte[] d,int o,int pos,int n){ int v=0; for(int i=0;i<n;i++){ int p=pos+i; if(p<128) v|=((d[o+(p>>3)]>>(p&7))&1)<<i; } return v; }
  static void Ise(byte[] d,int pos,int end,int n,int q,int[] res){ int b=B[q]; int i=0; Func<int,int> rd=null; int p=pos; rd=k=>{ int v=0; for(int j=0;j<k;j++,p++) if(p<end) v|=((d[p>>3]>>(p&7))&1)<<j; return v; };
    if(T[q]==1){ while(i<n){ int m0=rd(b),t=rd(2),m1=rd(b); t|=rd(2)<<2; int m2=rd(b); t|=rd(1)<<4; int m3=rd(b); t|=rd(2)<<5; int m4=rd(b); t|=rd(1)<<7;
        int c,t0,t1,t2,t3,t4; if(((t>>2)&7)==7){ c=(((t>>5)&7)<<2)|(t&3); t4=t3=2; } else { c=t&31; if(((t>>5)&3)==3){ t4=2; t3=(t>>7)&1; } else { t4=(t>>7)&1; t3=(t>>5)&3; } }
        if((c&3)==3){ t2=2; t1=(c>>4)&1; t0=(((c>>3)&1)<<1)|(((c>>2)&1)&~((c>>3)&1)); } else if(((c>>2)&3)==3){ t2=2; t1=2; t0=c&3; } else { t2=(c>>4)&1; t1=(c>>2)&3; t0=(((c>>1)&1)<<1)|((c&1)&~((c>>1)&1)); }
        int[] r={(t0<<b)|m0,(t1<<b)|m1,(t2<<b)|m2,(t3<<b)|m3,(t4<<b)|m4}; for(int k=0;k<5&&i<n;k++) res[i++]=r[k]; } }
    else if(Q[q]==1){ while(i<n){ int m0=rd(b),t=rd(3),m1=rd(b); t|=rd(2)<<3; int m2=rd(b); t|=rd(2)<<5; int q0,q1,q2,c;
        if(((t>>1)&3)==3&&((t>>5)&3)==0){ int z=t&1; q2=(z<<2)|((((t>>4)&1)&~z)<<1)|(((t>>3)&1)&~z); q1=q0=4; } else { if(((t>>1)&3)==3){ q2=4; c=(((t>>3)&3)<<3)|((~(t>>5)&3)<<1)|(t&1); } else { q2=(t>>5)&3; c=t&31; } if((c&7)==5){ q1=4; q0=(c>>3)&3; } else { q1=(c>>3)&3; q0=c&7; } }
        int[] r={(q0<<b)|m0,(q1<<b)|m1,(q2<<b)|m2}; for(int k=0;k<3&&i<n;k++) res[i++]=r[k]; } }
    else while(i<n) res[i++]=rd(b); }
  static int Pat(string s,int m){ int v=0; foreach(char ch in s){ v<<=1; if(ch!='0') v|=(m>>(ch-'a'))&1; } return v; }
  static int[][] cu=new int[21][], wu=new int[12][];
  static Astc(){
    string[] cp=new string[21]; int[] cc=new int[21]; cp[4]="000000000";cc[4]=204; cp[7]="b000b0bb0";cc[7]=93; cp[10]="cb000cbcb";cc[10]=44; cp[13]="dcb000dcb";cc[13]=22; cp[16]="edcb000ed";cc[16]=11; cp[19]="fedcb000f";cc[19]=5;
    cp[6]="000000000";cc[6]=113; cp[9]="b0000bb00";cc[9]=54; cp[12]="cb0000cbc";cc[12]=26; cp[15]="dcb0000dc";cc[15]=13; cp[18]="edcb0000e";cc[18]=6;
    for(int q=4;q<21;q++){ cu[q]=new int[L[q]]; int b=B[q]; for(int v=0;v<L[q];v++){ if(cp[q]==null){ int x=0,left=8; while(left>0){ if(left>=b){ x=(x<<b)|v; left-=b; } else { x=(x<<left)|(v>>(b-left)); left=0; } } cu[q][v]=x; } else { int m=v&((1<<b)-1),D=v>>b,A=(m&1)==1?511:0; int t=D*cc[q]+Pat(cp[q],m); t^=A; cu[q][v]=(A&0x80)|(t>>2); } } }
    string[] wp=new string[12]; int[] wc=new int[12]; wp[4]="0000000";wc[4]=50; wp[7]="b000b0b";wc[7]=23; wp[10]="cb000cb";wc[10]=11; wp[6]="0000000";wc[6]=28; wp[9]="b0000b0";wc[9]=13;
    for(int q=0;q<12;q++){ wu[q]=new int[L[q]]; int b=B[q]; for(int v=0;v<L[q];v++){ int x; if(q==1) x=new[]{0,32,63}[v]; else if(q==3) x=new[]{0,16,32,47,63}[v]; else if(wp[q]==null){ x=0; int left=6; while(left>0){ if(left>=b){ x=(x<<b)|v; left-=b; } else { x=(x<<left)|(v>>(b-left)); left=0; } } } else { int m=v&((1<<b)-1),D=v>>b,A=(m&1)==1?127:0; int t=D*wc[q]+Pat(wp[q],m); t^=A; x=(A&0x20)|(t>>2); } wu[q][v]=x>32?x+1:x; } } }
  static int Part(int seed,int x,int y,int pc,bool small){ if(pc==1) return 0; if(small){ x<<=1; y<<=1; } seed+=(pc-1)*1024; uint p=(uint)seed; unchecked { p^=p>>15; p-=p<<17; p+=p<<7; p+=p<<4; p^=p>>5; p+=p<<16; p^=p>>7; p^=p>>3; p^=p<<6; p^=p>>17; }
    int[] s=new int[8]; for(int i=0;i<8;i++){ s[i]=(int)((p>>(4*i))&15); s[i]*=s[i]; } int a1,a2; if((seed&1)!=0){ a1=(seed&2)!=0?4:5; a2=pc==3?6:5; } else { a1=pc==3?6:5; a2=(seed&2)!=0?4:5; }
    for(int i=0;i<8;i++) s[i]>>=(i&1)==0?a1:a2; int a=(int)((s[0]*x+s[1]*y+(p>>14))&63), b=(int)((s[2]*x+s[3]*y+(p>>10))&63), c=(int)((s[4]*x+s[5]*y+(p>>6))&63), d=(int)((s[6]*x+s[7]*y+(p>>2))&63); if(pc<4) d=0; if(pc<3) c=0;
    return a>=b&&a>=c&&a>=d?0:b>=c&&b>=d?1:c>=d?2:3; }
  static int Cl(int v){ return v<0?0:v>255?255:v; }
  static void Bts(ref int a,ref int b){ b>>=1; b|=a&0x80; a>>=1; a&=0x3F; if((a&0x20)!=0) a-=0x40; }
  static bool Ends(int m,int[] c,int o,int[] e){ int[] v=new int[8]; Array.Copy(c,o,v,0,((m>>2)+1)*2); Action<int,int,int,int,int> S=(k,r,g,b,a)=>{ e[k]=Cl(r); e[k+1]=Cl(g); e[k+2]=Cl(b); e[k+3]=Cl(a); };
    switch(m){ case 0: S(0,v[0],v[0],v[0],255); S(4,v[1],v[1],v[1],255); return true;
      case 1: { int l=(v[0]>>2)|(v[1]&0xC0), h=l+(v[1]&0x3F); S(0,l,l,l,255); S(4,h,h,h,255); return true; }
      case 4: S(0,v[0],v[0],v[0],v[2]); S(4,v[1],v[1],v[1],v[3]); return true;
      case 5: Bts(ref v[1],ref v[0]); Bts(ref v[3],ref v[2]); S(0,v[0],v[0],v[0],v[2]); S(4,v[0]+v[1],v[0]+v[1],v[0]+v[1],v[2]+v[3]); return true;
      case 6: case 10: S(0,v[0]*v[3]>>8,v[1]*v[3]>>8,v[2]*v[3]>>8,m==6?255:v[4]); S(4,v[0],v[1],v[2],m==6?255:v[5]); return true;
      case 8: case 12: { int a0=m==8?255:v[6], a1=m==8?255:v[7]; if(v[1]+v[3]+v[5]>=v[0]+v[2]+v[4]){ S(0,v[0],v[2],v[4],a0); S(4,v[1],v[3],v[5],a1); } else { S(0,(v[1]+v[5])>>1,(v[3]+v[5])>>1,v[5],a1); S(4,(v[0]+v[4])>>1,(v[2]+v[4])>>1,v[4],a0); } return true; }
      case 9: case 13: { Bts(ref v[1],ref v[0]); Bts(ref v[3],ref v[2]); Bts(ref v[5],ref v[4]); int a0=255,a1=255; if(m==13){ Bts(ref v[7],ref v[6]); a0=v[6]; a1=v[6]+v[7]; } int r=v[0]+v[1],g=v[2]+v[3],b=v[4]+v[5]; if(v[1]+v[3]+v[5]>=0){ S(0,v[0],v[2],v[4],a0); S(4,r,g,b,a1); } else { S(0,(r+b)>>1,(g+b)>>1,b,a1); S(4,(v[0]+v[4])>>1,(v[2]+v[4])>>1,v[4],a0); } return true; } }
    return false; }
  public static int Bad;
  static bool Block(byte[] d,int o,int bw,int bh,byte[] px){
    int mode=Get(d,o,0,11); if((mode&0x1FF)==0x1FC){ if((mode&0x200)!=0) return false; for(int i=0;i<bw*bh;i++) for(int k=0;k<4;k++) px[4*i+k]=d[o+9+2*k]; return true; }
    int R=(mode>>4)&1,H=(mode>>9)&1,D=(mode>>10)&1,A=(mode>>5)&3,X,Y; if((mode&3)!=0){ R|=(mode&3)<<1; int b=(mode>>7)&3; switch((mode>>2)&3){ case 0: X=b+4;Y=A+2;break; case 1: X=b+8;Y=A+2;break; case 2: X=A+2;Y=b+8;break; default: b&=1; if((mode&0x100)!=0){ X=b+2;Y=A+2; } else { X=A+2;Y=b+6; } break; } }
    else { R|=((mode>>2)&3)<<1; if(((mode>>2)&3)==0) return false; int b=(mode>>9)&3; switch((mode>>7)&3){ case 0: X=12;Y=A+2;break; case 1: X=A+2;Y=12;break; case 2: X=A+6;Y=b+6;D=0;H=0;break; default: if(A==0){ X=6;Y=10; } else if(A==1){ X=10;Y=6; } else return false; break; } }
    int wn=X*Y*(D+1), wq=R-2+6*H; if(wq<0||wn>64||X>bw||Y>bh) return false; int wb=IseBits(wn,wq); if(wb<24||wb>96) return false;
    byte[] rev=new byte[16]; for(int i=0;i<128;i++) if(((d[o+((127-i)>>3)]>>((127-i)&7))&1)!=0) rev[i>>3]|=(byte)(1<<(i&7)); int[] w=new int[wn+5]; Ise(rev,0,wb,wn,wq,w); for(int i=0;i<wn;i++) w[i]=wu[wq][w[i]];
    int pc=Get(d,o,11,2)+1; if(pc==4&&D==1) return false; int below=128-wb, start, seed=0; int[] cem=new int[pc]; if(pc==1){ cem[0]=Get(d,o,13,4); start=17; } else { seed=Get(d,o,13,10); int c=Get(d,o,23,6); start=29; if((c&3)==0) for(int i=0;i<pc;i++) cem[i]=c>>2; else { int ex=3*pc-4; below-=ex; c|=Get(d,o,below,ex)<<6; int bc=(c&3)-1; for(int i=0;i<pc;i++) cem[i]=((bc+((c>>(2+i))&1))<<2)|((c>>(2+pc+2*i))&3); } }
    int ccs=-1; if(D==1){ below-=2; ccs=Get(d,o,below,2); } int cn=0; foreach(int c in cem) cn+=((c>>2)+1)*2; if(cn>18) return false; int cq=-1; for(int q=20;q>=4;q--) if(IseBits(cn,q)<=below-start){ cq=q; break; } if(cq<0) return false;
    byte[] blk=new byte[16]; Array.Copy(d,o,blk,0,16); int[] cv=new int[cn+5]; Ise(blk,start,start+IseBits(cn,cq),cn,cq,cv); for(int i=0;i<cn;i++) cv[i]=cu[cq][cv[i]];
    int[][] e=new int[pc][]; int at=0; for(int i=0;i<pc;i++){ e[i]=new int[8]; if(!Ends(cem[i],cv,at,e[i])) return false; at+=((cem[i]>>2)+1)*2; }
    int Ds=(1024+bw/2)/(bw-1), Dt=(1024+bh/2)/(bh-1), st=D+1;
    for(int y=0;y<bh;y++) for(int x=0;x<bw;x++){ int gs=(Ds*x*(X-1)+32)>>6, gt=(Dt*y*(Y-1)+32)>>6, js=gs>>4, fs=gs&15, jt=gt>>4, ft=gt&15, w11=(fs*ft+8)>>4, w10=ft-w11, w01=fs-w11, w00=16-fs-ft+w11, v0=js+jt*X; int w0=0,w1=0;
      for(int pl=0;pl<st;pl++){ int s=8; s+=w[v0*st+pl]*w00; if(w01!=0) s+=w[(v0+1)*st+pl]*w01; if(w10!=0) s+=w[(v0+X)*st+pl]*w10; if(w11!=0) s+=w[(v0+X+1)*st+pl]*w11; if(pl==0) w0=s>>4; else w1=s>>4; }
      int[] ep=e[Part(seed,x,y,pc,bw*bh<31)]; for(int k=0;k<4;k++){ int ww=k==ccs?w1:w0; px[4*(y*bw+x)+k]=(byte)((((ep[k]*257)*(64-ww)+(ep[4+k]*257)*ww+32)>>6)>>8); } }
    return true; }
  public static byte[] Decode(byte[] d,int W,int H,int bw,int bh){ var r=new byte[4*W*H]; int nx=(W+bw-1)/bw, ny=(H+bh-1)/bh; Bad=0; var px=new byte[4*bw*bh]; for(int by=0;by<ny;by++) for(int bx=0;bx<nx;bx++){ if(!Block(d,16*(by*nx+bx),bw,bh,px)){ Bad++; for(int i=0;i<px.Length;i++) px[i]=(byte)((i&3)==1?0:255); }
      for(int y=0;y<bh&&by*bh+y<H;y++) for(int x=0;x<bw&&bx*bw+x<W;x++) Buffer.BlockCopy(px,4*(y*bw+x),r,4*((by*bh+y)*W+bx*bw+x),4); } return r; }
}
public static class Pvr {
  public static int Twiddle(int bx,int by,int nx,int ny){ int m=Math.Min(nx,ny), v=by<bx?by:bx, t=0, sh=0; v=nx<ny?by:bx; for(int s=1,d=1;s<m;s<<=1,d<<=2,sh++){ if((by&s)!=0) t|=d; if((bx&s)!=0) t|=d<<1; } v>>=sh; return t|(v<<(2*sh)); }
  public static void ColA(uint c,int[] r,int o){ if((c&0x8000)!=0){ r[o]=(int)(c&0x7c00)>>10; r[o+1]=(int)(c&0x3e0)>>5; r[o+2]=(int)((c&0x1e)|((c&0x1e)>>4)); r[o+3]=15; } else { r[o]=(int)(((c&0xf00)>>7)|((c&0xf00)>>11)); r[o+1]=(int)(((c&0xf0)>>3)|((c&0xf0)>>7)); r[o+2]=(int)(((c&0xe)<<1)|((c&0xe)>>2)); r[o+3]=(int)(c&0x7000)>>11; } }
  public static void ColB(uint c,int[] r,int o){ c>>=16; if((c&0x8000)!=0){ r[o]=(int)(c&0x7c00)>>10; r[o+1]=(int)(c&0x3e0)>>5; r[o+2]=(int)(c&0x1f); r[o+3]=15; } else { r[o]=(int)(((c&0xf00)>>7)|((c&0xf00)>>11)); r[o+1]=(int)(((c&0xf0)>>3)|((c&0xf0)>>7)); r[o+2]=(int)(((c&0xf)<<1)|((c&0xf)>>3)); r[o+3]=(int)(c&0x7000)>>11; } }
  // Expands the low-resolution A or B colours to 8 bits at a pixel.
  public static void Up(int[] c,int nx,int ny,int bw,int x,int y,int[] res){ int X=x-bw/2, Y=y-2; int bx=X>=0?X/bw:-1, by=Y>=0?Y/4:-1, fx=X-bx*bw, fy=Y-by*4; int x0=(bx+nx)%nx, x1=(bx+1)%nx, y0=(by+ny)%ny, y1=(by+1)%ny; int a=4*(y0*nx+x0), b=4*(y0*nx+x1), e=4*(y1*nx+x0), f=4*(y1*nx+x1);
    for(int k=0;k<4;k++){ int v=(c[a+k]*(bw-fx)+c[b+k]*fx)*(4-fy)+(c[e+k]*(bw-fx)+c[f+k]*fx)*fy; if(bw==8) res[k]=k<3?(v>>7)+(v>>2):(v>>5)+(v>>1); else res[k]=k<3?(v>>6)+(v>>1):(v>>4)+v; } }
  static readonly int[] RV={0,3,5,8};
  public static byte[] Decode(byte[] d,int W,int H,int bpp){ int bw=bpp==2?8:4, nx=Math.Max(2,W/bw), ny=Math.Max(2,H/4); int PW=nx*bw, PH=ny*4; var A=new int[4*nx*ny]; var Bc=new int[4*nx*ny]; var mod=new byte[PW*PH]; var md=new byte[nx*ny]; var pt=new bool[bpp==4?PW*PH:0];
    for(int by=0;by<ny;by++) for(int bx=0;bx<nx;bx++){ int o=8*Twiddle(bx,by,nx,ny); uint m=BitConverter.ToUInt32(d,o), c=BitConverter.ToUInt32(d,o+4); int n=by*nx+bx; ColA(c,A,4*n); ColB(c,Bc,4*n); bool alt=(c&1)!=0;
      if(bpp==4) for(int y=0;y<4;y++) for(int x=0;x<4;x++,m>>=2){ int q=(int)(m&3), i=(by*4+y)*PW+bx*4+x; if(alt){ mod[i]=(byte)(q==0?0:q==3?8:4); pt[i]=q==2; } else mod[i]=(byte)RV[q]; }
      else if(!alt){ for(int y=0;y<4;y++) for(int x=0;x<8;x++,m>>=1) mod[(by*4+y)*PW+bx*8+x]=(byte)((m&1)!=0?8:0); }
      else { int kind=1; if((m&1)!=0){ kind=(m&(1u<<20))!=0?3:2; if((m&(1u<<21))!=0) m|=1u<<20; else m&=~(1u<<20); } if((m&2)!=0) m|=1; else m&=~1u; md[n]=(byte)kind; for(int y=0;y<4;y++) for(int x=0;x<8;x++) if(((x^y)&1)==0){ mod[(by*4+y)*PW+bx*8+x]=(byte)RV[m&3]; m>>=2; } } }
    var r=new byte[4*W*H]; var ca=new int[4]; var cb=new int[4];
    for(int y=0;y<H;y++) for(int x=0;x<W;x++){ int i=y*PW+x, w=mod[i]; if(bpp==2){ int k=md[(y/4)*nx+x/8]; if(k!=0&&((x^y)&1)==1){ int l=mod[y*PW+(x+PW-1)%PW], rr=mod[y*PW+(x+1)%PW], u=mod[((y+PH-1)%PH)*PW+x], dn=mod[((y+1)%PH)*PW+x]; w=k==1?(l+rr+u+dn+2)/4:k==2?(l+rr+1)/2:(u+dn+1)/2; } }
      Up(A,nx,ny,bw,x,y,ca); Up(Bc,nx,ny,bw,x,y,cb); int q=4*(y*W+x); for(int k=0;k<4;k++) r[q+k]=(byte)((ca[k]*(8-w)+cb[k]*w)>>3); if(bpp==4&&pt[i]) r[q+3]=0; }
    return r; }
}
public static class Img {
  public static double Psnr(byte[] a,byte[] b,int ch){ double s=0; long n=0; for(int i=0;i<a.Length;i+=4) for(int k=(ch==3?3:0);k<(ch==3?4:3);k++){ double d=a[i+k]-b[i+k]; s+=d*d; n++; } return s==0?99:10*Math.Log10(65025.0*n/s); }
  public static double Corr(byte[] a,byte[] b){ double sa=0,sb=0,aa=0,bb=0,ab=0; int n=a.Length/4; for(int i=0;i<a.Length;i+=4){ double x=a[i]*.3+a[i+1]*.59+a[i+2]*.11, y=b[i]*.3+b[i+1]*.59+b[i+2]*.11; sa+=x; sb+=y; aa+=x*x; bb+=y*y; ab+=x*y; } double va=aa-sa*sa/n, vb=bb-sb*sb/n; return va<n*0.5||vb<n*0.5?(Math.Abs(va-vb)<n*2?1:0):(ab-sa*sb/n)/Math.Sqrt(va*vb); }
}
