'use strict';
// Display-state regression only. These synthetic packets never enter a room or aim worker.
const assert=require('node:assert/strict');
const {createMetrics,cupCapture}=require('../web/match-hud.js');
let checks=0;
const equal=(a,b)=>{assert.deepEqual(a,b);checks++;};
const state=(remaining=120,scores=[600,600],extra={})=>({mode:'league',round:1,me:0,phase:'playing',remaining,scores,zones:[],structures:[],...extra});
const player=(hp=350,lifeId=1)=>({hp,lifeId});
{
 const z={home:0,owner:0,progress:[4.3,.7]};
 equal(cupCapture(z,[{kind:'outpost',home:0,team:0}],'outpost'),{team:1,seconds:.7});
 equal(cupCapture(z,[{kind:'outpost',home:0,team:1}],'outpost'),{team:0,seconds:4.3});
 equal(cupCapture(z,[],'outpost'),null);
 equal(cupCapture(z,[{kind:'base',home:0,team:0}],'outpost'),null);
 equal(cupCapture({...z,progress:[5,0]},[{kind:'outpost',home:0,team:0}],'outpost'),null);
 equal(cupCapture({...z,progress:[0,5]},[{kind:'outpost',home:0,team:0}],'outpost'),null);
}
{
 const m=createMetrics();let r;
 for(let i=0;i<=10;i++)r=m.observe(state(120-i,[600-i,600-i*2]),player(),false,i*1000);
 equal(r.trend,[-10,-20]);
 r=m.observe(state(110,[589,578]),player(),false,10100);equal(r.trend,[-11,-22]);
 for(let i=1;i<=50;i++)r=m.observe(state(110,[589,578],{paused:true}),player(),false,10100+i*100);
 equal(r.trend,[-11,-22]); // rendered pause frames must not count as extra game seconds
 r=m.observe(state(109,[588,577]),player(),false,15200);equal(r.trend,[-11,-21]);
 r=m.observe(state(107,[586,575]),player(),false,16200);equal(r.trend,[null,null]); // packet clock gap
 m.observe(state(107),player(),true,16300);equal(m.changes.size,0);
 r=m.observe(state(106,[585,574]),player(),false,16400);equal(r.trend,[null,null]);
 r=m.observe(state(120,[600,600],{round:2}),player(),false,17000);equal(r.newSession,true);equal(r.trend,[null,null]);
}
{
 const m=createMetrics();
 m.observe(state(),player(),false,0);
 m.observe(state(119,[590,600]),player(300),false,100);
 const q=m.changes.get('control-0');equal(q.before,600);equal(q.value,590);equal(m.strength(q,100),1);equal(m.strength(q,360),.5);equal(m.strength(q,620),0);
 equal(m.strength(m.changes.get('own-hp'),100),1);
 m.observe(state(119,[580,600]),player(280),false,200);equal(m.changes.get('control-0').before,600);
 m.observe(state(119,[585,600]),player(350),false,300);equal(m.strength(m.changes.get('control-0'),300),0);equal(m.strength(m.changes.get('own-hp'),300),0);
 m.observe(state(118,[570,600]),player(30,2),false,400);equal(m.strength(m.changes.get('own-hp'),400),0); // new life is not damage
 m.observe(state(117,[0,600]),player(0,2),false,600);equal(m.changes.get('control-0').value,0);equal(m.changes.get('own-hp').value,0);
 m.observe(state(117,[0,600],{phase:'ended'}),player(0,2),false,650);equal(m.strength(m.changes.get('control-0'),650),0);
}
{
 const m=createMetrics(),cup=(hp,cp,owner,armorOpen=false)=>state(100,[cp,0],{mode:'outpost',zones:[{name:'R 前哨阵地',owner,full:owner===0}],structures:[{kind:'base',home:0,hp,maxHp:10000,alive:hp>0,team:0,armorOpen}]});
 m.observe(cup(10000,0,0),player(),false,0);
 const r=m.observe(cup(9900,1,1,true),player(),false,100);
 equal(m.changes.get('base-0').before,10000);equal(m.strength(m.changes.get('points-0'),100),1);
 equal(r.events,['R 前哨阵地 · 蓝方临时控制','R 基地护甲已展开']);
 m.observe(cup(9800,2,1),player(),true,200);
 const recovered=m.observe(cup(9700,3,0),player(),false,300);equal(recovered.events,[]);equal(m.strength(m.changes.get('base-0'),300),0);
 m.reset();equal(m.changes.size,0);
}
console.log(JSON.stringify({passed:true,checks,scope:'synthetic display-state packets; no projectiles or aim inputs'}));
