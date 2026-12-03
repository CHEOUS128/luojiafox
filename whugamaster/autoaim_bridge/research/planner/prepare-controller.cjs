'use strict';
const fs=require('node:fs'),path=require('node:path');
const {replaceOnce}=require('./prepare.cjs');
const source=path.resolve(__dirname,'../../../web/aim-control.js');
function generate(){
  let code=fs.readFileSync(source,'utf8').replaceAll('\r\n','\n');
  code=replaceOnce(code,'      const history=this._planHistory;',`      const sequence=output.planSequence;
      if(sequence!==undefined) {
        if(sequence?.schema!=='whuga-estimated-plan-sequence-v1'||!finite(sequence.referenceTime)||
          Math.abs(sequence.referenceTime-planningTime)>1e-9||sequence.dt!==.01||
          sequence.validUntilSeconds!==.4||!Array.isArray(sequence.samples)||sequence.samples.length!==41||
          sequence.samples.some(row=>!Array.isArray(row)||row.length!==4||row.some(v=>!finite(v))))return this.reset('invalid_sequence');
        target.sequence=sequence.samples.map(row=>row.slice());
      }
      const history=this._planHistory;`);
  code=replaceOnce(code,"          const rate=this._coast?0:this._target.rate[axis];","          let rate=this._coast?0:this._target.rate[axis];");
  code=replaceOnce(code,'          const goal=this._target[axis]+rate*extrapolation;',`          let goal=this._target[axis]+rate*extrapolation;
          const sequenceTime=Math.max(0,midpoint-this._target.receivedAt)/1000+this._target.age;
          // Same 400ms freshness policy as production. If custom controller
          // options exceed the explicit sequence horizon, retain bounded legacy
          // handling rather than extrapolating the sequence beyond its end.
          if(this._target.sequence&&!this._coast&&sequenceTime<=.4) {
            const t=clamp(sequenceTime,0,.4);
            const index=Math.min(39,Math.floor(t/.01)),u=clamp((t-index*.01)/.01,0,1),rows=this._target.sequence;
            const k=axis==='yaw'?0:1,a=rows[index][k],b=rows[index+1][k],v0=rows[index][k+2],v1=rows[index+1][k+2];
            const d=axis==='yaw'?wrap(b-a):b-a,u2=u*u,u3=u2*u;
            goal=a+(-2*u3+3*u2)*d+(u3-2*u2+u)*.01*v0+(u3-u2)*.01*v1;
            rate=clamp((-6*u2+6*u)*d/.01+(3*u2-4*u+1)*v0+(3*u2-2*u)*v1,-this.options.maxSpeed,this.options.maxSpeed);
            if(axis==='pitch')goal+=this.options.pitchOffset;
          }`);
  return code;
}
if(require.main===module){const output=path.resolve(process.argv[2]);fs.writeFileSync(output,generate());console.log(output);}
module.exports={generate};
