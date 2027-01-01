// Every picture on Luma's pages. bg(): a page's background with its fixed words. put(): one picture. strip(): one with several frames,
// one under the other. Sizes and places go to layout.json for ../build_skin.py.
const out=[];
function put(name,x,y,w,h,draw){out.push({name,x,y,w,h,draw})}
function strip(name,x,y,w,h,n,draw){out.push({name,x,y,w,h,frames:n,draw:c=>{for(let i=0;i<n;i++){c.save();c.translate(0,i*h);c.beginPath();c.rect(0,0,w,h);c.clip();draw(c,i,i/(n-1));c.restore()}}})}
const bg=(name,draw)=>put(name,0,0,1280,628,c=>{head(c);draw(c)});
// One of several, or a switch: filled when on, outlined when off.
function choice(name,x,y,w,h,text,size=24,k=BLUE,ink=ONBLUE){for(const on of[0,1])put(name+(on?'_on':'_off'),x,y,w,h,c=>{card(c,0,0,w,h,on?{fill:k,edge:k}:{fill:P2,edge:EDGE});T(c,text,w/2,h/2+1,F.b(size),on?ink:INK,'center',w-12)})}
// A button that does one thing per tap.
function button(name,x,y,w,h,text,size=24,hot){for(const on of[0,1])put(name+(on?'_on':'_off'),x,y,w,h,c=>{card(c,0,0,w,h,{fill:on?'#fff':hot?HOT:P2,edge:on?'#fff':hot?HOT:EDGE});T(c,text,w/2,h/2+1,F.b(size),on||hot?ONHOT:INK,'center',w-12)})}
const glass=(name,w,h)=>{for(const on of[0,1])put(name+(on?'_on':'_off'),0,0,w,h,c=>{if(on){box(c,0,0,w,h,10);c.fillStyle='rgba(255,255,255,.35)';c.fill()}else{c.fillStyle='rgba(0,0,0,.004)';c.fillRect(0,0,w,h)}})};
const lit=(name,w,h,text,size)=>put(name,0,0,w,h,c=>{card(c,0,0,w,h,text?{fill:BLUE,edge:BLUE}:{fill:'#1b3a4a',edge:BLUE,width:4});if(text)T(c,text,w/2,h/2+1,F.b(size),ONBLUE,'center',w-12)});
const label=(c,t,x,y,col=DIM,al='left',room=0)=>T(c,t,x,y,F.b(23),col,al,room);

// ---- every page: the name, what just happened, the key, and the eight lanes
function head(c){c.fillStyle=BG;c.fillRect(0,0,1280,628);c.fillStyle=LCD;c.fillRect(0,0,1280,54);T(c,'Luma 8',16,28,F.h(28),INK,'left');for(let i=0;i<8;i++)card(c,8+i*158,60,154,64,{fill:P1})}
for(let k=0;k<8;k++)for(const on of[0,1])put(`lane${k}_${on?'on':'off'}`,8+k*158,60,154,64,c=>{box(c,0,0,154,64,10);c.fillStyle=on?alpha(LANE[k],.2):'rgba(0,0,0,.004)';c.fill();c.fillStyle=LANE[k];box(c,8,8,8,48,4);c.fill();if(on){c.lineWidth=5;c.strokeStyle=LANE[k];box(c,2.5,2.5,149,59,9);c.stroke()}});
strip('lmeter',0,0,120,8,25,(c,i,v)=>{c.fillStyle=LCD;c.fillRect(0,0,120,8);c.fillStyle=ICE;c.fillRect(0,0,120*v,8)});

// ---- sliders: one picture strip each size, used for many knobs
const slider=(name,w,k,mid)=>strip(name,0,0,w,44,41,(c,i,v)=>{const y=12,h=20,X=14+(w-28)*v;box(c,2,y,w-4,h,10);c.fillStyle=LCD;c.fill();c.lineWidth=2;c.strokeStyle=EDGE;c.stroke();const a=mid?Math.min(X,w/2):4,b=mid?Math.max(X,w/2):X;if(b-a>1){box(c,a,y+3,b-a,h-6,mid?2:7);c.fillStyle=k;c.fill()}if(mid){c.fillStyle=DIM;c.fillRect(w/2-1,y-4,2,h+8)}c.beginPath();c.arc(X,y+h/2,13,0,7);c.fillStyle='#fff';c.fill()});
slider('sl_a',196,HOT);slider('sl_b',196,BLUE);slider('sl_mid',196,BLUE,1);slider('pan',146,BLUE,1);slider('wide',380,BLUE);
strip('fader',0,0,146,184,41,(c,i,v)=>{card(c,0,0,146,184,{fill:LCD});const h=(184-40)*v;for(let y=0;y<7;y++){c.fillStyle=LN;c.fillRect(18,20+y*22,110,1)}box(c,53,164-h,40,h+4,6);c.fillStyle=BLUE;c.fill();box(c,20,156-h,106,20,8);c.fillStyle='#fff';c.fill()});
const cell12=i=>[428+(i%4)*212,290+(i/4|0)*112];
function knobCards(c,names){names.forEach((n,i)=>{const[x,y]=cell12(i);card(c,x,y,206,106);if(n)label(c,n,x+12,y+24)})}

// ---- SOUND: the nine engines, their sounds, a moving picture, and the twelve main knobs
bg('bg_sound',c=>{knobCards(c,['','','Cutoff','Reso','Attack','Decay','Sustain','Release','Drive','Chorus','Delay','Reverb']);for(let i=0;i<8;i++)card(c,8+(i%2)*206,324+(i>>1)*74,202,70,{fill:P2,edge:EDGE})});
ENGINES.forEach((n,i)=>{const x=8+(i%3)*137,y=132+(i/3|0)*62;button('eng'+i,x,y,133,58,n,24);lit('eng_lit'+i,133,58,n,24)});
lit('snd_lit',202,70);glass('snd',202,70);
// Six frames that loop for each engine; they move on with the picked lane's sound.
const SHAPE=[(x,t)=>.55*Math.sin(x*3+t)+.3*(((x*1.5+t/6.283)%1+1)%1-.5)*2,(x,t)=>Math.sin(x*4+3*Math.sin(x*2+t))*.8,(x,t)=>.7*Math.sin(x*2+Math.sin(x*3-t)*1.6),(x,t)=>Math.sign(Math.sin(x*4+t))*.6*(Math.sin(x)>0?1:.5),(x,t)=>.9*Math.exp(-((x*.9)%3.1)*1.1)*Math.sin(x*14+t),(x,t)=>.7*Math.sin(x*9+t)*Math.pow(Math.sin(x*1.7-t),2),(x,t)=>.5*Math.sin(x*2+t)+.25*Math.sin(x*6+2*t)+.15*Math.sin(x*11-t),(x,t)=>(.2+.7*Math.abs(Math.sin(x*2)))*Math.sin(x*23+t),(x,t)=>Math.exp(-((x+t*.12)%1.57)*3)*Math.sin(x*20)];
strip('move',428,132,420,150,54,(c,f)=>{const e=f/6|0,t=(f%6)/6*Math.PI*2;card(c,0,0,420,150,{fill:LCD});for(let l=0;l<7;l++){c.beginPath();for(let x=8;x<=412;x+=3){const u=x/420,a=Math.sin(u*Math.PI),y=30+l*17-SHAPE[e](u*6.283+l*.22,t)*a*(12+l*2.6);x==8?c.moveTo(x,y):c.lineTo(x,y)}c.lineWidth=2.5;c.strokeStyle=l==6?HOT:alpha(ICE,.25+l*.11);c.stroke()}});
button('idea_s',856,132,416,72,'New idea for this lane',26,1);button('prev',856,210,205,72,'< Sound');button('next',1067,210,205,72,'Sound >');

// ---- PLAY: arp, chords, movement
bg('bg_play',c=>{[['Arp',8,132],['Chord',8,228],['Octave',8,324],['Drum kit',8,420],['Pads',8,516]].forEach(([t,x,y])=>{card(c,x,y,836,90);label(c,t,x+14,y+46)});['Arp rate','Arp octaves','Arp gate','Swing','Filter env','Glide','Vibrato','Pan'].forEach((n,i)=>{const x=852+(i%2)*212,y=132+(i>>1)*120;card(c,x,y,208,114);label(c,n,x+10,y+26)})});
['Off','Up','Down','Up/Dn','Rand','Chip'].forEach((t,i)=>choice('arp'+i,160+i*113,140,108,74,t,23));['1 note','5th','Triad','7th','9th','Sus'].forEach((t,i)=>choice('chord'+i,160+i*113,236,108,74,t,23));
['-3','-2','-1','0','+1','+2','+3'].forEach((t,i)=>choice('oct'+i,160+i*97,332,92,74,t,26));['Kit 1','Kit 2','Kit 3','Kit 4'].forEach((t,i)=>choice('kit'+i,160+i*169,428,164,74,t,26));
choice('notes0',160,524,164,74,'In key',26);choice('notes1',329,524,164,74,'Piano',26);choice('chan',498,524,338,74,'One lane per channel',22);

// ---- STEPS: sixteen steps of eight rows
const GX=150,GY=150,CW=54,CH=46;
bg('bg_steps',c=>{card(c,8,130,1016,392,{fill:LCD})});
strip('now',GX,134,CW*16,14,17,(c,i)=>{c.fillStyle=LCD;c.fillRect(0,0,CW*16,14);if(i){box(c,(i-1)*CW+3,2,CW-6,10,5);c.fillStyle=HOT;c.fill()}});
// 0 empty, 1 empty on the beat, 2 the key's own note, 3 a note going on, 4 on, 5 loud, 6 roll or backwards, 7 soft
strip('cell',0,0,CW,CH,8,(c,i)=>{const r=(f,x=3,w=CW-6)=>{box(c,x,3,w,CH-6,6);c.fillStyle=f;c.fill()};if(i<3)return r(['#15181a','#23282c','#1f3440'][i]);if(i==3)return r('#2a6f8c',0,CW-3);r(['',,,,BLUE,HOT,LANE[3],'#3f8ba0'][i]);if(i==5){c.fillStyle='#fff';c.fillRect(12,8,CW-24,5)}if(i==6){c.fillStyle=BG;for(let k=0;k<3;k++)c.fillRect(13+k*11,12,5,CH-24)}});glass('cellb',CW,CH);
button('up',1032,130,118,62,'Up');button('down',1154,130,118,62,'Down');button('idea',1032,198,240,72,'New idea',28,1);button('groove_thin',1032,276,118,62,'Thinner',21);button('clear',1154,276,118,62,'Clear');button('copy',1032,344,240,62,'Copy to next');button('undo',1032,412,240,62,'Undo');
['A','B','C','D'].forEach((t,i)=>choice('pat'+i,8+i*92,530,88,90,t,36));['Notes','Length','Accent'].forEach((t,i)=>choice('tool'+i,400+i*146,530,142,90,t));
choice('withmpc',846,530,426,90,'Play with the MPC',28);

// ---- LOAD: 2,100 recipes, and your own samples
bg('bg_load',c=>{card(c,8,130,628,490);card(c,644,130,628,490);card(c,84,138,476,62,{fill:LCD});card(c,728,138,336,62,{fill:LCD});card(c,788,550,236,62,{fill:P2,edge:EDGE});for(let i=0;i<10;i++)card(c,16+(i%2)*308,206+(i>>1)*68,304,64,{fill:P2,edge:EDGE});for(let i=0;i<7;i++)card(c,652,206+i*48,612,46,{fill:P2,edge:LN,r:8})});
button('pack_b',16,138,64,62,'<',32);button('pack_n',564,138,64,62,'>',32);lit('rec_lit',304,64);glass('rec',304,64);button('page_b',16,550,64,62,'<',32);button('page_n',228,550,64,62,'>',32);button('surprise',300,550,328,62,'Surprise me',26,1);
button('fold',652,138,72,62,'Up');button('drives',1068,138,196,62,'Drives',24,1);lit('file_lit',612,46);glass('file',612,46);strip('fkind',0,0,40,40,3,(c,i)=>{if(i==1){c.fillStyle=ICE;c.fillRect(6,10,14,8);c.fillRect(6,14,28,18)}if(i==2){c.fillStyle=HOT;[8,18,26,14,8].forEach((h,k)=>c.fillRect(5+k*7,20-h/2,4,h))}});
button('file_b',652,550,64,62,'<',32);button('file_n',720,550,64,62,'>',32);glass('cut',236,62);button('builtin',1028,550,236,62,'Built-in sample',22);

// ---- MIX
bg('bg_mix',c=>{for(let i=0;i<8;i++)card(c,8+i*158,130,154,424);card(c,8,560,632,62);card(c,648,560,624,62);label(c,'Volume',22,592);label(c,'Pump',664,592)});
for(let i=0;i<8;i++){choice('mute'+i,12+i*158,402,146,66,'Mute',26,HOT,ONHOT);choice('solo'+i,12+i*158,474,146,66,'Solo',26)}

// ---- SONG
bg('bg_song',c=>{card(c,8,130,826,490);label(c,'Starter songs (Undo brings yours back)',22,154,INK);card(c,842,130,430,180);label(c,'Patterns that play in turn',856,154);card(c,842,318,430,186);label(c,'Key',856,350);label(c,'Scale',856,430);T(c,'Drag, or tap twice for a list',856,484,F.b(20),DIM,'left')});
SONGS.forEach(([n,b,k],i)=>{const x=16+(i%3)*271,y=178+(i/3|0)*146,w=267,h=140;for(const s of['_off','_on',''])put(s?'song'+i+s:'song_lit'+i,x,y,w,h,c=>{card(c,0,0,w,h,s=='_on'?{fill:'#fff',edge:'#fff'}:s?{fill:P2,edge:EDGE}:{fill:'#1b3a4a',edge:BLUE,width:4});const d=s=='_on';T(c,n,18,42,F.h(26),d?BG:INK,'left',w-34);T(c,b,18,82,F.b(24),d?BG:ICE,'left');T(c,k,18,112,F.b(22),d?BG:DIM,'left')})});
['A','B','C','D'].forEach((t,i)=>choice('ch'+i,852+i*104,176,98,122,t,40));button('undo2',842,512,212,108,'Undo',28);button('over',1060,512,212,108,'Empty song',26,1);
put('menu_edge',0,0,310,62,c=>card(c,0,0,310,62,{fill:P2,edge:EDGE}));strip('clear',0,0,310,62,2,()=>{});

async function names(){await Promise.all(['700 20px Ub','600 20px Az'].map(f=>document.fonts.load(f)));return out.map(({name,x,y,w,h,frames})=>({name,x,y,w,h,frames:frames||1}))}
function render(name){const o=out.find(o=>o.name==name),k=document.createElement('canvas');k.width=o.w;k.height=o.h*(o.frames||1);o.draw(k.getContext('2d'));return k.toDataURL('image/png').split(',')[1]}
