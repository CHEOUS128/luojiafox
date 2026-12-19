'use strict';
// Optional Edge/Playwright test. Pass a localhost room URL to test files served by the EXE.
// Every room request is intercepted. No seat is taken and no input reaches a live room.
const assert = require('node:assert/strict');
const fs = require('node:fs/promises');
const path = require('node:path');
const { chromium } = require('playwright');

const bundle = process.argv[2] && new URL(process.argv[2]);
if (bundle && !['127.0.0.1', 'localhost', '[::1]'].includes(bundle.hostname)) throw Error('Use a localhost game URL.');
const origin = bundle ? bundle.origin : 'http://whuga.test';
const web = path.join(__dirname, '..', 'web');
const player = {slot:0, role:3, team:0, online:true, x:10, z:10, y:0, yaw:0, pitch:0,
  hp:100, maxHp:100, lifeId:1, respawn:0, stance:'standing', bodyYaw:0, bodyScale:1};
const state = {me:0, mode:'duel', phase:'playing', round:1, tick:0, seats:2, remaining:180,
  scores:[0,0], world:{width:100, depth:60}, center:{x:50,z:30,r:4}, teamPings:{marks:[],seq:0},
  players:[player, {...player,slot:1,team:1,online:false}]};
const bindings = p => p.evaluate(() => ['jump','crouch','assist'].map(a => window.whugaKeys.code(a)));
const defaults = ['Space','KeyC','KeyR'];

async function until(predicate, description) {
  const end = Date.now()+5000;
  while (Date.now()<end) {
    if (predicate()) return;
    await new Promise(resolve => setTimeout(resolve,25));
  }
  throw Error(description);
}

async function main() {
  const browser = await chromium.launch({channel:'msedge',args:['--no-proxy-server']});
  try {
    const context = await browser.newContext({viewport:{width:1200,height:800}});
    const commands = [], errors = [], observations = [], closedSessions = [];
    const fixtureTarget={yaw:.6,pitch:-.2};
    const cameraPitchOffset=5*Math.PI/180;
    const page = await context.newPage();
    page.on('pageerror', e => errors.push(String(e)));
    page.setDefaultTimeout(5000);
    async function serveFixture(route) {
      const url = new URL(route.request().url());
      if (url.origin!==origin) return route.abort();
      if (url.pathname.startsWith('/api/')) {
        let reply = {};
        switch (url.pathname) {
          case '/api/info': reply={mode:'duel',room:{seats:2,roles:[1,3,4,7],heatOptions:[]}}; break;
          case '/api/join': reply={token:'fixture-seat'}; break;
          case '/api/state': state.tick++; reply=state; break;
          case '/api/input': commands.push(route.request().postDataJSON()); break;
          case '/api/aim/game': {
            const body=route.request().postDataJSON(),o=body.observation;
            assert.equal(body.token,'fixture-seat');
            assert(Number.isInteger(body.round) && Number.isInteger(body.lifeId));
            assert.match(o.session,/^[a-f0-9]{32}$/);
            assert.equal(o.schema,'whuga-observation-v1');
            assert(Number.isInteger(o.seq) && o.seq>0 && Number.isFinite(o.time));
            assert.equal(typeof o.reset,'boolean');
            assert.deepEqual(o.observer.position,[10,.56,10]);
            assert(!('diagnostics' in o) && !('prediction' in o));
            const previous=observations.findLast(frame=>frame.session===o.session);
            if(previous) {
              assert(o.seq>previous.seq && o.time>previous.time,'A game tick must be sampled only once per active session');
              assert.equal(o.reset,false);
            } else assert.equal(o.reset,true);
            observations.push(o);
            const visible=o.armors.length>0;
            // The worker controls optical pitch; game input is five degrees above that axis.
            reply={seq:o.seq,time:o.time,source:'fixture-cpp-planner',status:visible?'tracking':'lost',valid:visible,
              yaw:fixtureTarget.yaw,pitch:fixtureTarget.pitch-cameraPitchOffset,predictionStatus:visible?'solved':'no-target'};
            break;
          }
          case '/api/aim/close': {
            const body=route.request().postDataJSON();
            assert.equal(body.game,true);assert.match(body.session,/^[a-f0-9]{32}$/);
            closedSessions.push(body.session);reply={closed:true};break;
          }
          default: return route.abort();
        }
        return route.fulfill({json:reply});
      }
      if (url.pathname==='/arena-render.js') {
        // Synthetic visible image corners exercise the real async client; no target world pose is sent.
        return route.fulfill({contentType:'application/javascript',body:
          `window.whugaArena={load:async()=>{},draw(){},observeMain(canvas,state,yaw,pitch){
            return {schema:'whuga-observation-v1',camera:{width:640,height:480,fx:400,fy:400,cx:319.5,cy:239.5},
              yaw,pitch:pitch-${cameraPitchOffset},diagnostics:{cameraPosition:[10,.56,10]},
              armors:window.fixtureView?[{color:'blue',number:3,type:'small',width:.135,height:.055,
                points:[[300,230],[340,230],[340,250],[300,250]]}]:[]};
          }};`});
      }
      if (bundle) return route.continue();
      if (url.pathname==='/field.png' || url.pathname==='/favicon.ico') return route.fulfill({status:204});
      const name=path.basename(url.pathname)||'index.html';
      const contentType={'.html':'text/html; charset=utf-8','.js':'application/javascript; charset=utf-8','.css':'text/css'}[path.extname(name)];
      if (!contentType) return route.abort();
      return route.fulfill({contentType,body:await fs.readFile(path.join(web,name))});
    }
    await context.route('**/*',serveFixture);
    await page.goto(origin);
    await page.locator('#join').click();
    await page.locator('#stage').getByText('比赛中').waitFor();
    const assist = page.locator('#assist-status'), menu = page.locator('#menu-layer');
    const latest = () => commands.at(-1);
    const collect = async (fn) => {
      const start=commands.length;
      await fn();
      await until(() => commands.length>=start+4, 'No new game inputs');
      return commands.slice(start);
    };
    async function change(action,key) {
      await page.locator(`button[data-bind-action="${action}"]`).click();
      await page.keyboard.press(key);
    }
    assert.deepEqual(await bindings(page),defaults);
    await page.mouse.move(610,430);
    await page.mouse.down({button:'right'}); await page.mouse.up({button:'right'});
    assert.equal(await assist.isHidden(),true);
    // Use the browser's real pointer lock, not a forged pointerlockchange event.
    await page.mouse.click(610,430);
    await page.waitForFunction(() => document.pointerLockElement===document.getElementById('scene'));
    await page.keyboard.down('r'); await page.keyboard.down('r'); await page.keyboard.up('r');
    await assist.waitFor();
    await page.waitForFunction(() => document.getElementById('assist-status').textContent.includes('等待'));
    const initial = [latest().turn,latest().pitch];
    const locked = await collect(async () => {
      await page.mouse.move(696,469,{steps:4});
      await page.mouse.down({button:'middle'}); await page.mouse.move(708,444); await page.mouse.up({button:'middle'});
      await page.mouse.down({button:'right'}); await page.mouse.move(735,393); await page.mouse.up({button:'right'});
      await page.keyboard.down('ArrowRight'); await page.keyboard.down('ArrowUp');
    });
    assert(locked.every(c => c.turn===initial[0] && c.pitch===initial[1] && !c.fire));
    await page.keyboard.up('ArrowUp'); await page.keyboard.up('ArrowRight');
    await page.evaluate(() => { window.fixtureView={yaw:.6,pitch:-.2,width:.02,height:.02}; });
    await until(() => Math.abs(latest().turn-.6)<1e-9 && Math.abs(latest().pitch+.2)<1e-9, 'Simulated async result did not take control');
    assert.match(await assist.textContent(),/预测跟随/);
    await page.evaluate(() => { window.fixtureView=null; });
    await page.waitForFunction(() => document.getElementById('assist-status').textContent.includes('等待'));
    await page.keyboard.press('r'); await assist.waitFor({state:'hidden'});
    await page.mouse.move(763,423,{steps:3});
    await until(() => Math.abs(latest().turn-.6)>.001 && Math.abs(latest().pitch+.2)>.001,'Mouse did not regain the view');
    console.log('PASS R/repeat, physical pointer lock, middle/right drag, arrows, simulated view handoff, manual look');

    await page.keyboard.press('r'); await assist.waitFor();
    await page.keyboard.press('Escape'); await menu.waitFor();
    await page.locator('#key-settings > summary').click();
    await change('assist','w'); assert.deepEqual(await bindings(page),defaults);
    await page.keyboard.press('Escape'); assert.equal(await menu.isVisible(),true);
    for (const [action,key] of [['jump','j'],['crouch','v'],['assist','b']]) await change(action,key);
    const custom=['KeyJ','KeyV','KeyB'];
    assert.deepEqual(await bindings(page),custom);
    await change('assist','j'); assert.deepEqual(await bindings(page),custom);
    await page.locator('#resume').click(); await menu.waitFor({state:'hidden'});
    await assist.waitFor();
    await page.keyboard.press('r'); assert.equal(await assist.isVisible(),true);
    await page.keyboard.press('b'); await assist.waitFor({state:'hidden'});
    assert((await collect(() => page.keyboard.press('Space'))).every(c => !c.jump));
    assert((await collect(() => page.keyboard.press('j'))).some(c => c.jump));
    player.role=4; player.lifeId++;
    await page.waitForFunction(() => document.getElementById('identity').textContent.includes('步兵 4'));
    assert((await collect(() => page.keyboard.press('c'))).every(c => !c.crouch));
    assert((await collect(() => page.keyboard.press('v'))).some(c => c.crouch));
    await page.keyboard.press('b'); await assist.waitFor();
    state.round++; await assist.waitFor({state:'hidden'});
    console.log('PASS ESC, reserved/duplicate rejection, cancel capture, rebinding all three actions, round reset');

    await page.reload(); await page.locator('#stage').getByText('比赛中').waitFor();
    assert.deepEqual(await bindings(page),custom);
    // Check another operator's actual controls on the same room URL while the first has custom ones.
    const other=await browser.newContext();
    await other.route('**/*',serveFixture);
    const independent=await other.newPage(); await independent.goto(origin);
    assert.deepEqual(await bindings(independent),defaults);
    await other.close(); await page.bringToFront();
    await page.keyboard.press('Escape'); await menu.waitFor();
    await page.locator('#key-settings > summary').click();
    await page.locator('#reset-key-bindings').click();
    assert.deepEqual(await bindings(page),defaults);
    await page.locator('#resume').click();
    // Some LAN browsers deny pointer lock. Middle-drag must still switch off and on with R.
    await page.evaluate(() => { document.getElementById('scene').requestPointerLock=()=>Promise.reject(new Error('denied by browser')); });
    await page.mouse.click(610,430);
    await page.waitForFunction(() => document.getElementById('notice').textContent.includes('中键'));
    async function middleDrag(x,y) {
      await page.mouse.down({button:'middle'}); await page.mouse.move(x,y,{steps:3}); await page.mouse.up({button:'middle'});
    }
    await collect(() => middleDrag(652,412));
    const free=[latest().turn,latest().pitch];
    assert.notEqual(free[0],player.yaw); assert.notEqual(free[1],player.pitch);
    await page.keyboard.press('r'); await assist.waitFor();
    const noDrift=await collect(() => middleDrag(620,466));
    assert(noDrift.every(c => c.turn===free[0] && c.pitch===free[1]));
    await page.keyboard.press('r'); await assist.waitFor({state:'hidden'});
    await collect(() => middleDrag(670,489));
    assert.notEqual(latest().turn,free[0]); assert.notEqual(latest().pitch,free[1]);
    assert(observations.length>0 && observations.some(o=>o.armors.length>0),'The game must use the observation API');
    assert(closedSessions.length>0,'Suspending control must release its worker session');
    assert(commands.every(c=>!c.fire),'Enabling and following a target must never generate fire input');
    assert.deepEqual(errors,[]);
    console.log('PASS reload, independent operator defaults, restore, pointer-lock denied / middle-drag, no browser errors');
  } finally { await browser.close(); }
}
main().catch(e => {console.error(e);process.exitCode=1;});
