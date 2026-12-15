const assert=require('node:assert/strict');
const fs=require('node:fs');
const {JSDOM}=require('jsdom');
const {createCanvas,ImageData}=require('@napi-rs/canvas');
const file=fs.readFileSync('build/Inbetween-02.html','utf8');
const env=new JSDOM(file,{url:'file:///Inbetween-02.html',runScripts:'outside-only',pretendToBeVisual:true});
const w=env.window,d=w.document;
const elm=id=>d.getElementById(id);
const bitmap=createCanvas(960,640);
const ctx=bitmap.getContext('2d');
const raf=[];
let now=500;
w.requestAnimationFrame=cb=>raf.push(cb);
w.performance.now=()=>now;
Object.assign(w,{TextDecoder,TextEncoder,ImageData});
w.HTMLCanvasElement.prototype.getContext=()=>ctx;
Object.defineProperty(w.HTMLCanvasElement.prototype,'clientWidth',{get(){return 960}});
const events=[];
w.addEventListener('error',e=>events.push(e.message));
const ready=new Promise(resolve=>w.addEventListener('skiff-settled',resolve,{once:true}));
function step(ms=50){
  now+=ms;
  const cb=raf.splice(0);
  assert.ok(cb.length,'Skiff frame hook not scheduled');
  for(const f of cb)f(now);
}
function input(id,n){
 const s=elm(id);s.value=String(n);
 s.dispatchEvent(new w.Event('input',{bubbles:true}));
}
function hit(id){elm(id).click()}
function value(id){return Number(elm(id).value)}
function ptr(type,x,y){elm('stage').dispatchEvent(new w.MouseEvent(type,{bubbles:true,clientX:x,clientY:y}))}
async function check(){
  assert.equal(elm('skiff').children.length,0);
  w.eval(d.querySelector('script').textContent);
  let stop;
  await Promise.race([ready,new Promise((_,no)=>stop=setTimeout(()=>no(Error('No skiff-settled event')),6000))]);
  clearTimeout(stop);
  console.log('mounted',d.querySelectorAll('button').length,'buttons',elm('counter')?.textContent);
  assert.equal(d.querySelectorAll('input[type=range]').length,4);
  assert.equal(d.documentElement.lang,'en');
  assert.equal(elm('play').textContent,'Play');
  assert.equal(elm('add').textContent,'Set key');
  assert.equal(value('frame'),24);
  step();
  assert.ok(ctx.getImageData(0,0,1,1).data[3]===255);
  const a=bitmap.toBuffer('image/png');
  fs.writeFileSync('build/viewport.png',a);
  const slider=elm('frame');
  const label=elm('counter').textContent;
  for(const raw of ['12x','', '99999999999999999999']){
    Object.defineProperty(slider,'value',{value:raw,configurable:true});
    slider.dispatchEvent(new w.Event('input',{bubbles:true}));
    delete slider.value;
    assert.equal(elm('counter').textContent,label);
  }
  d.dispatchEvent(new w.KeyboardEvent('keydown',{code:'ArrowRight',ctrlKey:true,bubbles:true}));
  assert.equal(value('frame'),24);
  input('frame',0);hit('prev');assert.equal(value('frame'),95);
  hit('next');assert.equal(value('frame'),0);
  input('bend',30);hit('add');assert.equal(elm('drop').disabled,false);
  input('frame',48);input('bend',130);hit('add');
  for(const f of [24,72]){input('frame',f);assert.equal(value('bend'),80);}
  hit('play');step(126);assert.equal(value('frame'),75);
  hit('play');input('frame',0);hit('drop');assert.equal(value('bend'),130);
  hit('clear');assert.equal(value('bend'),8);assert.ok(elm('drop').disabled);
  hit('turn');step(130);assert.notEqual(value('yaw'),0);
  hit('home');assert.equal(value('yaw'),0);
  ptr('pointerdown',30,50);ptr('pointermove',126,80);ptr('pointerup',126,80);
  assert.equal(value('yaw'),28);
  ptr('pointerdown',45,35);ptr('pointercancel',45,35);ptr('pointermove',65,35);
  assert.equal(value('yaw'),28);
  const bad=new w.MouseEvent('pointerdown',{bubbles:true,clientX:1,clientY:2});
  Object.defineProperty(bad,'clientY',{value:NaN});
  elm('stage').dispatchEvent(bad);
  ptr('pointermove',100,30);
  assert.equal(value('yaw'),28);
  input('yaw',-62);assert.equal(elm('degrees').textContent,'-62°');
  for(const id of ['bones','wire','ink']){
    const v=elm(id).getAttribute('aria-pressed');hit(id);
    assert.notEqual(elm(id).getAttribute('aria-pressed'),v);
  }
  d.dispatchEvent(new w.KeyboardEvent('keydown',{key:'ArrowRight',code:'ArrowRight',bubbles:true}));
  assert.equal(value('frame'),1);
  step();assert.notDeepEqual(bitmap.toBuffer('image/png'),a);
  input('frame',0);hit('play');
  for(let i=0;i<96;i++)step(1000/24);
  assert.equal(value('frame'),0);
  step(500);assert.equal(value('frame'),12);
  hit('play');step(500);assert.equal(value('frame'),12);
  input('frame',0);
  assert.equal(d.querySelectorAll('button').length,17);
  assert.equal(elm('skiff').querySelectorAll('canvas').length,1);
  assert.ok(d.querySelector('#skiff style').textContent.includes('.skiff-avatar>img'));
  const checkNodes = [...d.querySelectorAll('#skiff [id]')];
  for(let i=0;i<40;i++){input('frame',i);hit('next');}
  assert.ok(checkNodes.every(n=>n===elm(n.id)));
  for(const name of ['ink','wire','bones']){
    const v=elm(name).getAttribute('aria-pressed');hit(name);
    assert.notEqual(elm(name).getAttribute('aria-pressed'),v);
  }
  // Editing one channel must not remove pending changes on the other.
  input('frame',0);input('bend',30);input('yaw',170);input('pitch',-24);
  assert.equal(elm('view-track').getAttribute('aria-pressed'),'true');
  hit('add');hit('joint-track');hit('add');
  input('frame',48);input('bend',110);hit('add');
  input('yaw',-170);input('pitch',24);hit('add');
  assert.equal(elm('loop').disabled,true);
  assert.equal(elm('curve').textContent,'Smooth');
  hit('earlier');assert.equal(value('frame'),0);
  hit('later');assert.equal(value('frame'),48);
  hit('later');assert.equal(value('frame'),0);
  input('frame',12);assert.equal(value('yaw'),173);
  assert.equal(value('bend'),43);assert.equal(value('pitch'),-17);
  input('frame',24);assert.equal(Math.abs(value('yaw')),180);assert.equal(value('pitch'),0);
  input('frame',72);assert.equal(Math.abs(value('yaw')),180);
  input('frame',0);hit('curve');assert.equal(elm('curve').textContent,'Linear');
  input('frame',12);assert.equal(value('yaw'),175);assert.equal(value('pitch'),-12);
  hit('earlier');hit('curve');assert.equal(elm('curve').textContent,'Hold');
  input('frame',47);assert.equal(value('yaw'),170);assert.equal(value('pitch'),-24);
  input('frame',48);assert.equal(value('yaw'),-170);
  input('yaw',60);input('frame',48);assert.equal(value('yaw'),-170);
  hit('earlier');input('pitch',-10);hit('add');assert.equal(elm('curve').textContent,'Hold');
  hit('drop');assert.equal(value('yaw'),-170);assert.equal(value('pitch'),24);
  hit('clear');assert.equal(elm('loop').disabled,false);
  input('frame',24);assert.equal(value('bend'),70);
  hit('joint-track');hit('clear');hit('home');input('frame',0);hit('loop');
  assert.equal(elm('curve').textContent,'Linear');
  for(const [f,yaw] of [[24,90],[48,-180],[72,-90],[95,-4],[0,0]]) {
    input('frame',f);assert.equal(value('yaw'),yaw);
  }
  hit('turn');step(130);assert.notEqual(value('yaw'),0);
  hit('play');assert.equal(value('yaw'),0);
  assert.equal(elm('turn').getAttribute('aria-pressed'),'false');
  for(let i=1;i<=96;i++){
    step(1000/24);assert.equal(value('frame'),i%96);
    assert.ok(Math.abs(value('yaw')-((i*3.75+180)%360-180))<=.5);
  }
  hit('play');hit('clear');
  assert.deepEqual(events,[]);
  console.log('Skiff DOM, model, input, keys, drag, playback and canvas OK');
}
check().catch(e=>{console.error(e);process.exitCode=1}).finally(()=>w.close());
