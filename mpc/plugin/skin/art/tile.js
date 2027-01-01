// Draws the two pictures the MPC's own pages show: the Sounds mode tile and the Track Edit button.  node skin/art/tile.js
const {chromium}=require('playwright'),fs=require('fs'),path=require('path');
(async()=>{const b=await chromium.launch({args:['--allow-file-access-from-files']}),p=await b.newPage();await p.goto('file://'+path.join(__dirname,'art.html'));await p.evaluate(()=>names());
 const out=path.join(__dirname,'../../browser_images');fs.mkdirSync(out,{recursive:true});
 for(const [n,w,h] of[['soundsmode',270,110],['trackedit',64,64]])fs.writeFileSync(path.join(out,n+'.png'),Buffer.from(await p.evaluate(([n,w,h])=>{const k=document.createElement('canvas');k.width=w;k.height=h;const c=k.getContext('2d');
  const ridge=(x0,y0,w,n,amp,lw)=>{for(let l=0;l<n;l++){c.beginPath();for(let x=0;x<=w;x+=2){const u=x/w,y=y0+l*amp*.75-amp*Math.sin(u*Math.PI)*(.55*Math.sin(u*14+l*.9)+.45*Math.sin(u*5-l*.6));x?c.lineTo(x0+x,y):c.moveTo(x0+x,y)}c.lineWidth=lw;c.strokeStyle=l==n-1?HOT:alpha(ICE,.35+.5*l/n);c.stroke()}};
  if(n=='trackedit'){c.beginPath();c.arc(32,32,31,0,7);c.clip();c.fillStyle=LCD;c.fillRect(0,0,64,64);ridge(4,18,56,4,12,3.5)}
  else{box(c,0,0,w,h,12);c.fillStyle=BG;c.fill();ridge(14,20,242,4,14,2.5);c.fillStyle=BG;c.globalAlpha=.75;c.fillRect(0,68,w,30);c.globalAlpha=1;T(c,'Luma 8',14,84,F.h(28),INK,'left');T(c,'GROOVEBOX',256,86,F.b(15),ICE,'right')}
  return k.toDataURL('image/png').split(',')[1]},[n,w,h]),'base64'));await b.close()})();
