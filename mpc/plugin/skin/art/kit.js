// Luma's look, the same as the handheld's and the launcher's: near-black panels, ice blue for what is set, pink for what acts.
const BG='#111315',P1='#1d2023',P2='#262a2e',EDGE='#454c52',LN='#363c41',INK='#eff1ee',DIM='#a3aba9',LCD='#070808',ICE='#86e4ff',HOT='#ff5cae',BLUE='#35b6ff',ONHOT='#2b0418',ONBLUE='#03182a';
const LANE=['#86e4ff','#35b6ff','#7a8cff','#bd7bff','#ff5cae','#ff9ccb','#ffd1e6','#c8f3ff'];
const F={h:s=>`700 ${s}px Ub`,b:s=>`600 ${s}px Az`};
function T(c,t,x,y,font,col=INK,al='center',room=0){let m=/(\d+)px/.exec(font),s=+m[1];c.font=font;while(room&&c.measureText(t).width>room){s--;c.font=font.replace(m[0],s+'px')}c.fillStyle=col;c.textAlign=al;c.textBaseline='middle';c.fillText(t,x,y)}
function box(c,x,y,w,h,r){c.beginPath();c.roundRect(x,y,w,h,r)}
function card(c,x,y,w,h,o={}){const t=o.width||2;box(c,x+t/2,y+t/2,w-t,h-t,o.r??10);c.fillStyle=o.fill||P1;c.fill();c.lineWidth=t;c.strokeStyle=o.edge||LN;c.stroke()}
const alpha=(hex,a)=>hex+Math.round(a*255).toString(16).padStart(2,'0');
