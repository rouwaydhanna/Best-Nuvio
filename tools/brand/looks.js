// The four Roroflix looks. Every picture is a pure function of time in a
// 1920x1080 space, so the same numbers can be redrawn by the TV app.
const W=1920,H=1080,BEAT=[.5,.95,1.4],OUT=2.5,END=3.15;
const clamp=(v,a=0,b=1)=>Math.min(b,Math.max(a,v)),mix=(a,b,k)=>a+(b-a)*k;
const seg=(t,a,b)=>clamp((t-a)/(b-a)),ease=x=>x*x*(3-2*x),soft=x=>1-(1-x)**3;
const pop=x=>x<=0?0:x>=1?1:1+2.9*(x-1)**3+1.9*(x-1)**2;      // overshoots, then rests
const TAU=Math.PI*2;
const path=s=>new Path2D(s);
for(const f in GLYPHS)for(const c in GLYPHS[f])GLYPHS[f][c][0]=path(GLYPHS[f][c][0]);

function fill(c,col){c.fillStyle=col;c.fillRect(0,0,W,H)}
function disc(c,x,y,r){c.beginPath();c.arc(x,y,Math.max(0,r),0,TAU);c.fill()}
function box(c,x,y,w,h,r){c.beginPath();c.roundRect(x,y,w,h,r)}
function tri(c,x,y,r){ // rounded play triangle, r = centre to corner
  c.save();c.lineJoin='round';c.lineWidth=r*.42;c.strokeStyle=c.fillStyle;const q=r*.76;c.beginPath();
  for(let i=0;i<3;i++){const a=i*TAU/3;c.lineTo(x+q*Math.cos(a),y+q*Math.sin(a))}c.closePath();c.fill();c.stroke();c.restore()}
function at(c,x,y,s,f,sy=s){c.save();c.translate(x,y);c.scale(s,sy);f(c);c.restore()}

/* ---------- Eyes ---------- */
// g ground, ink letters, dot the triangle on the i, e the two eyes, p pupil,
// s the play sign in the pupil, dark the letters on the app's own dark pages.
// Optional: pr pupil size, ir iris size, hu size of the play sign, lid color,
// ball(c,n) and iris(c) paint an eye in a circle of radius 1, back(c,w,h) the
// ground, inkAt(c,x) letters that are not one flat color, halo light around the eyes.
const stops=(g,l)=>{l.forEach(([k,v])=>g.addColorStop(k,v));return g};
const lin=(c,x0,y0,x1,y1,l)=>stops(c.createLinearGradient(x0,y0,x1,y1),l),rad=(c,x0,y0,r0,x1,y1,r1,l)=>stops(c.createRadialGradient(x0,y0,r0,x1,y1,r1),l);
const unit=(c,f)=>{c.fillStyle=f;c.beginPath();c.arc(0,0,1.01,0,TAU);c.fill()};
const eyeball=(c,lo='#aab4bd',mid='#e8ecee')=>unit(c,rad(c,-.25,-.35,.05,0,0,1.02,[[0,'#fff'],[.55,'#fbfcfc'],[.82,mid],[1,lo]]));
// Black glass in the pupil with something in it: soft patches of light [x,y,r,color],
// darker towards the rim, like a camera lens or a screen seen in an eye.
function glass(c,l){unit(c,'#050507');c.save();c.beginPath();c.arc(0,0,1,0,TAU);c.clip();c.globalCompositeOperation='lighter';
  for(const[x,y,r,k]of l){c.fillStyle=rad(c,x,y,0,x,y,r,[[0,`rgba(${k},.95)`],[.45,`rgba(${k},.42)`],[1,`rgba(${k},0)`]]);c.fillRect(-1,-1,2,2)}
  c.restore();unit(c,rad(c,0,0,.62,0,0,1,[[0,'rgba(3,3,5,0)'],[.7,'rgba(3,3,5,.55)'],[1,'rgba(3,3,5,1)']]))}
// "From the film": the film on Home is mirrored in the pupils and tints the dark
// around the name. glow: its color, x: where to look in its picture (0..1)
const FILMS=[
 {home:'home-from.jpg',name:'From',glow:'29,78,90',x:.7,y:.3,b:2.3},
 {home:'home-martian.jpg',name:'The Martian',glow:'128,58,24',x:.62,y:.42,b:1.35},
 {home:'home.jpg',name:'Fallout',glow:'98,84,54',x:.6,y:.4,b:1.15},
 {home:'home-three.jpg',name:'3 Body Problem',glow:'34,54,92',x:.72,y:.36,b:1.6}];
let FILM=0;
const PALETTES=[
 {id:'eclipse',sec:'#190f0f',name:'Eclipse',g:'#000',ink:'#f3e9dc',dot:'#ffc98f',e:['#ffd9a8','#ffd9a8'],p:'#000',s:'#ffe9cc',dark:'#f3e9dc',lid:'#3a2a24',pr:.86,hu:.62,halo:[[0,'255,176,120',.5],[.25,'224,112,92',.2],[1,'122,43,74',0]],
  ball:c=>unit(c,lin(c,-.6,-1,.6,1,[[0,'#fff6e2'],[.4,'#ffc98f'],[.72,'#e0705c'],[1,'#7a2b4a']]))},
 {id:'film',sec:'#0e1114',name:'From the film',g:'#000',ink:'#f6f6f7',dot:'#f6f6f7',e:['#f6f6f7','#f6f6f7'],p:'#050507',s:'#fff',dark:'#f6f6f7',lid:'#2b2f36',pr:0,ir:.56,hu:.54,
  get key(){const f=FILMS[FILM]||{};return FILM+(f.img?.naturalWidth?'i':'')},
  iris(c){const f=FILMS[FILM]||{},m=f.img;if(!m?.naturalWidth){glass(c,[[-.2,-.5,.9,'40,84,104'],[.1,.6,.8,'196,108,62']]);return}
   unit(c,'#050507');c.save();c.beginPath();c.arc(0,0,1,0,TAU);c.clip();const h=2.9,w=h*16/9;c.filter=`brightness(${f.b}) saturate(1.25)`;c.drawImage(m,-w*f.x,-h*f.y-.05,w,h);c.filter='none';c.restore();
   unit(c,rad(c,0,0,.5,0,0,1,[[0,'rgba(3,3,5,0)'],[.6,'rgba(3,3,5,.45)'],[1,'rgba(3,3,5,1)']]))},
  back(c,w,h){if(FILM<0)return;const g=FILMS[FILM].glow;c.fillStyle=rad(c,w/2,h*.52,0,w/2,h*.52,w*.62,[[0,`rgba(${g},.8)`],[.45,`rgba(${g},.34)`],[1,`rgba(${g},0)`]]);c.fillRect(0,0,w,h)}},
 {id:'lens',sec:'#131119',name:'Lens',g:'#000',ink:'#f1f0ee',dot:'#f1f0ee',e:['#f1f0ee','#f1f0ee'],p:'#050507',s:'#fff',dark:'#f1f0ee',lid:'#2c2a33',pr:0,ir:.56,hu:.54,
  ball:c=>unit(c,lin(c,-.5,-1,.5,1,[[0,'#ffffff'],[.6,'#efedeb'],[1,'#b9b5ba']])),
  iris(c){glass(c,[[-.42,-.34,.72,'112,58,168'],[.5,.42,.62,'24,122,104'],[.12,.72,.42,'196,120,52'],[-.62,.3,.4,'36,62,150']]);
   c.lineWidth=.03;c.strokeStyle='rgba(255,255,255,.1)';for(const r of[.86,.58]){c.beginPath();c.arc(0,0,r,0,TAU);c.stroke()}}},
 {id:'pearl',sec:'#18161b',name:'Pearl',g:'#000',ink:'#f1ebe6',dot:'#f1ebe6',e:['#efe9e6','#efe9e6'],p:'#0a090c',s:'#fff',dark:'#f1ebe6',lid:'#3b373f',pr:.5,
  ball(c){unit(c,rad(c,-.3,-.38,.02,0,0,1.02,[[0,'#ffffff'],[.4,'#f6f0ec'],[.76,'#d5cad0'],[1,'#7d7688']]));
   const g=c.createConicGradient(-.6,0,0);stops(g,[[0,'rgba(255,186,196,.55)'],[.2,'rgba(255,226,178,.5)'],[.42,'rgba(176,232,206,.55)'],[.64,'rgba(170,205,250,.6)'],[.84,'rgba(214,184,244,.5)'],[1,'rgba(255,186,196,.55)']]);c.globalAlpha=.75;unit(c,g);c.globalAlpha=1;
   unit(c,rad(c,-.34,-.44,0,-.34,-.44,.75,[[0,'rgba(255,255,255,.95)'],[.35,'rgba(255,255,255,.35)'],[1,'rgba(255,255,255,0)']]));unit(c,rad(c,0,.1,.7,0,0,1.02,[[0,'rgba(40,30,50,0)'],[1,'rgba(40,30,50,.45)']]))},
  inkAt:(c,x)=>lin(c,-x,-700,EY.w-x,0,[[0,'#f5e4e2'],[.25,'#f6ede2'],[.48,'#e6f0ea'],[.7,'#dfe7f3'],[1,'#ebe2f0']])},
 {id:'dusk',sec:'#0a1922',name:'Dusk',g:'#05080d',ink:'#fbeee2',dot:'#fbeee2',e:['#fdf3ea','#fdf3ea'],p:'#0a0c12',s:'#fff6ec',dark:'#fbeee2',lid:'#22323c',pr:.52,
  ball:c=>unit(c,lin(c,0,-1,0,1,[[0,'#ffffff'],[.45,'#fdf1e6'],[.8,'#f3c3a0'],[1,'#c97a5a']])),
  back(c,w,h){c.fillStyle=lin(c,0,0,0,h,[[0,'#04060b'],[.34,'#0a1a26'],[.6,'#1f3d4a'],[.78,'#5b4a52'],[.9,'#a35f4c'],[1,'#d98a55']]);c.fillRect(0,0,w,h)},
  inkAt:c=>lin(c,0,-700,0,20,[[0,'#ffffff'],[.5,'#fdf1e6'],[1,'#f0b48e']])},
 {id:'off',sec:'#0e0e11',name:'Lights off',g:'#000',ink:'#fff',dot:'#fff',e:['#fff','#fff'],p:'#08080c',s:'#fff',dark:'#fff',lid:'#3a3d47'}
];
const texes={};
function tex(kind,n=0){const P=PAL,k=P.id+kind+(P.key??'');if(texes[k])return texes[k];const e=document.createElement('canvas');e.width=e.height=640;const c=e.getContext('2d');c.translate(320,320);c.scale(318,318);P[kind](c,n);return texes[k]=e}
const ground=(c,w=W,h=H)=>{c.fillStyle=PAL.g;c.fillRect(0,0,w,h);PAL.back?.(c,w,h)};
let PAL=PALETTES[0];
const EY={R:300,cy:-262};                                      // eye radius and centre, in letter units
EY.x=(()=>{const g=GLYPHS.fred,x=[];let p=0;const put=(w,k=0)=>{x.push(p+k);p+=w};
  put(g.r[1]+8);put(2*EY.R+52,EY.R);put(g.r[1]+8);put(2*EY.R+44,EY.R);put(g.f[1]+6);put(g.l[1]);put(g.i[1]);put(g.x[1]);EY.w=p;return x})();
function eye(c,x,y,r,o){                                       // o: look [x,y], open 0..1+, lid 0..1, wide 0..1
  const P=PAL,op=o.open??1;if(op<=.02)return;
  c.save();c.imageSmoothingQuality='high';c.translate(x,y);c.scale(1+(1-Math.min(op,1))*.12,op);
  if(P.halo){c.save();c.globalCompositeOperation='lighter';c.fillStyle=rad(c,0,0,r*.9,0,0,r*1.75,P.halo.map(([k,v,a])=>[k,`rgba(${v},${a})`]));disc(c,0,0,r*1.75);c.restore()}
  c.beginPath();c.arc(0,0,r,0,TAU);c.save();c.clip();
  if(P.ball)c.drawImage(tex('ball',o.n),-r*1.006,-r*1.006,r*2.012,r*2.012);else{c.fillStyle=P.e[o.n||0];c.fillRect(-r*1.1,-r*1.1,2.2*r,2.2*r)}
  const pr=r*mix(P.pr??.52,.985,o.wide||0),ir=P.ir?r*P.ir:0,hl=o.hl??1,m=(r-Math.max(pr,ir))*(P.halo?.98:.86),lx=o.look[0]*m,ly=o.look[1]*m,u=r*(P.hu||P.pr||.52);
  if(ir)c.drawImage(tex('iris'),lx-ir,ly-ir,ir*2,ir*2);
  if(pr>0){c.fillStyle=P.p;disc(c,lx,ly,pr)}
  if(hl>0&&P.s){c.globalAlpha*=hl;c.fillStyle=P.s;tri(c,lx+u*.3,ly-u*.34,u*.27);c.globalAlpha=1}
  if(o.lid){c.fillStyle=P.lid||P.g;const e=-r+2*r*o.lid;c.beginPath();c.moveTo(-r*1.2,-r*1.2);c.lineTo(r*1.2,-r*1.2);c.lineTo(r*1.2,e);c.quadraticCurveTo(0,e+r*.3,-r*1.2,e);c.fill()}
  c.restore();c.restore()}
function lid(c,x,y,r,a=1,col=PAL.e[0]){                                     // an eye that is asleep
  if(a<=0)return;c.save();c.globalAlpha*=a;c.strokeStyle=col;c.lineCap='round';c.lineWidth=r*.11;
  c.beginPath();c.arc(x,y-r*.62,r*1.06,Math.PI*.25,Math.PI*.75);c.stroke();c.restore()}
function eyesWord(c,x,y,s,o={}){                               // x,y = left end of the baseline
  const g=GLYPHS.fred,L='roroflix',ink=o.ink||PAL.ink,tint=!o.ink||o.ink===PAL.dark?PAL.inkAt:0;
  c.save();c.translate(x,y);c.scale(s,s);
  for(let i=0;i<8;i++){const k=o.letters?o.letters(i):1;if(L[i]==='o'||k<=0)continue;
    c.save();c.translate(EY.x[i]+g[L[i]][1]/2,0);c.scale(k,k);c.translate(-g[L[i]][1]/2,0);c.fillStyle=tint?tint(c,EY.x[i]):ink;c.fill(g[L[i]][0]);
    if(L[i]==='i'){if(!tint)c.fillStyle=o.dot||PAL.dot;tri(c,g.i[1]/2+8,-640,84)}
    c.restore()}
  if(!o.noEyes)[1,3].forEach((i,n)=>eye(c,EY.x[i],EY.cy,EY.R,{look:o.look||[.5,-.35],n,open:o.open?o.open[n]:1,lid:o.lid}));
  c.restore()}
const eyesAt=(cx,cy,w)=>{const s=w/EY.w;return[cx-w/2,cy+300*s,s]};
const Eyes={
  id:'eyes',name:'Eyes',get tile(){return PAL.g},get ground(){return PAL.g},get tint(){return PAL.lid},get onTint(){return PAL.ink},
  frame(c,t,home){
    fill(c,'#000');
    const[x,y,s]=eyesAt(960,540,1180),k=ease(seg(t,1.3,1.62)),big=190;
    const wipe=soft(seg(t,1.36,1.85));
    if(wipe>0){c.save();c.beginPath();c.arc(960,540,wipe*1120,0,TAU);c.clip();ground(c);c.restore()}
    const dive=seg(t,OUT-.05,END-.05),wide=ease(seg(dive,0,.62)),z=Math.pow(46,dive**1.7),px=x+EY.x[3]*s,py=y+EY.cy*s;
    // where they look: each other, then you, then a glance at "flix"
    const keys=[[0,0,0],[.5,.1,0],[.62,.1,0],[.74,.75,0],[.95,.75,0],[1.12,-.0,.05],[1.36,0,-.1],[1.62,.1,-.1],[1.74,.95,-.3],[2.05,.95,-.3],[2.16,0,0],[9,0,0]];
    let n=0;while(keys[n+1][0]<t)n++;const q=ease(seg(t,keys[n][0],keys[n+1][0])),lk=[mix(keys[n][1],keys[n+1][1],q),mix(keys[n][2],keys[n+1][2],q)];
    const cross=t>.95&&t<1.3?ease(seg(t,.97,1.06))*(1-ease(seg(t,1.16,1.28))):0;
    const wink=t>2.18&&t<2.46?1-Math.sin(seg(t,2.18,2.46)*Math.PI)*.93:1;
    c.save();
    if(dive>0){c.translate(px,py);c.scale(z,z);c.translate(-px,-py)}
    eyesWord(c,x,y,s,{noEyes:1,letters:i=>pop(seg(t,1.45+i*.028,1.76+i*.028))});
    for(const n of[0,1]){const op=pop(seg(t,BEAT[n]-.04,BEAT[n]+.24)),i=n?3:1,hop=Math.sin(k*Math.PI)*-46;
      lid(c,n?1172:748,540,big,.6*(1-seg(op,.05,.35)),PAL.e[n]);
      eye(c,mix(n?1172:748,x+EY.x[i]*s,k),mix(540,y+EY.cy*s,k)+hop,mix(big,EY.R*s,k),
        {look:[mix(lk[0],n?-.8:.8,cross),lk[1]],n,open:op*(n?1:wink),wide:n?wide:0,hl:n?1-seg(dive,.05,.3):1})}
    c.restore();
    if(dive>0&&home){                                          // through the pupil and into Home
      const r=EY.R*s*mix(PAL.pr??.52,.985,wide)*z;c.save();c.beginPath();c.arc(px,py,r,0,TAU);c.clip();c.globalAlpha=ease(seg(dive,.12,.6));
      const h=mix(1.12,1,soft(dive));c.translate(960,540);c.scale(h,h);c.drawImage(home,-960,-540,W,H);c.restore()}
  },
  poster(c,o={}){ground(c);const[x,y,s]=eyesAt(960,540,1240);eyesWord(c,x,y,s,o)},
  icon(c,bare){const film=FILM;FILM=-1;if(!bare)ground(c,100,100);[29.5,70.5].forEach((x,n)=>eye(c,x,51,20,{n,look:[.62,-.55]}));FILM=film},
  word(c,cx,cy,w,o){const[x,y,s]=eyesAt(cx,cy,w);eyesWord(c,x,y,s,{ink:PAL.dark,...o})},
  still(c,t){fill(c,'#07070a');const l=.42+.08*Math.sin(t*1.1);[800,1120].forEach((x,n)=>eye(c,x,400,132,{n,look:[n?-.1:.1,.55],lid:l+n*.1}))}
};

/* ---------- Reels ---------- */
const AMB='#ffc24a',COR='#ff4d6d';
const RL={X:230,w:50,A:356};RL.R=RL.X/2;
RL.sun=(c,x,y,r)=>{const g=c.createLinearGradient(x-r,y-r,x+r,y+r);g.addColorStop(.1,AMB);g.addColorStop(.95,COR);return g};
const MONO=(()=>{const{X,w,A,R}=RL,h=w/2,hk=74;return{
  r:[path(`M${h},0V${-X}M${h},${-X*.36}C${h},${-X*.78} ${X*.34},${-X+h} ${X*.62},${-X+h}`),X*.62],
  f:[path(`M${w+h},0V${-(A-h-hk)}A${hk},${hk} 0 0 1 ${w+h+hk},${-A+h}H${w*2.5+44}M0,${-X+h}H${w*2.8}`),w*2.9],
  l:[path(`M${h},0V${-A}`),w],i:[path(`M${h},0V${-X}`),w],
  x:[path(`M0,0L${X*.68},${-X}H${X*.68+w*1.24}L${w*1.24},0ZM0,${-X}H${w*1.24}L${X*.68+w*1.24},0H${X*.68}Z`),X*.68+w*1.24]}})();
RL.x=(()=>{const g=30,x=[];let p=0;const put=(w,k=0)=>{x.push(p+k);p+=w+g};
  put(MONO.r[1]-14);put(RL.X+4,RL.R);put(MONO.r[1]-14);put(RL.X-2,RL.R);put(MONO.f[1]+8);put(RL.w+12);put(RL.w-2);put(MONO.x[1]);RL.W=p-g;return x})();
function monoLetter(c,ch){c.lineWidth=RL.w;c.lineCap='butt';c.lineJoin='miter';const g=MONO[ch][0];ch==='x'?c.fill(g):c.stroke(g)}
function reel(c,x,y,r,w,rot,open,hole='#000',ink){             // open 0 = film reel, 1 = the letter o
  c.fillStyle=ink||RL.sun(c,x,y,r);disc(c,x,y,r);c.fillStyle=hole;
  if(open<1)for(let i=0;i<5;i++){const a=rot+i*TAU/5;disc(c,x+Math.cos(a)*r*.56,y+Math.sin(a)*r*.56,r*.225*(1-open*.4))}
  disc(c,x,y,mix(r*.1,r-w,open))}
function reelWord(c,x,y,s,o={}){
  c.save();c.translate(x,y);c.scale(s,s);const L='roroflix';
  for(let i=0;i<8;i++){const k=o.letters?o.letters(i):1;if(k<=0)continue;
    if(L[i]==='o'){if(!o.noReels)reel(c,RL.x[i],-RL.R,RL.R,RL.w,0,1,o.hole||'#000',o.reel);continue}
    c.save();c.beginPath();c.rect(-400,-900,3000,900);c.clip();c.translate(RL.x[i],(1-k)*RL.A*1.15);c.fillStyle=c.strokeStyle=o.ink||'#fff';monoLetter(c,L[i]);c.restore();
    if(L[i]==='i'){const d=o.dot?o.dot():1;if(d>0){c.fillStyle=o.dotInk||o.reel||RL.sun(c,RL.x[i]+25,-314,40);tri(c,RL.x[i]+RL.w/2+4,-RL.X-78-(1-d)*420,36)}}}
  c.restore()}
const reelAt=(cx,cy,w)=>{const s=w/RL.W;return[cx-w/2,cy+RL.X*.62*s,s]};
const Reels={
  id:'reels',name:'Reels',tile:'#ff7a5c',ground:'#ff7a5c',
  frame(c,t,home){
    fill(c,'#000');const[x,y,s]=reelAt(960,540,1240),R=RL.R*s;
    const edge=mix(-260,2300,ease(seg(t,OUT-.08,END)));        // Home pushes everything out to the right
    const gl=c.createRadialGradient(960,y,0,960,y,900);gl.addColorStop(0,`rgba(255,110,80,${.16*seg(t,.1,1.4)})`);gl.addColorStop(1,'rgba(255,110,80,0)');c.save();c.translate(0,y*.72);c.scale(1,.28);c.fillStyle=gl;c.fillRect(0,-H,W,H*4);c.restore();
    const bump=(a,b)=>t>a?Math.sin(seg(t,a,a+.26)*Math.PI*2)*-9*(1-seg(t,a,a+.26)):0;
    const hop=q=>q<=0?0:q>=1?1:1+1.9*(q-1)**3+.9*(q-1)**2;
    const up=i=>i===0?hop(seg(t,.2,.42)):i===2?hop(seg(t,.66,.88)):hop(seg(t,1.36+(i-4)*.045,1.62+(i-4)*.045));
    c.save();c.translate(0,0);
    for(const i of[0,2,4,5,6,7])reelWord(c,x+(i===0?bump(BEAT[0]):i===2?bump(BEAT[1]):0),y,s,{noReels:1,letters:j=>j===i?up(i):0,dot:()=>i===6?soft(seg(t,1.55,1.78)):0});
    c.restore();
    [[0,1],[1,3]].forEach(([n,i])=>{const hx=x+RL.x[i]*s,t0=BEAT[n]-(n?.6:.48),k=seg(t,t0,BEAT[n]);if(k<=0&&t<BEAT[0])if(n||t<t0)return;
      const roll=1-(1-k)**1.25,back=t>BEAT[n]?Math.sin(seg(t,BEAT[n],BEAT[n]+.3)*Math.PI)*16:0;
      const px=Math.max(mix(2080,hx,roll)+back,edge+R*(n&&edge+R*3.4>hx?3.4:1.2));
      const open=Math.min(ease(seg(t,BEAT[n]+.06,BEAT[n]+.3)),1-ease(seg(edge,hx-R*3,hx-R*1.2)));
      reel(c,px,y-R,R,RL.w*s,(px-hx)/R,open)});
    if(edge>-260&&home){c.save();const g=c.createLinearGradient(edge-220,0,edge,0);
      c.beginPath();c.rect(0,0,Math.max(0,edge),H);c.clip();c.drawImage(home,mix(-160,0,seg(edge,-260,2140)),0,W,H);
      g.addColorStop(0,'rgba(0,0,0,0)');g.addColorStop(1,'rgba(0,0,0,1)');c.fillStyle=g;c.fillRect(edge-220,0,220,H);c.restore()}
  },
  poster(c){fill(c,'#000');const[x,y,s]=reelAt(960,540,1300);reelWord(c,x,y,s)},
  icon(c,bare){if(!bare){const g=c.createLinearGradient(0,0,100,100);g.addColorStop(0,AMB);g.addColorStop(1,COR);c.fillStyle=g;c.fillRect(0,0,100,100)}
    c.strokeStyle=c.fillStyle='#fff';c.lineWidth=11;c.lineCap='butt';c.beginPath();c.arc(59,54,22,0,TAU);c.stroke();
    c.beginPath();c.moveTo(20.5,81.5);c.lineTo(20.5,54);c.bezierCurveTo(20.5,36,29,24.5,47,21);c.stroke();tri(c,60,54,9.5)},
  word(c,cx,cy,w,o){const[x,y,s]=reelAt(cx,cy,w);reelWord(c,x,y,s,o)},
  still(c,t){fill(c,'#07070a');reel(c,810,400,120,52,Math.sin(t*.7)*.5,0,'#07070a');reel(c,1110,400,120,52,Math.sin(t*.7+.6)*.5,0,'#07070a')}
};

/* ---------- One line ---------- */
const LN={d:`M-46,-6C-8,-14 14,-58 28,-106C33,-86 46,-82 64,-88C84,-94 84,-70 78,-46C70,-14 82,0 100,0C128,0 142,-22 142,-50C142,-78 164,-100 192,-100C220,-100 242,-78 242,-50C242,-22 220,0 192,0C164,0 142,-22 142,-50C142,-84 166,-104 196,-102C222,-100 232,-84 256,-84C274,-84 284,-92 290,-106`+
 `C295,-86 308,-82 326,-88C346,-94 346,-70 340,-46C332,-14 344,0 362,0C390,0 404,-22 404,-50C404,-78 426,-100 454,-100C482,-100 504,-78 504,-50C504,-22 482,0 454,0C426,0 404,-22 404,-50C404,-84 428,-104 458,-102C484,-100 498,-86 520,-88`+
 `C566,-92 606,-140 606,-190C606,-226 574,-226 568,-186C560,-130 566,-20 560,48C556,96 582,98 590,60C596,32 590,6 574,-4C604,4 634,-14 654,-56C676,-100 694,-146 694,-190C694,-226 662,-226 656,-186C648,-130 642,-70 646,-34C650,2 676,6 694,-14C712,-36 722,-66 732,-104C724,-66 718,0 746,0C772,0 784,-34 798,-70C808,-98 830,-108 842,-78C854,-44 858,0 888,0C912,0 930,-14 944,-34`,
 x:'M912,-102C880,-76 836,-34 802,2',dot:[742,-160]};
{const e=document.createElementNS('http://www.w3.org/2000/svg','path');const len=d=>{e.setAttribute('d',d);return e.getTotalLength()};
 LN.len=len(LN.d);LN.xl=len(LN.x);LN.p=path(LN.d);LN.xp=path(LN.x);e.setAttribute('d',LN.d);
 LN.at=[];for(let i=0;i<=400;i++){const q=e.getPointAtLength(LN.len*i/400);LN.at.push([q.x,q.y])}
 const near=(x,a,b)=>{let m=a,bd=1e9;for(let i=a;i<b;i++){const d=Math.hypot(LN.at[i][0]-x[0],LN.at[i][1]-x[1]);if(d<bd){bd=d;m=i}}return m/400};
 LN.k=[near([256,-84],0,200),near([520,-88],150,320)]}
const SKY='#4fc4ff',MINT='#66f0c0',SUN='#ffe066';
function lineInk(c,a=-46,b=944){const g=c.createLinearGradient(a,0,b,0);g.addColorStop(0,SKY);g.addColorStop(.48,MINT);g.addColorStop(1,SUN);return g}
function lineWord(c,x,y,s,o={}){
  const from=o.from||0,to=o.to??1,w=o.w||13;c.save();c.translate(x,y);c.scale(s,s);c.lineCap=c.lineJoin='round';c.strokeStyle=o.ink||lineInk(c);
  const a=from*LN.len,b=to*LN.len;
  const draw=()=>{if(b>a){c.setLineDash([b-a,LN.len*2]);c.lineDashOffset=-a;c.stroke(LN.p);c.lineDashOffset=0}
    const q=o.cross??1;if(q>0){c.setLineDash([LN.xl*q,LN.xl*2]);c.stroke(LN.xp)}c.setLineDash([])};
  c.lineWidth=w;if(o.glow!==0){c.shadowColor='rgba(80,235,200,.75)';c.shadowBlur=26*c.canvas.width/W*s;draw();c.shadowBlur=0}draw();
  const d=o.dot??1;if(d>0){c.fillStyle=c.strokeStyle;tri(c,LN.dot[0],LN.dot[1],13*d)}
  if(o.tip&&b>a&&to<1){const p=LN.at[Math.round(to*400)],g=c.createRadialGradient(p[0],p[1],0,p[0],p[1],46);g.addColorStop(0,'rgba(255,255,255,1)');g.addColorStop(.18,'rgba(220,255,245,.75)');g.addColorStop(1,'rgba(120,240,220,0)');c.fillStyle=g;disc(c,p[0],p[1],46)}
  c.restore()}
const lineAt=(cx,cy,w)=>{const s=w/990;return[cx-w/2+46*s,cy+62*s,s]};
const Line={
  id:'line',name:'One line',tile:'#0a1016',ground:'#04090d',
  frame(c,t,home){
    fill(c,'#000');const[x,y,s]=lineAt(960,540,1320),[k1,k2]=LN.k;
    const to=t<.12?0:t<BEAT[0]?mix(0,k1,ease(seg(t,.12,BEAT[0]))**.9):t<BEAT[1]?mix(k1,k2,ease(seg(t,BEAT[0]+.04,BEAT[1]))):mix(k2,1,soft(seg(t,BEAT[1]+.06,1.86)));
    const go=ease(seg(t,OUT-.1,END-.2)),h=ease(seg(t,OUT+.05,END));
    if(h>0&&home){c.globalAlpha=h;c.drawImage(home,0,0,W,H);c.globalAlpha=1}
    if(to>0&&go<1)lineWord(c,x,y,s,{from:go,to,tip:1,cross:go?1-seg(go,.3,.7):soft(seg(t,1.72,1.9)),dot:go?1-seg(go,.2,.5):pop(seg(t,1.86,2.06))});
    // what is left of the line runs up and becomes the mark under Home
    const u=seg(t,OUT+.12,END-.05);if(u>0){const q=ease(u),ex=x+944*s,ey=y-34*s,mx=mix(ex,96,q),my=mix(ey,90,q)-Math.sin(q*Math.PI)*120,wd=mix(14,85,q);
      c.strokeStyle=SUN;c.lineCap='round';c.lineWidth=mix(16,5,q);c.beginPath();c.moveTo(mx,my);c.lineTo(mx+wd,my);c.stroke()}
  },
  poster(c){fill(c,'#000');const[x,y,s]=lineAt(960,540,1420);lineWord(c,x,y,s)},
  icon(c,bare){if(!bare){c.fillStyle='#0a1016';c.fillRect(0,0,100,100)}c.save();c.translate(19.5,70);c.scale(.262,.36);c.lineCap=c.lineJoin='round';c.strokeStyle=lineInk(c,0,250);
    c.lineWidth=28;c.beginPath();const p=path('M-10,-8C8,-24 20,-64 28,-106C33,-86 46,-82 64,-88C84,-94 84,-70 78,-46C70,-14 82,0 100,0C124,0 138,-22 138,-50C138,-80 162,-104 194,-104C226,-104 248,-80 248,-52C248,-22 226,0 194,0C162,0 138,-22 138,-50');c.stroke(p);c.restore()},
  word(c,cx,cy,w,o){const[x,y,s]=lineAt(cx,cy,w);lineWord(c,x,y,s,o)},
  still(c,t){fill(c,'#07070a');c.save();c.translate(560,400);c.lineCap='round';c.lineWidth=14;const g=c.createLinearGradient(0,0,800,0);g.addColorStop(0,SKY);g.addColorStop(.5,MINT);g.addColorStop(1,SUN);c.strokeStyle=g;c.beginPath();
    for(let i=0;i<=80;i++){const a=Math.exp(-(((i-40)/15)**2))*70;c.lineTo(i*10,Math.sin(i*.42-t*1.4)*a)}c.stroke();c.restore()}
};

/* ---------- Curtain ---------- */
const CREAM='#ffedd2',FOLDS=13;
const CT=(()=>{const g=GLYPHS.lime,L='ROROFLIX',x=[];let p=0;for(const ch of L){x.push(p);p+=g[ch][1]+16}return{L,x,w:p-16}})();
let foldTex;
function fold(){if(foldTex)return foldTex;const k=document.createElement('canvas');k.width=128;k.height=540;const c=k.getContext('2d');
  const g=c.createLinearGradient(0,0,128,0);[[0,'#2b0823'],[.18,'#6c1a50'],[.42,'#b23a83'],[.55,'#c14a92'],[.72,'#7f2060'],[.9,'#3a0d2f'],[1,'#25061e']].forEach(s=>g.addColorStop(...s));c.fillStyle=g;c.fillRect(0,0,128,540);
  const v=c.createLinearGradient(0,0,0,540);v.addColorStop(0,'rgba(12,0,12,.72)');v.addColorStop(.3,'rgba(12,0,12,.12)');v.addColorStop(.7,'rgba(12,0,12,.1)');v.addColorStop(1,'rgba(12,0,12,.6)');c.fillStyle=v;c.fillRect(0,0,128,540);return foldTex=k}
function curtain(c,o,t=0,lit=1){                               // o 0 closed .. 1 open
  for(const side of[-1,1]){let e=0;for(let i=0;i<FOLDS;i++){const a=i/FOLDS,b=(i+1)/FOLDS;
      const pos=u=>{const q=clamp(o*1.35-(1-u)*.35);return u*mix(985,-40,ease(q))};
      const xa=pos(a),xb=pos(b),sway=Math.sin(t*2.4+i*.9)*(2+o*9),w=xb-xa+7;
      const X=side<0?xa:W-xb,k=o*26*Math.sin(i*1.7);
      c.save();c.transform(1,0,sway/H*-side,1,0,0);c.drawImage(fold(),X,-20,w,H+48+k*.5);c.restore();e=xb}
    if(o>0){const g=c.createLinearGradient(side<0?e:W-e,0,side<0?e+70:W-e-70,0);g.addColorStop(0,'rgba(0,0,0,.6)');g.addColorStop(1,'rgba(0,0,0,0)');c.fillStyle=g;c.fillRect(side<0?e:W-e-70,0,70,H)}}
  if(lit<1){c.fillStyle=`rgba(6,0,8,${(1-lit)*.86})`;if(o<=0)c.fillRect(0,0,W,H)}}
function pelmet(c,up=0){                                       // the short scalloped curtain along the top
  c.save();c.translate(0,-up*190);const n=8,w=W/n;for(let i=0;i<n;i++){const g=c.createLinearGradient(0,0,0,170);g.addColorStop(0,'#3a0d2f');g.addColorStop(.55,'#8d2769');g.addColorStop(1,'#b8408a');c.fillStyle=g;
    c.beginPath();c.moveTo(i*w-1,-10);c.lineTo((i+1)*w+1,-10);c.lineTo((i+1)*w+1,66);c.quadraticCurveTo(i*w+w/2,196,i*w-1,66);c.fill();
    c.strokeStyle='#f0b95a';c.lineWidth=9;c.beginPath();c.moveTo(i*w,66);c.quadraticCurveTo(i*w+w/2,196,(i+1)*w,66);c.stroke()}
  c.restore()}
function spot(c,x,y,r,a){if(a<=0)return;const g=c.createRadialGradient(x,y,0,x,y,r);g.addColorStop(0,`rgba(255,220,180,${.34*a})`);g.addColorStop(.62,`rgba(255,200,160,${.2*a})`);g.addColorStop(.8,`rgba(255,190,170,${.07*a})`);g.addColorStop(1,'rgba(255,190,170,0)');
  c.save();c.globalCompositeOperation='lighter';c.fillStyle=g;c.fillRect(0,0,W,H);c.restore()}
function curtainWord(c,x,y,s,o={}){c.save();c.translate(x,y);c.scale(s,s);c.lineJoin='round';
  [...CT.L].forEach((ch,i)=>{const k=o.letters?o.letters(i):1;if(k<=0)return;const g=GLYPHS.lime[ch][0];c.save();c.translate(CT.x[i],0);
    if(o.shadow!==0){c.globalAlpha=.45*k*(o.a??1);c.fillStyle=c.strokeStyle='#1a0216';c.lineWidth=14;c.translate(16,20);c.fill(g);c.stroke(g);c.translate(-16,-20)}
    c.globalAlpha=k*(o.a??1);c.fillStyle=c.strokeStyle=o.ink||CREAM;c.lineWidth=14;c.fill(g);c.stroke(g);c.restore()});c.restore()}
const curtainAt=(cx,cy,w)=>{const s=w/CT.w;return[cx-w/2,cy+350*s,s]};
const Curtain={
  id:'curtain',name:'Curtain',tile:'#7d205e',ground:'#5a1545',
  frame(c,t,home){
    const o=ease(seg(t,1.78,END-.05)),lit=mix(.32,1,Math.max(soft(seg(t,BEAT[0],BEAT[0]+.14))*.4,soft(seg(t,BEAT[1],BEAT[1]+.14))*.7,soft(seg(t,BEAT[2],BEAT[2]+.2))));
    fill(c,'#000');if(home&&o>0){c.globalAlpha=mix(.35,1,seg(o,0,.6));const z=mix(1.06,1,o);c.save();c.translate(960,540);c.scale(z,z);c.drawImage(home,-960,-540,W,H);c.restore();c.globalAlpha=1}
    if(o<1){curtain(c,o,t,lit);pelmet(c,ease(seg(t,2.2,END-.1)))}
    const f=1-seg(t,1.8,2.2);
    spot(c,640,540,430,soft(seg(t,BEAT[0]-.02,BEAT[0]+.1))*f*(1-.5*seg(t,1.4,1.6)));spot(c,1000,540,430,soft(seg(t,BEAT[1]-.02,BEAT[1]+.1))*f*(1-.5*seg(t,1.4,1.6)));spot(c,960,540,900,soft(seg(t,BEAT[2]-.02,BEAT[2]+.14))*f*.8);
    const[x,y,s]=curtainAt(960,540,1380),a=1-ease(seg(t,2.35,2.75));
    if(a>0)curtainWord(c,x,y,s,{a,letters:i=>soft(seg(t,BEAT[i<2?0:i<4?1:2]-.02,BEAT[i<2?0:i<4?1:2]+.12))});
  },
  poster(c){curtain(c,0);pelmet(c);spot(c,960,560,1000,.32);const[x,y,s]=curtainAt(960,570,1420);curtainWord(c,x,y,s)},
  icon(c,bare){if(!bare){for(let i=0;i<5;i++)c.drawImage(fold(),0,120,128,300,i*20,0,20.4,100);const g=c.createRadialGradient(50,48,0,50,48,56);g.addColorStop(0,'rgba(255,214,190,.42)');g.addColorStop(1,'rgba(255,214,190,0)');c.fillStyle=g;c.fillRect(0,0,100,100)}
    c.save();c.translate(20,77);c.scale(.083,.083);const p=GLYPHS.lime.R[0];c.lineJoin='round';c.lineWidth=58;c.globalAlpha=.4;c.fillStyle=c.strokeStyle='#1a0216';c.translate(16,26);c.fill(p);c.stroke(p);c.translate(-16,-26);c.globalAlpha=1;c.fillStyle=c.strokeStyle=CREAM;c.fill(p);c.stroke(p);c.restore()},
  word(c,cx,cy,w,o){const[x,y,s]=curtainAt(cx,cy,w);curtainWord(c,x,y,s,{shadow:0,...o})},
  still(c,t){fill(c,'#07070a');curtain(c,.5+.03*Math.sin(t*.9),t);pelmet(c)}
};

/* ---------- The same look in three other places on the TV ---------- */
const say=(c,s,x,y,size,col,w=600,al='center')=>{c.font=`${w} ${size}px ${w>650?'InterD':'Inter'},Inter,sans-serif`;c.fillStyle=col;c.textAlign=al;c.fillText(s,x,y)};
function lgHome(c,L){const g=c.createLinearGradient(0,0,W,H);g.addColorStop(0,'#2b3140');g.addColorStop(1,'#12141b');c.fillStyle=g;c.fillRect(0,0,W,H);
  c.fillStyle='rgba(255,255,255,.05)';box(c,90,90,1080,400,28);c.fill();box(c,1200,90,630,400,28);c.fill();
  const apps=['Live TV',0,'HDMI 1','Browser','Gallery'],tw=330,th=236;let x=90;
  apps.forEach(a=>{const f=!a,w=f?500:tw,h=f?358:th,y=f?566:642;c.save();
    if(f){c.shadowColor='rgba(0,0,0,.6)';c.shadowBlur=40;c.shadowOffsetY=16}
    c.fillStyle=f?L.tile:'#3a4050';box(c,x,y,w,h,f?34:26);c.fill();c.shadowColor='transparent';
    if(f){c.save();c.translate(x+w/2-160,y+h/2-160);c.scale(3.2,3.2);L.icon(c,1);c.restore();c.lineWidth=9;c.strokeStyle='#fff';box(c,x-13,y-13,w+26,h+26,46);c.stroke();say(c,'Roroflix',x+w/2,y+h+86,46,'#fff')}
    else say(c,a,x+w/2,y+h/2+14,40,'#aab0bf');c.restore();x+=w+34})}
function who(c,L){fill(c,'#08090c');L.word(c,960,250,760,{hole:'#08090c'});say(c,'Who\u2019s watching?',960,560,84,'#fff',700);
  [['Roro',L.tint],['Guest','#3a3d47']].forEach(([n,col],i)=>{const x=760+i*400;c.fillStyle=col;disc(c,x,760,120);if(!i){c.strokeStyle='#fff';c.lineWidth=9;c.beginPath();c.arc(x,760,138,0,TAU);c.stroke()}say(c,n[0],x,800,112,i?'#c9ccd6':L.onTint,700);say(c,n,x,968,48,i?'#9da1ad':'#fff')})}
function still(c,L,t=0){L.still(c,t);say(c,'Still watching?',960,720,92,'#fff',700);
  [['Keep playing',1],['Stop',0]].forEach(([s,f],i)=>{c.fillStyle=f?'#fff':'rgba(120,122,132,.45)';box(c,i?1000:560,800,i?300:400,110,55);c.fill();say(c,s,i?1150:760,871,46,f?'#0b0b0c':'#fff')})}
Object.assign(Reels,{tint:'#ff7a5c',onTint:'#fff'});Object.assign(Line,{tint:MINT,onTint:'#04211a'});Object.assign(Curtain,{tint:'#a5327c',onTint:CREAM});
const LOOKS=[Eyes,Curtain,Line,Reels];
