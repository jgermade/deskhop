/* Runs webconfig/config.htm in a headless Chrome, with two simulated boards.
   CHROME: path of the browser. SHOTS: folder for screenshots, none if missing. */
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {fileURLToPath, pathToFileURL} from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url)), OUT = process.argv[2], SHOTS = process.env.SHOTS;
const cmake = fs.readFileSync(path.resolve(HERE, '../../CMakeLists.txt'), 'utf8');
const VERSION = 'v' + ['MAJOR', 'MINOR', 'PATCH'].map(p => cmake.match(new RegExp(`^set\\(VERSION_${p} (\\d+)\\)`, 'm'))[1]).join('.');
const page = pathToFileURL(path.resolve(HERE, '../../webconfig/config.htm')).href;
const CHROME = process.env.CHROME ||
    (process.platform === 'darwin' ? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' : 'google-chrome');
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'deskhopper-'));
const png = (name, r) => {
  if (SHOTS) fs.writeFileSync(path.join(SHOTS, `${name}.png`), Buffer.from(r.result.data, 'base64'));
};
const ch = spawn(
    CHROME,
    [
      '--headless=new', ...(process.env.CI ? ['--no-sandbox'] : []), '--remote-debugging-port=0', `--user-data-dir=${profile}`,
      '--no-first-run', '--screen-info={0,0 1512x982 label=Built-in}{-2048,-98 2048x1152 label=LS28AG700N}',
      '--window-size=1300,1000', 'about:blank'
    ],
    {stdio: ['ignore', 'ignore', 'pipe']});
const base = await new Promise((ok, no) => {
  let s = '';
  ch.stderr.on('data', d => {
    s += d;
    const m = s.match(/ws:\/\/([^/]+)\//);
    if (m) ok(m[1]);
  });
  setTimeout(() => no(Error(s)), 15000);
});
const tab = (await (await fetch(`http://${base}/json/list`)).json()).find(t => t.type === 'page');
const ws = new WebSocket(tab.webSocketDebuggerUrl);
await new Promise(r => ws.onopen = r);
let id = 0;
const P = {}, errs = [];
ws.onmessage = e => {
  const m = JSON.parse(e.data);
  if (m.id) {
    P[m.id](m);
  } else if (m.method === 'Runtime.exceptionThrown')
    errs.push(m.params.exceptionDetails.exception?.description || m.params.exceptionDetails.text);
};
const cmd = (method, params = {}) => new Promise(r => {
  P[++id] = r;
  ws.send(JSON.stringify({id, method, params}));
});
const ev = async x => {
  const r = await cmd('Runtime.evaluate', {expression: x, awaitPromise: true, returnByValue: true});
  if (r.result.exceptionDetails) throw Error(x + ' => ' + (r.result.exceptionDetails.exception?.description));
  return r.result.result.value;
};
const sleep = ms => new Promise(r => setTimeout(r, ms));
let fails = 0;
const ck = (c, t) => {
  console.log(c ? 'ok   ' : 'FALLA', t);
  fails += !c;
};
const shot = async n => {
  const r = await cmd(
      'Page.captureScreenshot',
      {format: 'png', captureBeyondViewport: true, clip: {x: 0, y: 0, width: 1300, height: 1250, scale: .8}});
  png(n, r);
};
try {
  await cmd('Page.enable');
  await cmd('Runtime.enable');
  await cmd('Page.addScriptToEvaluateOnNewDocument', {source: fs.readFileSync(path.join(HERE, 'mock.js'), 'utf8')});
  await cmd('Page.navigate', {url: page});
  await sleep(1500);
  // FONT: con otra letra los textos ocupan otro ancho
  if (process.env.FONT) await ev(`document.body.style.fontFamily=${JSON.stringify(process.env.FONT)}`);
  ck(await ev(`!!document.getElementById('desk')`), 'la pagina comprimida se abre');
  ck(await ev(
         `document.title+'|'+el('connection').textContent+'|'+document.querySelector('[data-output="0"]').textContent`) ===
         'DeskHopper Config|Not connected|Output A',
     'cabecera sin conectar');
  ck(await ev(`[...document.querySelectorAll('#home path')].map(p=>p.getAttribute('fill')).join()+'|'+getComputedStyle(document.querySelector('#home b')).color`) === '#45b3c2,#f0714a|rgb(69, 179, 194)', 'el monitor y Hopper de un color, el conejo del otro');
  ck(await ev(`el('home').target`) === '', 'sin conectar, el logo en la misma pestana');
  await shot('0-sin-conectar');
  await ev(`el('connectButton').click()`);
  await sleep(1800);
  ck(await ev(`displays.map(d=>d.name).join()`) === 'A1,B1,B2',
     'sin disposicion guardada parte de los ajustes: ' + await ev(`displays.map(d=>d.name).join()`));
  ck(await ev(
         `[document.title,el('connection').textContent,el('connectButton').hidden,...[...document.querySelectorAll('[data-output]:not(dt)')].map(e=>e.textContent)].join('|')`) ===
         'DeskHopper keyboard|Connected|true|Output keyboard|Output mouse',
     'cabecera conectada: ' + await ev(`document.title`));
  ck(await ev(`document.querySelector('.icon-keyboard').getBoundingClientRect().width>0&&!document.querySelector('.icon-mouse').getBoundingClientRect().width&&el('deviceName').title.endsWith('keyboard')`), 'icono del teclado');
  ck(await ev(`document.querySelector('[data-fw-ver]').value`) === VERSION,
     'version: ' + await ev(`document.querySelector('[data-fw-ver]').value`));
  await shot('1-inicio');
  ck(await ev(`tabs.map(t=>t.textContent).join()+'|'+(el('panelOutputs').offsetHeight>0)+'|'+el('panelLayouts').offsetHeight`) === 'Outputs,Layouts,Remaps,Device|true|0', 'empieza en Outputs');
  await ev(`el('tabLayouts').click()`);
  const vis = async () => await ev(
      `(()=>{const t=tabs.find(t=>t.getAttribute('aria-selected')==='true');selectTab(el('tabOutputs'));const v=[11,17,14,15,12,16,18,19,20,21,22].filter(k=>document.querySelector('[data-key="'+k+'"]').closest('.field:not([inert])')?.offsetHeight>0).join();selectTab(t);return v})()`);
  ck(await vis() === '11,17,14,15,12,16,18,19', 'sin disposicion se ven todas menos el salvapantallas: ' + await vis());
  // escritorio del usuario
  await ev(
      `(()=>{const mk=(name,out,inch,w,h,main,fixed)=>{const d=newDisplay(name,out);d.osW=w;d.osH=h;resize(d,inch);Object.assign(d,{main,fixed});return d;};
  const dell=mk('DELL',0,23.8,1920,1080,true,null),arz=mk('Arzopa',0,14,1440,960,false,[448,1080]),sam=mk('Samsung',1,28,2048,1152,false,[-2048,-98]),mb=mk('MacBook',1,14.2,1512,982,true,null);
  arz.x=172;arz.y=dell.h;sam.x=dell.w;sam.y=dell.h-sam.h;mb.x=sam.x+sam.w;mb.y=dell.h-mb.h;displays=[dell,arz,sam,mb];selected=arz;renderLayout();})()`);
  console.log(
      '   SO:',
      await ev(`[0,1].flatMap(o=>[...osArrangement(o)].map(([d,p])=>d.name+' '+[p.x,p.y,p.w,p.h].join(','))).join(' | ')`));
  ck(!(await ev(`checkLayout().errors.length`)), 'sin errores: ' + JSON.stringify(await ev(`checkLayout()`)));
  await shot('2-escritorio');
  await ev(`saveLayout(displays)`);
  ck((await ev(`el('layoutStatus').textContent`)).startsWith('Saved on both'), await ev(`el('layoutStatus').textContent`));
  ck(await vis() === '12,16,18,19', 'con disposicion desaparecen las cuatro: ' + await vis());
  await ev(
      `(()=>{const s=document.querySelector('[data-key="19"]');s.value=2;s.dispatchEvent(new Event('input',{bubbles:true}));s.dispatchEvent(new Event('change',{bubbles:true}));const r=document.querySelector('[data-key="42"]');r.value=24;r.dispatchEvent(new Event('input',{bubbles:true}));r.dispatchEvent(new Event('change',{bubbles:true}));})()`);
  await sleep(200);
  await ev(`document.querySelector('[data-save-settings]').click()`);
  await sleep(200);
  ck(await vis() === '12,16,18,19,20,21,22', 'al activar el salvapantallas salen sus opciones: ' + await vis());
  ck(await ev(
         `[__set[0][42],__set[0][43],__set[1][42],__set[1][43],__set[0][12],__set[0][19],document.querySelectorAll('.output output')[1].value].join()`) ===
         '24,43,24,43,,2,24',
     'la velocidad cambia los dos ejes en las dos placas: ' + await ev(`JSON.stringify(__set)`));
  await ev(`el('tabOutputs').click()`);
  ck(await ev(`el('panelLayouts').offsetHeight===0&&!el('panelOutputs').contains(el('layoutSave'))&&!el('panelLayouts').querySelector('[data-save-settings]')&&el('panelOutputs').querySelectorAll('[data-save-settings]').length===1`),
     'Layouts y Outputs, cada uno con su guardar');
  await sleep(150);
  {
    const r = await cmd('Page.captureScreenshot', {format: 'png'});
    png('7b-opciones', r);
  }
  {
    // la inercia: se envia al soltar la barra, y la zona de prueba no mueve la pagina
    ck(await ev(`document.querySelectorAll('.only-with-inertia[inert]').length`) === 3, 'apagada, sus ajustes no se pueden tocar');
    ck(await ev(`(()=>{const i=document.querySelector('[data-key="89"]');i.value=6;i.dispatchEvent(new Event('input',{bubbles:true}));i.dispatchEvent(new Event('change',{bubbles:true}));return i.max})()`) === '10' &&
       (await sleep(50), await ev(`[__set[0][89],__set[1][89]].join()`)) === '6,6' && !await ev(`document.querySelectorAll('.only-with-inertia[inert]').length`), 'la inercia se envia a las dos placas al soltar la barra');
    await ev(`el('wheelList').scrollIntoView({block:'center'})`);
    await sleep(150);
    const [x, y, top] = JSON.parse(await ev(`(()=>{const r=el('wheelList').getBoundingClientRect();return JSON.stringify([r.x+40,r.y+40,scrollY])})()`));
    const drawn = () => ev(`(()=>{const c=el('wheelGraph');return c.getContext('2d').getImageData(0,0,c.width,c.height).data.filter((v,i)=>i%4===3&&v).length})()`);
    ck(await drawn() === 0, 'la grafica empieza vacia');
    let wait = 20;
    for (let i = 0; i < 16; i++) {
      await cmd('Input.dispatchMouseEvent', {type: 'mouseWheel', x, y, deltaX: 0, deltaY: Math.max(12, 200 - i * 12)});
      await sleep(i < 7 ? 20 : wait += 8);
    }
    await sleep(200);
    ck(await ev(`el('wheelList').scrollTop`) > 500 && await ev(`scrollY`) === top, 'la rueda mueve la lista, no la pagina');
    ck(await drawn() > 1000, 'y la dibuja');
    png('19-inercia', await cmd('Page.captureScreenshot', {format: 'png'}));
    await cmd('Input.dispatchMouseEvent', {type: 'mouseWheel', x, y, deltaX: 0, deltaY: -30000});
    await sleep(300);
    await cmd('Input.dispatchMouseEvent', {type: 'mouseWheel', x, y, deltaX: 0, deltaY: -300});
    await sleep(200);
    ck(await ev(`el('wheelList').scrollTop`) === 0 && await ev(`scrollY`) === top, 'ni al llegar al principio');
    ck(await ev(`el('home').href+'|'+el('home').target`) === 'https://jgermade.github.io/deskhopper/|_blank', 'el logo lleva a la web, en otra pestana si esta conectado');
  }
  await ev(`el('settingsMouse').scrollIntoView()`);
  await sleep(150);
  {
    const r = await cmd('Page.captureScreenshot', {format: 'png'});
    png('7c-raton', r);
  }
  await ev(`el('tabLayouts').click();scrollTo(0,0)`);
  ck(await ev(`__bad`) === 0, 'mensajes bien formados: ' + await ev(`__sent`));
  fs.writeFileSync(path.join(OUT, 'layout.bin'), Buffer.from(await ev(`Array.from(__boards[1].cur[0])`)));
  const before = await ev(`JSON.stringify(displays.map(d=>Object.entries(d).sort()))`);
  await ev(`displays=[];deviceValues[88]=1;readLayout()`);
  ck(await ev(`JSON.stringify(displays.map(d=>Object.entries(d).sort()))`) === before, 'leer devuelve lo guardado');
  /* el cursor en tiempo real */
  await sleep(50);
  ck(await ev(`(__cursor||[0,0]).every(n=>n>0)`), 'pide el cursor a las dos placas');
  await ev(`__cursorAt(displays[1].out, 1, 16384, 8192)`);
  await sleep(20);
  ck(await ev(`(()=>{const c=el('deskCursor'),d=displays[1];if(!c)return false;const b=c.getBBox();return Math.abs(b.x-(d.x+d.w/2))<1&&Math.abs(b.y-(d.y+d.h/4))<1&&document.querySelector('#desk g[data-i="1"]').classList.contains('has-cursor')})()`),
     'dibuja el cursor en su monitor');
  {
    const r = await cmd('Page.captureScreenshot', {format: 'png'});
    png('7d-cursor', r);
  }
  await ev(`__cursorAt(1 - displays[1].out, 1, 0, 0)`);
  await sleep(20);
  ck(await ev(`!el('deskCursor')`), 'sin cursor si la salida no coincide');
  await ev(`__cursorAt(displays[0].out, 0, 100, 100)`);
  await sleep(20);
  await ev(`renderDesk()`);
  ck(await ev(`!!el('deskCursor')`), 'redibujar la mesa mantiene el cursor');
  // arrastrar con el raton de verdad
  const at = async n =>
      JSON.parse(await ev(`(()=>{const g=[...document.querySelectorAll('#desk g')][displays.findIndex(d=>d.name==='${
          n}')].getBoundingClientRect();return JSON.stringify([g.x+g.width/2,g.y+g.height/2])})()`));
  let [x, y] = await at('MacBook');
  const m = (type, x, y) => cmd('Input.dispatchMouseEvent', {type, x, y, button: 'left', buttons: 1, clickCount: 1});
  const y0 = await ev(`displays[3].y`);
  await m('mousePressed', x, y);
  for (let i = 1; i <= 10; i++) await m('mouseMoved', x + 1, y - 6 * i);
  await m('mouseReleased', x + 1, y - 60);
  ck(await ev(`displays[3].y`) < y0 && await ev(`displays[3].x===displays[2].x+displays[2].w`),
     'arrastrar mueve y ajusta al borde');
  ck(await ev(`selected.name`) === 'MacBook', 'queda seleccionado');
  // errores
  await ev(`displays[3].x+=300;displays[3].y=2000;renderLayout()`);
  ck(await ev(`el('layoutSave').disabled`), 'separado: no deja guardar: ' + await ev(`checkLayout().errors.join(' ')`));
  await ev(`readLayout()`);
  await ev(`document.querySelector('[data-key="46"]').value=3;renderChecks()`);
  ck(await ev(`el('layoutSave').disabled`), 'Windows con dos monitores no se puede guardar');
  await ev(`document.querySelector('[data-key="46"]').value=2;renderChecks()`);
  await ev(`displays[0].name='Ñandú <b>&amp;';renderLayout()`);
  await ev(`saveLayout(displays).then(readLayout)`);
  console.log('   nombre recortado:', await ev(`displays[0].name`));
  ck(!(await ev(`document.querySelector('#desk b')`)), 'nombre escapado');
  await ev(`__deaf=true;saveLayout(displays)`);
  ck((await ev(`el('layoutStatus').textContent`)).includes('Output mouse\'s board did not answer'),
     'avisa si la otra placa no responde');
  await ev(`__deaf=false`);
  await ev(`saveLayout([])`);
  ck(await ev(`__boards[0].cur[0]===null&&__boards[1].cur[0]===null`), await ev(`el('layoutStatus').textContent`));
  ck(await vis() === '11,17,14,15,12,16,18,19,20,21,22', 'al quitar la disposicion vuelven: ' + await vis());
  ck(await ev(`!document.querySelector('details').open`), 'la comprobacion de MacOS sale plegada');
  await ev(`readLayout()`);
  await ev(
      `document.querySelector('details').open=true;selected=displays.find(d=>d.name.startsWith('B2'))||displays[1];renderLayout();document.querySelector('#isAuto').click()`);
  ck(await ev(`!!selected.fixed&&!document.querySelector('[data-field=osX]').readOnly`), 'se puede fijar la posicion de MacOS');
  await shot('3-abierto');

  // perfiles
  {
    const prof = () => ev(`[...document.querySelectorAll('[data-profile]')].map(b=>(b.getAttribute('aria-pressed')==='true'?'*':'')+b.getAttribute('aria-label').slice(8)).join('|')`);
    const go = p => ev(`document.querySelector('[data-profile="${p - 1}"]').click()`), st = () => ev(`el('layoutStatus').textContent`);
    const names = () => ev(`displays.map(d=>d.name+d.out).join()`);
    await ev(`selected=null;displays.forEach(d=>d.fixed=null);displays[0].name='Uno';saveLayout(displays)`);
    ck(await prof() === '*1, in use|2, empty|3, empty|4, empty', 'perfiles: ' + await prof());
    const one = await names();
    // nada se mueve: posicion de todo lo que se ve en la barra y en la tarjeta
    const where = (panel, extra = '') => ev(`JSON.stringify([...document.querySelectorAll('.top button:not([hidden]),.top h1,#connection,${panel} button,${panel} h2,${panel} h3,${panel} kbd,${panel} #desk,${panel} input,${panel} select,${panel} progress${extra}')].filter(e=>e.offsetHeight||e.id==='desk').map(e=>{const r=e.getBoundingClientRect();return [e.id||e.textContent.trim().slice(0,12)||e.name,r.x,r.y,r.width].map(v=>typeof v==='number'?Math.round(v):v).join(' ')}))`);
    const moved = (a, b) => { const x = JSON.parse(a).map(v => v), y = JSON.parse(b), cut = v => v.replace(/^\D*/, ''); return x.length !== y.length ? `${x.length} -> ${y.length}` : x.filter((v, i) => v.slice(-14) !== y[i].slice(-14)).join(' | '); };
    await ev(`tabs.forEach(t=>t.getAttribute('aria-selected')==='true'||0);selectTab(el('tabLayouts'));showStatus('layoutStatus','');scrollTo(0,0)`);
    const before = await where('#panelLayouts');
    const still = async w => { const m = moved(before, await where('#panelLayouts')); ck(!m, `no se mueve nada ${w}${m && ': ' + m}`); };
    await go(3);
    await still('al cambiar de perfil');
    await ev(`showStatus('layoutStatus','Un mensaje largo. '.repeat(12),true)`);
    await still('con un mensaje largo');
    ck(await ev(`(()=>{const r=el('layoutStatus').getBoundingClientRect();return r.bottom<=innerHeight&&r.left>=0&&r.right<=innerWidth})()`), 'y el mensaje se ve entero');
    await ev(`el('layoutStatus').click()`);
    ck(await st() === '', 'se quita con un clic');
    await ev(`showNotice('Aviso')`);
    await still('con un aviso');
    await ev(`el('noticeClose').click();showNotice('Aviso')`);
    ck(await ev(`el('notice').hidden`), 'el aviso cerrado no vuelve');
    await ev(`showNotice('');displays[0].x+=900;renderLayout()`);
    ck(await ev(`el('layoutWarnings').children.length>0`), 'al separar un monitor avisa');
    await still('con avisos en el dibujo');
    {
      const r = await cmd('Page.captureScreenshot', {format: 'png'});
      png('17-avisos', r);
    }
    await ev(`displays[0].x-=900;renderLayout()`);
    await go(1);
    await ev(`selectTab(el('tabOutputs'))`);
    const outputs = await where('#panelOutputs');
    await ev(`document.querySelectorAll('.screensaver-mode select').forEach(s=>{s.value=s.value==='0'?1:0;s.dispatchEvent(new Event('input',{bubbles:true}))})`);
    ck(!moved(outputs, await where('#panelOutputs')), 'no se mueve nada con el salvapantallas');
    await ev(`document.querySelectorAll('.screensaver-mode select').forEach(s=>{s.value=s.getAttribute('fetched-value');s.dispatchEvent(new Event('input',{bubbles:true}))});selectTab(el('tabLayouts'))`);
    await go(2);
    ck(await names() === one, 'uno vacio empieza como copia');
    ck(await ev(`el('layoutReset').disabled&&el('profileUse').disabled`), 'nada que borrar ni que usar todavia');
    await ev(`displays[0].name='Dos';renderLayout()`);
    await go(1);
    ck(await names() === one, 'cambiar el 2 no toca el 1');
    await go(2);
    ck((await names()).startsWith('Dos'), 'y el dibujo sin guardar espera');
    await ev(`el('layoutSave').click()`);
    await sleep(900);
    ck((await st()).includes('Left Ctrl + Left Shift + 2') && await ev(`!!__boards[0].cur[2]&&!!__boards[1].cur[2]&&__vals[87]===0`),
       'guardado en las dos sin usarlo: ' + await st());
    await shot('13-perfiles');
    await ev(`el('profileUse').click()`);
    await sleep(60);
    ck(await prof() === '1, saved|*2, in use|3, empty|4, empty', 'usarlo desde la pagina: ' + await prof());
    await ev(`__use(0)`);
    await sleep(60);
    ck((await prof()).startsWith('1, in use|*2, saved') && await st() === 'Profile 1 is in use now.', 'el atajo se ve en la pagina');
    await ev(`readHandler()`);
    ck(await names() === one, 'al leer abre el que se usa');
    await go(2);
    ck((await names()).startsWith('Dos'), 'y el 2 vuelve de la placa');
    await ev(`el('layoutReset').click()`);
    ck(await ev(`el('confirmTitle').textContent`) === 'Delete profile 2?', 'borrar un perfil lo pregunta');
    await ev(`document.querySelector('#confirmDialog [value=yes]').click()`);
    await sleep(900);
    ck(await ev(`!__boards[0].cur[2]&&!!__boards[0].cur[0]&&document.body.classList.contains('has-layout')`), 'borra solo ese: ' + await st());
    await go(1);
  }

  // restablecer
  await ev(`saveLayout(displays)`);
  const dib = await ev(`JSON.stringify(displays)`),
        sale = v => ev(`document.querySelector('#confirmDialog [value=${v}]').click()`);
  await ev(`el('layoutReset').click()`);
  ck(await ev(`el('confirmDialog').open&&document.activeElement.value==='cancel'`),
     'Reset layout pide confirmacion, con Cancel por defecto');
  {
    const r = await cmd('Page.captureScreenshot', {format: 'png'});
    png('5-reset', r);
  }
  await sale('cancel');
  await sleep(400);
  ck(await ev(`!!__boards[0].cur[0]&&!!__boards[1].cur[0]&&!el('confirmDialog').open`), 'cancelar no toca nada');
  await ev(`el('layoutReset').click()`);
  await cmd('Input.dispatchKeyEvent', {type: 'keyDown', key: 'Escape', code: 'Escape', windowsVirtualKeyCode: 27});
  await sleep(400);
  ck(await ev(`!!__boards[0].cur[0]&&!el('confirmDialog').open`), 'Esc tampoco');
  await ev(`el('layoutReset').click()`);
  await sale('yes');
  await sleep(900);
  ck(await ev(`!__boards[0].cur[0]&&!__boards[1].cur[0]`) && await ev(`JSON.stringify(displays)`) === dib,
     'confirmar la borra y conserva el dibujo: ' + await ev(`el('layoutStatus').textContent`));
  // pestanas
  ck(await ev(`el('panelRemaps').offsetHeight+el('panelOutputs').offsetHeight`) === 0, 'sigue en Layouts');
  await shot('6-outputs');
  await ev(`el('tabOutputs').click();document.querySelector('.column').scrollIntoView()`);
  await sleep(200);
  ck(await ev(`Math.round(document.querySelector('.top').getBoundingClientRect().top)`) === 0, 'la cabecera se queda arriba');
  {
    const r = await cmd('Page.captureScreenshot', {format: 'png'});
    png('7-ajustes', r);
  }
  await ev(`scrollTo(0,0)`);
  await ev(`el('tabRemaps').click()`);
  ck(await ev(`el('panelOutputs').offsetHeight===0&&el('panelRemaps').offsetHeight>0`), 'pestana Remaps');
  // remapeos
  await sleep(200);
  /* Only one remap shows its controls, open it first */
  const edit = i => `document.querySelector('.remap[data-i="${i}"] [data-do=edit]')?.click();`;
  const click = async (i, side, what) =>
            ev(`${edit(i)}document.querySelector('.remap[data-i="${i}"] ${side ? `[data-side=${side}] ` : ''}[data-do=${what}]').click()`),
        press = async (...a) => {
          await ev(`__press(${a.join()})`);
          await sleep(15);
        };
  const pick = (i, side, v) => ev(`(()=>{${edit(i)}const s=document.querySelector('.remap[data-i="${i}"] ${
      side ? `[data-side=${side}] [data-do=add]` :
             '[data-do=outputs]'}');s.value='${v}';s.dispatchEvent(new Event('change',{bubbles:true}))})()`);
  const names = () => ev(`remaps.map(r=>comboName(r.from)+' => '+(comboName(r.to)||'nada')+' @'+r.outputs).join(' | ')`);
  const banner = () => ev(`(()=>{const r=el('captureBanner').getBoundingClientRect();return r.height>0&&r.top===0})()`);
  ck(!(await banner()), 'sin detectar no hay banner');
  for (let i = 0; i < 4; i++) await ev(`el('remapAdd').click()`);
  ck(await ev(`el('remapSave').disabled`), 'remapeo vacio no se guarda');
  await click(0, 'from', 'capture');
  ck(await ev(`__cap`) === 1, 'pide la captura al DeskHop');
  await ev(`el('remaps').scrollIntoView()`);
  ck(await banner(), 'banner al detectar: ' + await ev(`el('captureBanner').innerText`));
  {
    const r = await cmd('Page.captureScreenshot', {format: 'png'});
    png('6-banner', r);
  }
  await press(1, 0);
  await press(1, 0, 6);
  await press(0, 0, 6);
  await press(0, 0);
  await click(0, 'to', 'capture');
  await press(8, 0);
  await press(8, 0, 6);
  await press(8, 0);
  await press(0, 0);
  await click(1, 'from', 'capture');
  await press(0, 8);
  await press(0, 0);
  await pick(1, 'to', 'k104');
  await pick(1, 'to', 'm3');
  await pick(1, '', '2');
  await click(2, 'from', 'capture');
  await press(1, 0);
  await press(1, 1);
  await press(0, 0);
  await click(2, 'to', 'capture');
  await press(0, 2);
  await press(0, 0);
  await click(3, 'from', 'capture');
  await press(0, 0, 242);
  await press(0, 0);
  ck(await ev(`comboName(remaps[3].from)`) === 'Scroll left', 'captura la rueda inclinada');
  await click(3, 'from', 'clear');
  await pick(3, 'from', 'k57');
  await pick(3, '', '1');
  ck(await ev(`__cap`) === 0, 'cierra la captura');
  ck(!(await banner()), 'el banner desaparece');
  await click(3, 'to', 'capture');
  await sleep(10500);
  ck(!(await banner()) && await ev(`__cap`) === 0, 'y a los 10 s se cancela solo');
  /* monitor de teclas */
  await ev(`el('monitorStart').click()`);
  await sleep(20);
  ck(await ev(`__cap`) === 2, 'el monitor lo pide al DeskHop');
  ck(!(await banner()), 'el monitor no saca el banner de deteccion');
  await press(0, 0, 100);
  await ev(`__sentOut(0, 0, 0x35)`);
  await ev(`window.dispatchEvent(new KeyboardEvent('keydown', {code: 'Backquote', key: 'º'}))`);
  await press(0, 0);
  await ev(`__sentOut(0, 0)`);
  await sleep(20);
  const log = await ev(`el('monitorLog').textContent`);
  console.log(log.split('\n').map(l => '    ' + l).join('\n'));
  ck(/keyboard  .*\(0x64\)/.test(log) && /sent    .*\(0x35\)/.test(log) && /browser keydown code=Backquote key="º"/.test(log),
     'el monitor muestra lo que entra, lo que sale y lo que llega');
  ck(/keyboard  nothing/.test(log) && /sent    nothing/.test(log), 'y cuando se suelta');
  ck(await ev(`remaps.length`) === 4, 'el monitor no toca los remapeos');
  await ev(`el('monitorStart').click()`);
  await sleep(20);
  ck(await ev(`__cap`) === 0 && /--- stopped/.test(await ev(`el('monitorLog').textContent`)), 'parar el monitor');
  console.log('   ', await names());
  ck(await names() ===
         'Left Ctrl + C => Left Cmd/Win + C @3 | Back button => Left Cmd/Win + F13 @2 | Left Ctrl + Left click => Right click @3 | Caps Lock => nada @1',
     'captura y lista');
  {
    const y = await ev(`Math.round(el('remaps').getBoundingClientRect().top+scrollY)`);
    const r = await cmd(
        'Page.captureScreenshot',
        {format: 'png', captureBeyondViewport: true, clip: {x: 0, y, width: 1300, height: 1000, scale: .8}});
    png('4-remapeos', r);
  }
  const rn = await names();
  await ev(`el('remapSave').click()`);
  await sleep(900);
  ck((await ev(`el('remapStatus').textContent`)).startsWith('Saved'), 'remapeos: ' + await ev(`el('remapStatus').textContent`));
  fs.writeFileSync(path.join(OUT, 'keymap.bin'), Buffer.from(await ev(`Array.from(__boards[1].cur[1])`)));
  await ev(`window.__r=remaps`);
  {
    const p = JSON.parse(await ev(
        `(()=>{const e=document.querySelector('.remap [data-do=remove] svg');e.scrollIntoView({block:'center'});const b=e.getBoundingClientRect();return JSON.stringify([b.x+b.width/2,b.y+b.height/2])})()`));
    for (const type of ['mousePressed', 'mouseReleased'])
      await cmd('Input.dispatchMouseEvent', {type, x: p[0], y: p[1], button: 'left', clickCount: 1});
  }
  ck(await ev(`remaps.length===__r.length-1&&remaps[0]===__r[1]`), 'el icono quita su remapeo');
  await ev(`remaps=__r;renderRemaps()`);
  {
    const json = await ev(`exportRemaps(remaps)`);
    ck(JSON.parse(json).remaps.length === 4 && /"name": "Left Ctrl \+ C -> Left Cmd\/Win \+ C"/.test(json), 'exporta JSON: ' + json.slice(0, 120));
    await ev(`addImported(${JSON.stringify(json)})`);
    ck(await ev(`remaps.length`) === 4 && /already/.test(await ev(`el('remapStatus').textContent`)), 'importar lo mismo no duplica');
    const swap = JSON.stringify({remaps: [{from: {keys: [100]}, to: {keys: [53]}, outputs: 1}, {from: {keys: [53]}, to: {keys: [100]}, outputs: 1}]});
    await ev(`addImported(${JSON.stringify(swap)})`);
    ck(await ev(`remaps.length`) === 6 && await ev(`remaps[4].from.keys[0]===100&&remaps[4].to.keys[0]===53&&remaps[5].outputs===1`)
       && /Added 2/.test(await ev(`el('remapStatus').textContent`)), 'importa y anade al final');
    for (const bad of ['{', '{"remaps":[{"from":{"keys":[300]}}]}', '{"remaps":[{"from":{"keys":[4]},"outputs":5}]}', '{}']) {
      await ev(`addImported(${JSON.stringify(bad)})`);
      ck(await ev(`remaps.length`) === 6 && /Could not import/.test(await ev(`el('remapStatus').textContent`)), 'rechaza ' + bad);
    }
    const paste = (t, on = 'document.body') =>
        ev(`(()=>{const d=new DataTransfer();d.setData('text/plain',${JSON.stringify(t)});${on}.dispatchEvent(new ClipboardEvent('paste',{clipboardData:d,bubbles:true,cancelable:true}))})()`);
    await ev(`remaps=__r.slice();renderRemaps();el('tabLayouts').click()`);
    await paste('hola');
    ck(await ev(`!el('toast').hidden&&!el('importDialog').open&&/not a list of remaps/.test(el('toast').textContent)`), 'pegar otra cosa saca un toast');
    await paste(swap);
    ck(await ev(`el('importDialog').open&&!el('panelRemaps').hidden&&el('importText').value===${JSON.stringify(swap)}&&!el('importAdd').disabled`),
       'pegar remapeos abre la modal en Remaps');
    {
      const y = await ev(`Math.round(scrollY)`);
      png('4b-importar', await cmd('Page.captureScreenshot', {format: 'png', clip: {x: 0, y, width: 1300, height: 900, scale: .8}}));
    }
    await ev(`el('importText').value='{"remaps":[{"from":{"keys":[999]}}]}';el('importText').dispatchEvent(new Event('input'))`);
    ck(await ev(`el('importAdd').disabled&&/not valid/.test(el('importError').textContent)`), 'la modal avisa si no vale');
    await ev(`el('importText').value=${JSON.stringify(swap)};el('importText').dispatchEvent(new Event('input'));el('importAdd').click()`);
    await sleep(50);
    ck(await ev(`!el('importDialog').open&&remaps.length===6`), 'Add them los anade');
    await ev(`el('remapImport').click()`);
    ck(await ev(`el('importDialog').open&&el('importText').value===''&&el('importAdd').disabled`), 'Import abre la modal vacia');
    await paste('hola', `el('importText')`);
    ck(await ev(`el('importDialog').open&&el('toast').textContent!==''`), 'pegar en la modal no la toca');
    await ev(`el('importDialog').close()`);
    await sleep(20);
    ck(await ev(`remaps.length`) === 6, 'cancelar no anade nada');
    await ev(`remaps=__r;renderRemaps()`);
  }
  await cmd('Emulation.setDeviceMetricsOverride', {width: 1700, height: 900, deviceScaleFactor: 1, mobile: false});
  ck(await ev(
         `(()=>{const c=[...document.querySelectorAll('.container')].map(e=>e.getBoundingClientRect());return c.length===2&&c.every(r=>r.width===1200&&r.x===c[0].x)&&document.querySelector('.top').offsetWidth===document.documentElement.clientWidth})()`),
     'contenedores de 1200 alineados');
  await ev(`el('tabLayouts').click();scrollTo(0,900)`);
  await sleep(200);
  ck(await ev(
         `(()=>{const v=b=>{const r=el(b).getBoundingClientRect();return document.elementFromPoint(r.x+r.width/2,r.y+r.height/2)===el(b)};const g=document.querySelector('#panelLayouts .save-bar').getBoundingClientRect().top-document.querySelector('.top').getBoundingClientRect().bottom;return v('layoutSave')&&v('layoutSave')&&Math.abs(g)<1.5})()`),
     'guardar siempre a la vista al bajar');
  {
    const r = await cmd('Page.captureScreenshot', {format: 'png'});
    png('8-ancho', r);
  }
  await cmd('Emulation.setDeviceMetricsOverride', {width: 500, height: 900, deviceScaleFactor: 1, mobile: false});
  ck(await ev(`document.documentElement.scrollWidth<=innerWidth`), 'estrecho: sin desbordar');
  await ev(`scrollTo(0,900)`);
  await sleep(200);
  ck(await ev(
         `Math.abs(document.querySelector('#panelLayouts .save-bar').getBoundingClientRect().top-document.querySelector('.top').getBoundingClientRect().bottom)<1.5`),
     'estrecho: la barra sigue bajo la cabecera');
  {
    const r = await cmd('Page.captureScreenshot', {format: 'png'});
    png('9-estrecho', r);
  }
  await ev(`el('tabRemaps').click();scrollTo(0,0)`);
  await cmd('Emulation.clearDeviceMetricsOverride');
  await ev(`remaps=[];readRemaps()`);
  ck(await names() === rn, 'leer devuelve los remapeos');
  ck(await ev(`__boards[0].cur[0]===null`), 'no toca la disposicion');
  await click(0, 'to', 'capture');
  await press(0, 0, 4, 5, 6, 7);
  await press(0, 0);
  ck((await ev(`el('remapStatus').textContent`)).startsWith('Up to 3'), 'mas de 3 teclas: avisa');
  await ev(`remaps.push({from:{mods:1,buttons:0,keys:[6]},to:emptyCombo(),outputs:1});renderRemaps()`);
  ck(await ev(`el('remapSave').disabled`), 'repetido: ' + await ev(`el('remapWarnings').textContent`));
  await ev(
      `remaps=[{from:{mods:1,buttons:0,keys:[57]},to:{mods:0,buttons:0,keys:[4]},outputs:3},{from:{mods:0,buttons:1,keys:[]},to:emptyCombo(),outputs:3}];renderRemaps()`);
  console.log('    avisos:', await ev(`el('remapWarnings').textContent`));
  ck(!(await ev(`el('remapSave').disabled`)), 'avisa sin bloquear');
  // deteccion, con la pagina abierta en el otro ordenador
  await ev(`__me=1;readHandler()`);
  await sleep(300);
  ck(await ev(`document.title+'|'+outName(0)+'|'+outName(1)`) === 'DeskHopper mouse|Output keyboard|Output mouse',
     'en el otro ordenador: ' + await ev(`document.title`));
  ck(await ev(
         `[...document.querySelectorAll('.column')].map(c=>[...c.querySelectorAll('h3')].map(h=>h.textContent).join()).join('|')`) ===
         'Output keyboard,Keyboard|Output mouse,Mouse',
     'cada uno bajo su salida');
  await ev(`deviceValues[85]=1;showDevice()`);
  ck(await ev(
         `[...document.querySelectorAll('.column')].map(c=>[...c.querySelectorAll('h3')].map(h=>h.textContent).join()).join('|')`) ===
         'Output mouse,Mouse|Output keyboard,Keyboard',
     'y se cambian si el teclado esta en la B');
  await ev(`readHandler()`);
  await sleep(300);
  await ev(`el('tabDevice').click()`);
  await sleep(100);
  ck(await ev(
         `el('panelDevice').offsetHeight>0&&el('panelOutputs').offsetHeight===0&&document.querySelector('[data-fw-ver]').closest('#panelDevice')!==null`),
     'pestana Device');
  {
    const r = await cmd('Page.captureScreenshot', {format: 'png'});
    png('10-device', r);
  }
  await ev(`el('tabLayouts').click()`);
  const {origin} = {origin: 'file://'};
  await cmd('Browser.grantPermissions', {permissions: ['windowManagement']});
  const show = () => ev(
      `displays.map(d=>[d.name,'AB'[d.out],d.osW+'x'+d.osH,'so',osArrangement(d.out).get(d).x,osArrangement(d.out).get(d).y,'mesa',d.x,d.y,d.w,d.h,d.main?'principal':''].join(' ')).join(' | ')`);
  await ev(`readLayout()`);
  await cmd('Runtime.evaluate', {expression: `detectDisplays()`, userGesture: true, awaitPromise: true});
  console.log('   ', await ev(`el('layoutStatus').textContent`), '\n   ', await show());
  ck(await ev(`displays.filter(d=>d.out===1).length===2&&!checkLayout().errors.length`),
     'deteccion en el otro ordenador: ' + await ev(`checkLayout().errors.join(' ')`));
  await ev(`(()=>{const s=displays.find(d=>d.osW===2048);s.name='Samsung';resize(s,28);s.x+=5;})()`);
  const w0 = await ev(`JSON.stringify(displays.map(d=>[d.name,d.x,d.y,d.w,d.h]))`);
  await cmd('Runtime.evaluate', {expression: `detectDisplays()`, userGesture: true, awaitPromise: true});
  ck(await ev(`JSON.stringify(displays.map(d=>[d.name,d.x,d.y,d.w,d.h]))`) === w0,
     'detectar de nuevo conserva nombre, tamano y sitio');
  await ev(`wipeConfigHandler()`);
  await sale('cancel');
  await sleep(100);
  ck(!(await ev(`window.__wiped`)), 'borrar todo pide confirmacion');
  await ev(`wipeConfigHandler()`);
  await sale('yes');
  await sleep(300);
  ck(await ev(`window.__wiped`) === 2, 'y borra las dos placas');
  await sleep(900);
  await ev(`el('exitButton').click()`);
  await sleep(50);
  ck(await ev(`window.__reboots`) === 2, 'Exit saca a las dos placas');
  await ev(`__unplug()`);
  ck(await ev(`el('connection').textContent+'|'+el('connectButton').hidden+'|'+document.title`) ===
         'Not connected|false|DeskHopper Config',
     'al desconectarse lo indica');

  // sin modo configuracion: hay que dar permiso con el teclado
  const open = () => ev(`el('accessDialog').open`), shown = () => ev(`el('notice').offsetHeight>0?el('noticeText').textContent:''`);
  ck(await shown() === '', 'sin avisos con la misma version');
  await ev(`__none=true;connectHandler()`);
  ck((await shown()).includes('Left Ctrl + Right Shift + C + O'), 'lista vacia: explica el modo configuracion');
  await ev(`__none=false;__dev.productId=0xc000;void connectHandler()`);
  await sleep(500);
  ck(await open() && await shown() === '' && await ev(`el('connection').textContent`) === 'Not connected' && await ev(`__refused`) === 0,
     'pide los dos Shift y no manda nada mas');
  {
    const r = await cmd('Page.captureScreenshot', {format: 'png'});
    png('11-permiso', r);
  }
  {
    // la animacion, en varios momentos, y despues con las teclas de verdad
    const at = async (n, ms) => {
      await ev(`document.getAnimations().forEach(a=>{a.pause();a.currentTime=${ms}})`);
      png(n, await cmd('Page.captureScreenshot', {format: 'png', clip: {x: 370, y: 270, width: 560, height: 400, scale: 1}}));
    };
    await at('18-teclado-1', 0);
    await at('18-teclado-2', 1100);
    ck(await ev(`document.querySelectorAll('.shift').length===2&&document.querySelectorAll('.keyboard > rect').length===59`), 'el teclado tiene los dos Shift');
    const key = (type, code) => cmd('Input.dispatchKeyEvent', {type, code, key: 'Shift', windowsVirtualKeyCode: 16, modifiers: 8});
    const live = () => ev(`keyboard.getAttribute('class')+'|'+document.querySelectorAll('.is-down').length`);
    const bar = () => ev(`(()=>{const b=document.querySelector('.hold-bar'),r=b.getBoundingClientRect(),d=b.firstElementChild.getBoundingClientRect();return Math.round((d.right-r.left)/r.width*100)})()`);
    const size = await ev(`el('accessDialog').getBoundingClientRect().height`);
    await key('keyDown', 'ShiftLeft');
    ck(await live() === 'keyboard is-live|1' && await bar() === 0, 'al pulsar uno, se hunde ese');
    png('18-teclado-3', await cmd('Page.captureScreenshot', {format: 'png', clip: {x: 370, y: 270, width: 560, height: 400, scale: 1}}));
    await key('keyDown', 'ShiftRight');
    await sleep(500);
    ck(await live() === 'keyboard is-live is-holding|2' && await ev(`el('accessDialog').getBoundingClientRect().height`) === size, 'con los dos, sin mover nada');
    { const b = await bar(); ck(b > 25 && b < 95, `la barra avanza: ${b} %`); }
    await at('18-teclado-4', 600);
    await ev(`document.getAnimations().forEach(a=>a.play())`);
    await sleep(700);
    ck(await bar() === 100, 'y llega al final en un segundo');
    await key('keyUp', 'ShiftLeft');
    await key('keyUp', 'ShiftRight');
    ck(await live() === 'keyboard|0' && await bar() === 0, 'al soltarlos vuelve a empezar');
  }
  await ev(`document.querySelector('#accessDialog [value=cancel]').click()`);
  await sleep(200);
  ck(!(await open()) && !(await ev(`__dev.opened`)), 'cancelar desconecta');
  await ev(`void connectHandler()`);
  await sleep(500);
  await ev(`__shifts()`);
  await sleep(900);
  ck(!(await open()) && await ev(`el('connection').textContent+'|'+el('exitButton').textContent+'|'+__refused`) ===
         'Connected|Disconnect|0',
     'con los dos Shift conecta');
  await ev(
      `(()=>{const s=document.querySelector('[data-key="12"]');s.value=30;s.dispatchEvent(new Event('change',{bubbles:true}));displays[0].name='Sin guardar';renderLayout()})()`);
  await sleep(50);
  ck(await ev(`__set[0][12]`) === 30, 'el ajuste se prueba en el momento');
  const n = await ev(`__asked`);
  await ev(`lastSentAt=0;dispatchEvent(new Event('pointerdown'))`);
  ck(await ev(`__asked`) === n + 1, 'usar la pagina la mantiene abierta');
  await ev(`__set[0]={};__expire()`);
  await sleep(500);
  ck(await open() && await ev(`el('accessTitle').textContent`) === 'Are you still there?', 'al caducar lo vuelve a pedir');
  await ev(`__shifts()`);
  await sleep(300);
  await ev(`document.querySelector('[data-save-settings]').click()`);
  await sleep(200);
  ck(!(await open()) && await ev(`displays[0].name+'|'+__set[0][12]+'|'+__refused`) === 'Sin guardar|30|0',
     'y no se pierde lo que habia sin guardar');
  await ev(`__vals[78]=8202;readHandler()`);
  ck((await shown()).startsWith(`This board has v0.81.2 and this page is for ${VERSION}`), 'avisa si la version es otra');
  {
    const r = await cmd('Page.captureScreenshot', {format: 'png'});
    png('12-version', r);
  }
  // actualizar el firmware
  await ev(`__vals[78]=PAGE_VERSION;readHandler()`);
  await ev(`el('tabDevice').click()`);
  const st = () => ev(`el('updateStatus').textContent`), seen = i => ev(`el('${i}').offsetHeight>0`);
  const until = async (x, ms = 8000) => { for (const end = Date.now() + ms; Date.now() < end && !await ev(x);) await sleep(50); return ev(x); };
  const tap = i => ev(`document.querySelector('[data-handler="${i}"]').click()`);
  const install = async () => { await tap('updateHandler'); await ev(`el('confirmYes').click()`); await sleep(50); };
  await tap('updateHandler');
  await sleep(50);
  ck((await st()).startsWith('Could not reach GitHub') && !await ev(`canInstall`), 'sin conexion lo dice: ' + await st());
  const device = () => ev(`JSON.stringify([...document.querySelectorAll('#panelDevice button,#panelDevice input,#panelDevice .card')].map(e=>{const r=e.getBoundingClientRect();return [r.x,r.y,r.width,r.height].map(Math.round).join()}))`);
  ck(await ev(`[host0,host1,otherVersion].map(e=>e.textContent).join('|')`) === 'Off|On|Not heard from', 'que ordenadores estan: ' + await ev(`[host0,host1,otherVersion].map(e=>e.textContent).join('|')`));
  await ev(`__vals[94]=1;__vals[95]=PAGE_VERSION;dispatchEvent(new Event('pointerdown'))`);
  await sleep(2300);
  ck(await ev(`[host0,host1,otherVersion].map(e=>e.textContent).join('|')`) === 'On|On|' + await ev(`versionName(PAGE_VERSION)`), 'y se actualiza solo: ' + await ev(`[host0,host1,otherVersion].map(e=>e.textContent).join('|')`));
  const rest = await device();
  await ev(`__publish('9.9.9',PAGE_VERSION)`);
  await tap('updateHandler');
  await sleep(50);
  ck(await st() === 'This is the latest version.' && !await ev(`canInstall`), 'al dia');
  await ev(`__publish('0.1.0',200)`);
  await tap('updateHandler');
  await sleep(50);
  ck((await st()).includes('ahead of the last release') && !await ev(`canInstall`), 'la placa va por delante');
  ck(await ev(`versionName(UPDATES_SINCE)`) === 'v0.84.2', 'se puede actualizar desde la 0.84.2');
  await ev(`__vals[78]=UPDATES_SINCE-1;readHandler()`);
  await ev(`__publish('0.98.7',19970)`);
  await tap('updateHandler');
  await sleep(50);
  ck(await seen('updateManual') && !await ev(`canInstall`) && (await ev(`el('updateFile').href`)).endsWith('/firmware/deskhopper.uf2'), 'una placa antigua: a mano');
  await ev(`__vals[78]=PAGE_VERSION+UPDATES_SINCE;readHandler()`);
  await tap('updateHandler');
  await sleep(50);
  ck(await st() === 'v0.98.7 is available.' && await ev(`el('updateButton').textContent`) === 'Install v0.98.7' && !await seen('updateManual'), 'hay una nueva');
  ck(await device() === rest, 'no se mueve nada al salir una version nueva');
  png('14-actualizar', await cmd('Page.captureScreenshot', {format: 'png'}));
  await install();
  ck(await until(`__up.at>40000`), 'la envia');
  ck(await seen('updateProgress'), 'se ve el progreso');
  ck(await device() === rest, 'ni al enviarla');
  png('15-enviando', await cmd('Page.captureScreenshot', {format: 'png'}));
  ck(await until(`el('accessDialog').open`), 'y pide los dos Shift');
  png('16-instalar', await cmd('Page.captureScreenshot', {format: 'png'}));
  ck(await ev(`__up.step===2&&__up.got.every((b,i)=>b===__image[i])&&el('accessTitle').textContent==='Install v0.98.7?'`), 'la placa tiene el archivo completo');
  await ev(`__upConfirm()`);
  ck(await until(`!isUpdating`) && (await st()).startsWith('Installing v0.98.7') && !(await open()) && !await ev(`canInstall`), await st());
  const again = async (before, after = `0`) => {
    await ev(`available=null;showUpdate();Object.assign(__up,{step:0,at:0,stopAt:0,notNewer:false});${before}`);
    await tap('updateHandler');
    await sleep(50);
    await install();
    await until(`!isUpdating||el('accessDialog').open`);
    await ev(after);
    await until(`!isUpdating`);
    return await st();
  };
  ck(await again(`0`, `document.querySelector('#accessDialog [value=cancel]').click()`) === 'Cancelled, nothing has changed.' && await ev(`__up.step`) === 0, 'cancelar');
  ck((await again(`0`, `__upExpire()`)).startsWith('Nobody confirmed'), 'nadie contesta: ' + await st());
  ck((await again(`__up.stopAt=20480`)).includes('stopped answering') && !(await open()), 'la placa deja de contestar');
  ck((await again(`__up.notNewer=true`)).includes('already has'), 'la placa la rechaza: ' + await st());
  ck((await again(`__publish('0.98.7',19970,true)`)).includes('damaged') && await ev(`__up.at`) === 0, 'descarga danada, no envia nada: ' + await st());
  ck(await ev(`__fetched.length`) === 2, 'solo pide los dos archivos');
  const reboots = await ev(`__reboots`);
  await ev(`el('exitButton').click()`);
  await sleep(100);
  ck(await ev(`!__open&&!__dev.opened&&__reboots===${reboots}&&el('connection').textContent==='Not connected'`),
     'Disconnect cierra el permiso sin reiniciar');
  ck(!errs.length, 'sin excepciones ' + errs.join(' // '));
} catch (e) {
  console.log('EXCEPCION', e.message);
  fails++;
}
console.log(fails, 'fallos');
ws.close();
ch.kill();
await new Promise(r => ch.on('exit', r));
fs.rmSync(profile, {recursive: true, force: true, maxRetries: 5});
process.exit(fails ? 1 : 0);
