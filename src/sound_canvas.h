// AVA OS — the canvas: a composition drawn as soft, grainy marks that move past a pen.
// This file is the picture only: a library of textures (what a sound is like to the touch), a few soft
// shapes made of them, and one small shader that draws them into a texture. What is drawn, and when, is
// decided in create_canvas.inc from what the model is really doing.
#pragma once
#include <cmath>
#include <cstdio>
#include <vector>
#include "glplat.h"

struct SoundCanvas {
    // ── the texture library ──
    enum Tex { Breath, Velvet, Silk, Water, Smoke, Felt, Sand, Dust, Glass, Rust, Weave, Ember, kTex };
    struct TexInfo { const char* name; const char* says; float a[3], b[3], grain; };
    static const TexInfo& info(int t) {
        static const TexInfo k[kTex] = {
            {"Breath", "air, almost nothing",        {0.55f, 0.66f, 1.00f}, {0.86f, 0.90f, 1.00f}, 0.35f},
            {"Velvet", "deep, warm and close",       {0.16f, 0.24f, 0.96f}, {0.28f, 0.72f, 1.00f}, 0.30f},
            {"Silk",   "long smooth threads",        {1.00f, 0.42f, 0.20f}, {1.00f, 0.80f, 0.36f}, 0.28f},
            {"Water",  "slow folds that move",       {0.06f, 0.52f, 0.86f}, {0.36f, 0.94f, 0.92f}, 0.30f},
            {"Smoke",  "drifts and curls",           {0.98f, 0.24f, 0.40f}, {1.00f, 0.60f, 0.46f}, 0.40f},
            {"Felt",   "soft, with short fibres",    {0.62f, 0.36f, 0.96f}, {0.96f, 0.56f, 0.92f}, 0.45f},
            {"Sand",   "fine and dry",               {0.94f, 0.60f, 0.24f}, {1.00f, 0.86f, 0.52f}, 0.85f},
            {"Dust",   "loose specks in the air",    {0.90f, 0.40f, 0.86f}, {0.56f, 0.60f, 1.00f}, 0.70f},
            {"Glass",  "clear, ringing",             {0.10f, 0.84f, 0.44f}, {0.86f, 1.00f, 0.32f}, 0.25f},
            {"Rust",   "rough and heavy",            {0.80f, 0.26f, 0.12f}, {1.00f, 0.58f, 0.22f}, 0.75f},
            {"Weave",  "a grid of small knots",      {0.08f, 0.70f, 0.62f}, {0.60f, 0.98f, 0.66f}, 0.40f},
            {"Ember",  "glowing, about to go out",   {1.00f, 0.18f, 0.28f}, {1.00f, 0.62f, 0.24f}, 0.60f}};
        return k[t < 0 || t >= kTex ? 0 : t];
    }
    enum Shape { Ribbon, Orb, Ring, Halo, Thread, Dot, Pen, Field, Disc, Form, Bead, Puck, Swell, Light, Wave, Ripple, Braid };      // Form: a solid made of spherical harmonics, one degree for each part of the spectrum
    struct Mark {
        int shape = Orb, tex = 0;
        float x = 0, y = 0, w = 10, h = 10;      // centre and half size, in points
        float a[3] = {1, 1, 1}, b[3] = {1, 1, 1};
        float alpha = 1, seed = 0, grain = 0.4f, p0 = 0, p1 = 0, scroll = 0, rot = 0, l[6] = {0};
        float turn[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; bool fine = false;      // Form: how it has been turned (rows, solid to view), and drawn closely (one large solid)
    };
    static constexpr int kHist = 512, kRows = 16;      // how loud each lane was, oldest first
    float hist[kRows][kHist] = {{0}};

    float bg[3] = {0.02f, 0.02f, 0.028f};
    float oct[3] = {0, 0, 0}; int uOct_ = -1, uCh_ = -1, uCc_ = -1; float ch[5] = {0}, chC[15] = {0};      // the bed's outline on the canvas: middle, and how far to its sides (0 = none)
    static float lum(const float* c) { return 0.30f * c[0] + 0.59f * c[1] + 0.11f * c[2]; }
    bool light() const { return lum(bg) > 0.38f; }      // ink on paper, or light in the dark
    GLuint texture() const { return tex_; }
    GLuint swatches() const { return swTex_; }

    // draw into a texture of w x h points at `scale` pixels a point. Leaves no framebuffer bound.
    bool render(const std::vector<Mark>& marks, float w, float h, float scale, float time) {
        if (!ready()) return false;
        const int pw = (int)(w * scale), ph = (int)(h * scale); if (pw < 8 || ph < 8) return false;
        target(tex_, fbo_, tw_, th_, pw, ph);
        static unsigned short px[kRows * kHist]; for (int r = 0; r < kRows; r++) for (int i = 0; i < kHist; i++) { const float v = hist[r][i]; px[r * kHist + i] = (unsigned short)(65535 * (v < 0 ? 0 : v > 1 ? 1 : v)); }
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, histTex_); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R16, kHist, kRows, 0, GL_RED, GL_UNSIGNED_SHORT, px); glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        draw(marks, fbo_, pw, ph, w, h, scale, time, bg, light());
        return true;
    }
    // every texture once, 4 x 3 cells, for the library and the buttons
    void makeSwatches(float scale) {
        if (swTex_ || !ready()) return;
        const float cw = 200, ch = 110; std::vector<Mark> m; int tw = 0, th = 0;
        for (int t = 0; t < kTex; t++) { Mark k; k.shape = Field; k.tex = t; k.x = (t % 4 + 0.5f) * cw; k.y = (t / 4 + 0.5f) * ch; k.w = cw / 2; k.h = ch / 2; k.seed = 3.1f * t + 1; const TexInfo& i = info(t); for (int c = 0; c < 3; c++) { k.a[c] = i.a[c]; k.b[c] = i.b[c]; } k.grain = i.grain; m.push_back(k); }
        const float dark[3] = {0.055f, 0.055f, 0.065f};
        target(swTex_, swFbo_, tw, th, (int)(cw * 4 * scale), (int)(ch * 3 * scale));
        draw(m, swFbo_, (int)(cw * 4 * scale), (int)(ch * 3 * scale), cw * 4, ch * 3, scale, 4.0f, dark, false);
    }

    void finish() const { glBindFramebuffer(GL_FRAMEBUFFER, fbo_); unsigned char p[4]; glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p); glBindFramebuffer(GL_FRAMEBUFFER, 0); }      // wait for the picture (timing only)
private:
    GLuint prog_ = 0, vao_ = 0, tex_ = 0, fbo_ = 0, histTex_ = 0, swTex_ = 0, swFbo_ = 0; int tw_ = 0, th_ = 0; bool failed_ = false;
    GLint u_[16] = {0};
    static void target(GLuint& t, GLuint& f, int& tw, int& th, int w, int h) {
        if (t && tw == w && th == h) return;
        if (!t) glGenTextures(1, &t);
        if (!f) glGenFramebuffers(1, &f);
        tw = w; th = h; glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, f); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0); glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    void draw(const std::vector<Mark>& marks, GLuint fbo, int pw, int ph, float w, float h, float scale, float time, const float* ground, bool ink) {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo); glViewport(0, 0, pw, ph); glDisable(GL_SCISSOR_TEST);
        glClearColor(ground[0], ground[1], ground[2], 1); glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(prog_); glBindVertexArray(vao_); glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD);
        if (ink) glBlendFunc(GL_ZERO, GL_SRC_COLOR); else glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_COLOR);
        glUniform2f(u_[0], w, h); glUniform1f(u_[1], time); glUniform1i(u_[2], ink ? 1 : 0); glUniform1f(u_[3], scale); glUniform3fv(uOct_, 1, oct); glUniform1fv(uCh_, 5, ch); glUniform3fv(uCc_, 5, chC); glUniform1i(u_[4], 0);
        for (const Mark& m : marks) {
            if (m.alpha < 0.004f || m.x + m.w + m.h < 0 || m.x - m.w - m.h > w) continue;
            glUniform4f(u_[5], m.x, m.y, m.w, m.h); glUniform3f(u_[6], m.a[0], m.a[1], m.a[2]); glUniform3f(u_[7], m.b[0], m.b[1], m.b[2]);
            glUniform4f(u_[8], m.alpha, m.seed, m.grain, m.scroll); glUniform2f(u_[9], m.p0, m.p1); glUniform1i(u_[10], m.shape); glUniform1i(u_[11], m.tex); glUniform1f(u_[12], m.rot); glUniform1fv(u_[13], 6, m.l); if (m.shape == Form || m.shape == Braid) { glUniformMatrix3fv(u_[14], 1, GL_FALSE, m.turn); glUniform1i(u_[15], m.fine); }
            if (m.shape >= Form) glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); else if (ink) glBlendFunc(GL_ZERO, GL_SRC_COLOR); else glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_COLOR);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
        glDisable(GL_BLEND); glBindVertexArray(0); glUseProgram(0); glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    bool ready() {
        if (prog_) return true;
        if (failed_) return false;
        static const char* vs = R"(#version 330 core
uniform vec2 uRes; uniform vec4 uBox; uniform float uRot; out vec2 q; out vec2 pt;
void main(){ q = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0; vec2 e = q * uBox.zw; float c = cos(uRot), s = sin(uRot); pt = uBox.xy + vec2(c*e.x - s*e.y, s*e.x + c*e.y); vec2 n = pt / uRes * 2.0 - 1.0; gl_Position = vec4(n.x, -n.y, 0, 1); })";
        static const char* fs = R"(#version 330 core
in vec2 q; in vec2 pt; out vec4 o;
uniform vec3 uOct; uniform float uCh[5]; uniform vec3 uCc[5]; uniform float uTime, uScale; uniform int uInk, uShape, uTex; uniform sampler2D uHist; uniform vec4 uBox, uM; uniform vec3 uA, uB; uniform vec2 uP; uniform float uL[6]; uniform mat3 uTurn; uniform int uFine;
float h1(vec2 p){ vec3 a = fract(vec3(p.xyx) * .1031); a += dot(a, a.yzx + 33.33); return fract((a.x + a.y) * a.z); }
float vn(vec2 p){ vec2 i = floor(p), f = fract(p); f = f*f*(3.-2.*f); return mix(mix(h1(i),h1(i+vec2(1,0)),f.x),mix(h1(i+vec2(0,1)),h1(i+vec2(1,1)),f.x),f.y); }
float fb(vec2 p){ float s=0., a=.5; for(int i=0;i<4;i++){ s+=a*vn(p); p=mat2(1.6,1.2,-1.2,1.6)*p+7.3; a*=.5; } return s/.9375; }
// what the surface is like, 0 bare .. 1 full. p is in points and travels with the sound
float surf(int t, vec2 p){
  float T = uTime;
  if(t==0) { vec2 k=p*vec2(.009,.022); return .10+.90*smoothstep(.24,.78,fb(k+vec2(fb(k*1.7+T*.03)*1.6,T*.05))); }
  if(t==1){ float w=fb(p*vec2(.007,.016)+vec2(0,T*.03)); return .22+.78*smoothstep(.22,.74,w)*(.72+.28*vn(p*vec2(.5,.9))); }
  if(t==2){ float w=fb(p*vec2(.006,.02))*18.; return .30+.70*pow(.5+.5*sin(p.y*.55+w)*vn(p*vec2(.012,.4)),1.2)+.12*vn(p*vec2(.03,1.1)); }
  if(t==3){ vec2 k=p*.018+vec2(fb(p*.012+T*.06),fb(p*.014-T*.05))*2.6; float r=fb(k); return .22+.78*smoothstep(.25,.8,abs(sin(r*9.))*.55+r*.5); }
  if(t==4){ vec2 k=p*.012; vec2 d=vec2(fb(k+T*.04),fb(k+5.2-T*.03)); return smoothstep(.18,.86,fb(k+2.8*d)); }
  if(t==5){ float a=fb(p*.03)*6.28; vec2 d=vec2(cos(a),sin(a)); float f=vn(vec2(dot(p,d)*.10,dot(p,vec2(-d.y,d.x))*.75)); return .28+.5*f+.3*fb(p*.05); }
  if(t==6){ float f=fb(p*.02); return clamp(.15+1.0*f*(.35+1.05*h1(floor(p*1.0))),0.,1.); }
  if(t==7){ vec2 g=p/7.; vec2 i=floor(g); vec2 c=vec2(h1(i),h1(i+9.1)); float r=.08+.34*h1(i+3.7)*h1(i+5.); return .14*fb(p*.03)+smoothstep(r,r*.25,length(fract(g)-.2-.6*c))*step(.35,h1(i+1.3)); }
  if(t==8){ float w=fb(p*.01)*3.; return .42+.34*sin(length(p*vec2(.055,.10))*1.7+w)+.25*fb(p*.02); }
  if(t==9){ float f=fb(p*.045); return smoothstep(.30,.66,f)*(.55+.45*vn(p*.42)); }
  if(t==10){ vec2 g=sin(p*vec2(.86,.86)); return .22+.5*fb(p*.018)+.42*g.x*g.y; }
  float f=fb(p*.03+vec2(0,T*.10)); vec2 g=p/11.+vec2(0,T*.12), i=floor(g); vec2 c=vec2(h1(i),h1(i+9.1)); return .15+pow(f,1.4)*.8+.8*step(.6,h1(i+1.3))*exp(-14.*dot(fract(g)-.25-.5*c,fract(g)-.25-.5*c));
}
// the five channels are the body: each is one slice of it, head at the top, feet at the bottom, and swells with its own sound
float slice(vec3 d,int k){ float a=atan(d.x,d.z+1e-4); return d.y-(float(k)-2.)*.37+.13*sin(a*2.+uTime*.35+float(k)*1.3)*(1.-smoothstep(.45,.95,d.x)); }
float rad(vec3 d){ float five=0.; if(uM.w>.5&&uShape==9) for(int k=0;k<5;k++){ float s=slice(d,k)/.165; float ed=abs(float(k)-2.); five+=(.07+.34*uCh[k])*(1.-.20*ed)*exp(-s*s); } d=uTurn*d; float f=0.; for(int l=1;l<=6;l++){ float k=float(l); vec3 a=normalize(vec3(sin(uM.y+k*2.1+uTime*.25),cos(uM.y*1.3+k*1.7),sin(k*3.+uTime*.17))); float x=dot(d,a),p0=1.,p1=x; for(int j=2;j<=l;j++){ float j1=float(j),t=((2.*j1-1.)*x*p1-(j1-1.)*p0)/j1; p0=p1; p1=t; } f+=uL[l-1]*p1; } return five>0.?.50*(1.+uP.x*f*.95+five):.60*(1.+uP.x*f); }
float ff(vec3 p){ float r=rad(normalize(p)); if(r>.66) r=.66+.29*(1.-exp(-(r-.66)/.29)); return length(p)-r; }      // long arms ease off before the edge, so nothing is ever cut
void paint(){
  float dk=float(1-uInk);
  if(uShape==15){ float r=length(q), a=0.; if(r>1.){ o=vec4(0.); return; }      // a sphere giving off its sound: soft rings of light that leave it one after another, widen and dissolve. uP.x: seconds since it was struck, uP.y: how much it still sounds
    for(int j=0;j<3;j++){ float t=uP.x-float(j)*1.1; if(t<0.) continue; float ph=fract(t/3.3), e=1.-pow(1.-ph,1.7), w=.07+.15*ph, x=(r-.12-.74*e)/w; a+=exp(-x*x)*pow(1.-ph,1.6)*smoothstep(0.,.10,ph); }
    float core=exp(-r*r*9.)*(.55+.25*sin(uP.x*5.7)*uP.y); float v=(a*.62+core*.60)*uP.y*(1.-smoothstep(.72,1.,r))*uM.x; vec3 c=mix(uA,uB,clamp(core*.8+a*.25,0.,1.)); o=vec4(c*v,v*mix(.85,.25,dk)); return; }
  if(uShape==10){ float r=length(q)/.45, al=smoothstep(1.,.93,r)*uM.x; vec3 n=vec3(q/.45,sqrt(max(0.,1.-r*r))); float df=max(0.,dot(n,normalize(vec3(-.45,-.55,.70)))), sp=pow(max(0.,dot(n,normalize(vec3(-.32,-.42,.85)))),26.);      // a glossy bead, and the light it gives off
    vec3 c=mix(uA*.16,uA,df)+uB*pow(df,3.)*.55+vec3(1.)*sp*.85+uB*uP.y*.5; o=vec4(clamp(c,0.,1.)*al+uA*(uM.x-al)*(.10+.75*uP.y)*exp(-dot(q,q)*4.5)*(1.-smoothstep(.7,1.,length(q)))*dk,al); return; }
  if(uShape==11){ vec2 t=(q-vec2(0.,-.10))/vec2(.60,.30); float e=length(t), yb=.18+.30*sqrt(max(0.,1.-t.x*t.x)), tp=smoothstep(1.,.96,e), sd=step(abs(q.x),.595)*step(-.10,q.y)*smoothstep(yb+.02,yb-.01,q.y);      // a drum hit: a thick coin lying flat
    vec3 c=mix(uA*.42*(1.-.35*step(.5,fract((q.y-yb)*7.))),mix(uA*.8,uB,exp(-dot(t-vec2(-.25,-.3),t-vec2(-.25,-.3))*2.2)),tp); float al=max(tp,sd)*uM.x; o=vec4(clamp(c+uB*uP.y*.35,0.,1.)*al+uA*(uM.x-al)*(.12+.6*uP.y)*exp(-dot(q,q)*4.)*(1.-smoothstep(.7,1.,length(q)))*dk,al); return; }
  if(uShape==12){ float u=q.x*.5+.5, lv=0.; for(int i=-5;i<=5;i++) lv+=texture(uHist,vec2(uP.y+u*(1.-uP.y)+float(i)*.0045,(uP.x+.5)/16.)).r; lv/=11.; lv=smoothstep(.16,.86,lv);      // a held sound: layers inside layers, as thick as it is loud
    float px=uM.w+q.x*uBox.z, wv=sin(px*.011+uM.y)*.5+sin(px*.023+uM.y*3.)*.3, th=.90*lv+.001, y=q.y/th, fd=smoothstep(.36,.62,u)*uM.x*smoothstep(0.,.06,lv), aa=fwidth(y)*1.5;
    float ot=smoothstep(1.,1.-aa,abs(y)); float yi=(y+.10*wv)/.52, inn=smoothstep(1.,1.-aa*2.,abs(yi)), b=floor((yi*.5+.5)*8.)/7.; float hi=exp(-pow((yi+.52+.10*wv)*5.,2.));
    vec3 c=mix(uA*.55,mix(mix(uA,uB,.35),uA*.45,b)+vec3(1.)*hi*.45,inn); float al=(ot*.34+inn*.58)*fd; o=vec4(clamp(c,0.,1.)*al+uA*fd*.16*exp(-q.y*q.y*5.)*(1.-smoothstep(.6,1.,abs(q.y)))*dk*lv,al); return; }
  if(uShape==13){ float y=q.y, g=0., w=0.; if(uP.x>.01) y=abs(y)>.0?sign(y)*(abs(y)-uP.x):y; for(int k=0;k<5;k++){ float c=uM.w*(float(k)-2.), v=texture(uHist,vec2(.997,(float(k)+.5)/16.)).r; g+=v*exp(-pow((y-c)/.13,2.)); w+=v*exp(-pow((y-c)/.26,2.)); } if(uP.y>0.){ g*=mix(1.,.16,uP.y); w*=mix(1.,.20,uP.y); } g=min(g,1.3); w=min(w,1.3);      // now: a thin line, and light where it sounds
    float en=1.-smoothstep(.80,1.,abs(q.y)), x=abs(q.x), sx=1.-smoothstep(.6,1.,x), ln=exp(-pow(q.x*uBox.z/(.85*max(1.,uScale*.5)),2.)); float br=g*exp(-pow(x/(.035+.05*g),1.5)), wd=w*exp(-x*x*9.)*sx; vec3 c=uA*(ln*.9)*en+(vec3(1.)*br*.95+uB*wd*.55)*en*dk; o=vec4(min(c,vec3(1.)),clamp(max(ln*.9,br*dk),0.,1.)*en); return; }
  if(uShape==16){ float X=uBox.x+q.x*uBox.z, Y=q.y*uBox.w, pen=uL[2], S=uP.x, u=X/pen, G=uL[1], jn=smoothstep(.13,.70,u)*uP.y, sum=0., clear=1., cr=0., near=0., lvA=0.; vec3 mixc=vec3(0.), line=vec3(0.); float calm=uOct.z>0.?1.-smoothstep(.80,1.25,abs(X-uOct.x)/uOct.z):1.;      // five channels felt as one: they leave their rows and wind round each other into the now
    float past=1.-smoothstep(0.,3.*S,X-pen), f=smoothstep(.10,.34,u)*past*uM.x;
    for(int k=0;k<5;k++){ float z=float(k), e=2.; vec3 c=k<3?uTurn[k]:(k==3?uA:uB); float y[2];
      float rw=((k<3?13.:3.)+z+.5)/16., ln=mod(floor(uL[0]/pow(8.,z)+.001),8.);
      for(int i=0;i<2;i++){ float x=X+float(i)*e, uu=x/pen, j=smoothstep(.13,.70,uu)*uP.y; y[i]=(texture(uHist,vec2(x/(2.*uBox.z),rw)).r-.5)*8.*G+(texture(uHist,vec2(min(uu,.998),(8.5+z)/16.)).r*2.-1.)*uL[3]*(1.-.45*j)*calm; }
      float lv=0.; for(int i=-1;i<=1;i++) lv+=texture(uHist,vec2(min(uL[4]+min(u,1.)*(1.-uL[4]),.997)+float(i)*.012,(ln+.5)/16.)).r; lv/=3.; lvA+=lv*.2;
      float sl=(y[1]-y[0])/e, d=abs(Y-y[0])/sqrt(1.+sl*sl), dep=.5+.5*cos(X/S*.0125+uTime*.2+z*2.5133), fr=mix(1.,.45+.55*dep,jn);
      float core=exp(-pow(d/((.85+.5*lv)*S),2.))*fr, g=.34*exp(-d/(3.2*S))+(.09+.13*lv)*exp(-d/((10.+16.*lv)*S)), wide=(.05+.20*lv)*exp(-pow(d/((26.+40.*lv)*S),2.))*(.35+.65*jn), w=g+wide;
      vec3 lc=.25+.75*c; line+=mix(c*.6,mix(lc,vec3(1.),.55),dk)*core; cr=max(cr,core); mixc+=c*w; sum+=w; clear*=1.-min(.9,w); near+=exp(-pow(d/(9.*S),2.)); }
    vec3 col=mixc/max(sum,1e-4); float body=1.-clear, meet=smoothstep(1.1,2.6,near)*jn*.30;      // where they cross, their light runs into one color and lifts
    float dx=(X-pen)/S, dy=Y/(G*1.25), bl=(.07+.26*lvA)*exp(-dy*dy)*(.60*exp(-abs(dx)/16.)+.40*exp(-dx*dx/9000.))*uM.x*uP.y*(.92+.08*sin(uTime*1.1)); vec3 bc=mix(col,vec3(1.),.35);
    if(uInk==1){ float a=clamp(cr*f+body*.42*f+bl*.5,0.,1.); o=vec4(line*f*.9+col*.80*(body*.42*f+bl*.5),a); o.rgb=min(o.rgb,vec3(a)); }
    else o=vec4(line*f+(mix(col,.3+.7*col,.4)*body*.85+vec3(1.)*meet)*f+bc*bl,clamp(cr*f,0.,1.)*.8); return; }
  if(uShape==14){ float u=q.x*.5+.5, r=(uP.x+.5)/16., e=1.5/512.; float v=texture(uHist,vec2(u,r)).r*2.-1., s=(texture(uHist,vec2(u+e,r)).r-texture(uHist,vec2(u-e,r)).r)*2.*uBox.w/(4.*e*uBox.z);      // a channel's own wave, as the bed gets it
    float k=abs(q.y-v)*uBox.w/sqrt(1.+s*s), f=smoothstep(.10,.42,u)*uM.x, core=exp(-pow(k/(.95*uP.y),2.)), g=.34*exp(-k/(2.6*uP.y))+.13*exp(-k/(9.*uP.y)); vec3 w=mix(uA*.55,mix(uB,vec3(1.),.75),dk); o=vec4(w*core*f+uB*g*f*dk,clamp(core+(1.-dk)*g*.5,0.,1.)*f); if(uInk==1) o.rgb+=uA*g*.5*f; return; }
  if(uShape==9&&uFine==1){ float r=length(q); if(r>.99){ o=vec4(0.); return; }      // one large solid: walk in from the front until the surface is met
    float z=1., pz=1., near=9.; bool hit=false; for(int i=0;i<44;i++){ float f=ff(vec3(q,z)); near=min(near,f); if(f<0.){ hit=true; break; } pz=z; z-=clamp(f*.55,.012,.10); if(z<-1.) break; }
    if(hit) for(int i=0;i<6;i++){ float m=.5*(z+pz); if(ff(vec3(q,m))<0.) z=m; else pz=m; }
    float px=2.2/(uBox.z*uScale), al=(hit?1.:1.-smoothstep(0.,px*1.5,near))*uM.x, hl=(1.-al)*(.05+uP.y*.30)*exp(-r*r*5.)*(1.-smoothstep(.6,.99,r));
    if(!hit&&al<.004){ o=vec4(uB*hl,0.); return; } if(!hit) z=0.; vec3 p=vec3(q,z); vec2 e=vec2(.012,0.); float f0=ff(p); vec3 n=normalize(vec3(ff(p+e.xyy)-f0,ff(p+e.yxy)-f0,ff(p+e.yyx)-f0)), w=uTurn*normalize(p+vec3(0.,0.,1e-4)); if(!hit) n=normalize(vec3(n.xy,.05));
    float df=.5+.5*dot(n,normalize(vec3(-.45,-.65,.62))), rim=pow(1.-max(0.,n.z),3.), sp=pow(max(0.,dot(n,normalize(vec3(-.3,-.45,.85)))),34.), dp=smoothstep(.12,.62,length(p)), t=fb(w.xy*9.+w.z*6.+uM.y), gr=(h1(floor(pt*uScale))-.5)*.13;
    vec3 A=uA, B=uB, cord=vec3(0.); if(uM.w>.5){ float g=clamp(.5-p.y*.85+p.x*.35+w.x*.10,0.,1.); vec3 md=vec3(.20,.46,1.); A=g<.5?mix(uB,md,g*2.):mix(md,uA,g*2.-1.); B=mix(A,vec3(1.),.22);
      vec3 pd=normalize(p+vec3(0.,0.,1e-4)), cs=vec3(0.); float ws=1e-3; for(int k=0;k<5;k++){ float s=slice(pd,k), b=exp(-s*s/.022); cs+=uCc[k]*b; ws+=b; cord+=(mix(uCc[k],vec3(1.),.55))*exp(-s*s/.00055)*(.30+.70*uCh[k]); } A=mix(A,cs/ws,.55*min(1.,ws)); }      // one body, from one colour into another
    vec3 c=mix(A*.10,mix(A,B,.35),df*df)*(.35+.65*dp)*(.80+.40*t)+B*rim*.34+vec3(1.)*sp*.50+B*uP.y*.18+cord*(.35+.65*max(0.,n.z)); o=vec4(clamp(c+gr*c,0.,1.)*al+uB*hl,al); return; }
  if(uShape==9){ float r=length(q); if(r>.98){ o=vec4(0.); return; } if(r>.90&&uInk==1){ o=vec4(0.); return; } float z=sqrt(max(0.,.36-r*r)), R=.6; vec3 d; float cov=-1.; if(uBox.z<40.){ float mn=9., zb=0., zz=.99; for(int i=0;i<30;i++){ float g=ff(vec3(q,zz)); if(g<mn){ mn=g; zb=zz; } if(g<0.) break; zz-=.066; } if(mn<0.){ float hi=zb+.066, lo=zb; for(int i=0;i<5;i++){ float c=.5*(hi+lo); if(ff(vec3(q,c))<0.) lo=c; else hi=c; } zb=lo; } cov=smoothstep(.055,-.005,mn); z=zb-.02; } else for(int i=0;i<2;i++){ d=normalize(vec3(q,z+.001)); R=rad(d); z=sqrt(max(0.,R*R-r*r)); }
    float al=(cov>=0.?cov:smoothstep(0.,.035,R-r))*uM.x; if(al<.004&&uP.y<.02){ o=vec4(0.); return; } vec3 p=vec3(q,z+.02); vec2 e=vec2(.03,0.); float f0=ff(p); vec3 n=normalize(vec3(ff(p+e.xyy)-f0,ff(p+e.yxy)-f0,ff(p+e.yyx)-f0));
    float t=surf(uTex,q*46.+uM.y*31.), df=max(0.,dot(n,normalize(vec3(-.45,-.65,.62)))), rim=pow(1.-max(0.,n.z),2.5), sp=pow(max(0.,dot(n,normalize(vec3(-.3,-.45,.85)))),28.); float gr=(h1(floor(pt*uScale))-.5)*.16;
    vec3 c=mix(uA*.35,uB,df)*(.62+.45*t)+uB*rim*.55+vec3(1.)*sp*.55+uB*uP.y*.35; float hl=(1.-al)*uP.y*.35*exp(-r*r*5.)*float(1-uInk); o=vec4(clamp(c+gr*c,0.,1.)*al+uB*hl,al); return; }
  vec2 d = q * uBox.zw; float m = 0., mixc = 0.; vec2 p = d + uM.y * 97.; float bite = .55, spray = uM.z;
  if(uShape==0){                                       // a ribbon as thick as the sound was loud
    float u = q.x*.5+.5, lv = 0.; for(int i=-3;i<=3;i++) lv += texture(uHist, vec2(uP.y + u*(1.-uP.y) + float(i)*.0022, (uP.x+.5)/16.)).r; lv/=7.;
    p = vec2(uM.w + d.x + uM.y, d.y + uM.y*13.); float wob = (fb(vec2(p.x*.008, uM.y))-.5)*.35;
    float th = .10 + .80*lv; float y = (q.y - wob*lv)/th; m = exp(-y*y*1.7) * smoothstep(.0,.22,lv); m *= (.35+.85*lv) * smoothstep(0.,.42,u) * (.80+.35*fb(vec2(p.x*.006,uM.y*3.))); mixc = .42 - y*.42 + lv*.35; bite=.32; }
  else if(uShape==1){ float r=length(q); r*=1.+.16*(fb(q*2.+uM.y)-.5); m=exp(-r*r*4.6)*1.15; mixc=1.-r*1.1-q.y*.25; }
  else if(uShape==2){ float r=length(q); float k=(r-.86)*uBox.z/uP.x; m=.9*exp(-k*k)+.10*exp(-abs(r-.86)*9.)+uP.y*exp(-pow(r/.86,6.)); mixc=.5; bite=.08; spray*=.4; }
  else if(uShape==8){ float r=length(q); m=.92*smoothstep(.80,.74,r)+.30*exp(-pow(max(0.,r-.6)*4.,2.)); mixc=.4; bite=.12; spray*=.35; }
  else if(uShape==3){ float r=length(q); m=pow(max(0.,1.-r),2.); mixc=.8; bite=0.; spray*=.5; }
  else if(uShape==4){ float e=max(0.,abs(d.x)-(uBox.z-uBox.w)); float k=length(vec2(e,d.y))/uP.x; m=.95*exp(-k*k*1.4)+uP.y*exp(-pow(k*uP.x/uBox.w,2.)*5.); mixc=.9; bite=.12; spray=.25; }
  else if(uShape==5){ float r=length(q); m=smoothstep(.62,.30,r)+.22*exp(-r*r*3.); mixc=.7; bite=0.; spray=.15; }
  else if(uShape==6){ float y=q.y, lv=0., g=0.; if(uP.x>.01) y=abs(y)>.0?sign(y)*(abs(y)-uP.x):y; for(int k=0;k<5;k++){ float c=uM.w*(float(k)-2.), v=texture(uHist,vec2(.997,(float(k)+.5)/16.)).r; float z=(y-c)/(.5*uM.w+.05+.10*v); lv=max(lv,(.25+.75*v)*(1.-smoothstep(.75,1.,abs(z)))); g+=v*exp(-pow((y-c)/.20,2.)); } float w=(.020+.085*lv+.05*g)*(1.-.8*smoothstep(.6,1.,abs(q.y))); float k=abs(q.x)/w; m=.98*exp(-pow(k,2.6))+.42*exp(-abs(q.x)*(7.-2.5*min(g,1.5)))*min(1.,g+.15)*(1.-smoothstep(.5,1.,abs(y))); m=max(m,.75*exp(-pow(q.x*uBox.z/.8,2.))*(1.-smoothstep(.8,1.,abs(q.y)))); m*=(1.-smoothstep(.7,1.,abs(q.x)))*(1.-smoothstep(.70,1.,abs(q.y))); mixc=.4; bite=.10; spray=.5; }
  else { vec2 e=abs(q); m=1.05*(1.-.55*dot(e*e,e*e)); mixc=.5-q.y*.4+.2*q.x; }
  float s = surf(uTex, p); float a = m * mix(1., .25+1.25*s, bite); a *= smoothstep(0.,.35, m*1.35 - (1.-s)*bite*.55);
  // the tooth of the paper: still while the sound moves over it
  vec2 g = floor(pt*uScale/max(1.,uScale*.6)); float n = h1(g), n2 = h1(g*.5+31.);
  float a1 = clamp(a*uM.x,0.,1.); a1 = clamp(a1 + (mix(n,n2,.35)-.5)*spray*2.1*sqrt(a1*(1.-a1)+.0004), 0., 1.) * smoothstep(0.,.02,a1);
  vec3 c = mix(uA,uB,clamp(mixc*.75+.35*(s-.4)*bite*2.,0.,1.));
  o = uInk==1 ? vec4(mix(vec3(1.), c, a1), 1.) : vec4(c*a1, 1.);
}
// inside the bed's outline sound has its color; outside it everything fades to black and white
void main(){ paint(); if(uOct.z>0.){ vec2 d=abs(pt-uOct.xy); float e=max(max(d.x,d.y),(d.x+d.y)*.7071)/uOct.z, k=1.-smoothstep(.86,1.16,e); o.rgb=mix(vec3(dot(o.rgb,vec3(.30,.55,.15))*(uInk==1?1.:.80)),o.rgb,k); } })";
        auto sh = [&](GLenum k, const char* src) { GLuint s = glCreateShader(k); glShaderSource(s, 1, &src, nullptr); glCompileShader(s); GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok); if (!ok) { char l[1024]; glGetShaderInfoLog(s, sizeof l, nullptr, l); fprintf(stderr, "[canvas] %s\n", l); failed_ = true; } return s; };
        const GLuint v = sh(GL_VERTEX_SHADER, vs), f = sh(GL_FRAGMENT_SHADER, fs); if (failed_) return false;
        prog_ = glCreateProgram(); glAttachShader(prog_, v); glAttachShader(prog_, f); glLinkProgram(prog_); glDeleteShader(v); glDeleteShader(f);
        GLint ok = 0; glGetProgramiv(prog_, GL_LINK_STATUS, &ok); if (!ok) { failed_ = true; glDeleteProgram(prog_); prog_ = 0; fprintf(stderr, "[canvas] link failed\n"); return false; }
        static const char* n[16] = {"uRes", "uTime", "uInk", "uScale", "uHist", "uBox", "uA", "uB", "uM", "uP", "uShape", "uTex", "uRot", "uL", "uTurn", "uFine"}; uOct_ = glGetUniformLocation(prog_, "uOct"); uCh_ = glGetUniformLocation(prog_, "uCh"); uCc_ = glGetUniformLocation(prog_, "uCc");
        for (int i = 0; i < 16; i++) u_[i] = glGetUniformLocation(prog_, n[i]);
        glGenVertexArrays(1, &vao_); glGenTextures(1, &histTex_); glBindTexture(GL_TEXTURE_2D, histTex_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return true;
    }
};
