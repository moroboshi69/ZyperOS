/* SPDX-License-Identifier: GPL-3.0-only */
/* node tools/zypernet/n64-pad-check.js */
'use strict';
const assert = require('node:assert/strict');
const pad = require('../../res/web/play/n64.js');
const bit = pad.BIT;
assert.equal(Object.values(bit).reduce((m,b) => m|b, 0), 0xfdfb);
assert.deepEqual([...pad.packet(0xffff, -32767, 32767)], [74,251,253,1,128,255,127]);
assert.deepEqual([...pad.packet(0, 0, 0)], [74,0,0,0,0,0,0]);
assert.deepEqual(pad.axes(0.01, -0.01, 0.12), [0,0]);
assert.deepEqual(pad.axes(NaN, 1, 0.12), [0,0]);
assert.deepEqual(pad.axes(-1, 1, 0.12), [-23170,23170]);
assert.deepEqual(pad.axes(0.56, 0, 0.12), [16384,0]);
const key = key => pad.keyBit({key});
for (const [input, id] of Object.entries({ x:'a',z:'b',' ':'z',q:'l',e:'r',i:'cu',j:'cl',k:'cd',l:'cr',
	Enter:'start',ArrowLeft:'left',ArrowRight:'right',ArrowUp:'up',ArrowDown:'down' }))
	assert.equal(key(input), bit[id], input);
assert.deepEqual(pad.keyboard(key('w')|key('a')), [-23170,-23170]);
assert.deepEqual(pad.keyboard(key('d')|key('a')), [0,0]);
assert.deepEqual(pad.keyboard(key('s')|key('Shift')), [0,11468]);
assert.equal(pad.keyBit({key:'ы',code:'KeyS'}), key('s'));
const controller = {mapping:'standard',axes:[.56,0,-1,-1],buttons:Array.from({length:17},()=>({pressed:false}))};
for (const index of [0,2,4,5,6,9,13]) controller.buttons[index].pressed=true;
assert.deepEqual(pad.gamepad(controller), {
	bits:bit.a|bit.b|bit.l|bit.r|bit.z|bit.start|bit.down|bit.cu|bit.cl, stick:[16384,0],
});
controller.connected=false;
assert.deepEqual(pad.gamepad(controller), {bits:0,stick:[0,0]});

let cases=0;
for (const [w,h] of [[320,568],[568,320],[360,740],[740,360],[390,844],[844,390],[667,375],[1280,800],[1024,768]]) {
	for (const display of ['standard','overlay','screen']) for (const inset of [
		{left:0,right:0,top:0,bottom:0}, {left:26,right:26,top:12,bottom:17},
	]) for (const picture of [{w:320,h:240},{w:512,h:384},{w:640,h:480},{w:400,h:240}]) {
		const L=pad.layout(w,h,{inset,display,picture});
		const fingers=pad.pad(()=>L);
		const at=({cx,cy})=>({x:cx,y:cy});
		assert(Math.abs(L.pic.w/L.pic.h-picture.w/picture.h)<1e-8);
		for (const name of ['stick','dpad', ...pad.buttons.map(k=>k.id)]) {
			const c=L[name];
			assert(c.x>=inset.left-1e-6 && c.y>=L.bar.y+L.bar.h-1e-6 && c.x+c.w<=w-inset.right+1e-6 && c.y+c.h<=h-inset.bottom+1e-6, name);
			if (display==='standard')
				assert(c.x+c.w<=L.pic.x || c.x>=L.pic.x+L.pic.w || c.y>=L.pic.y+L.pic.h, name);
			assert.equal(pad.land(L,at(c)).place, display==='screen' ? null : name);
		}
		if (display!=='screen') {
			fingers.down(1,at(L.stick));
			assert.deepEqual(fingers.stick(),[0,0]);
			fingers.move(1,{x:-w,y:L.stick.cy});
			assert.deepEqual(fingers.stick(),[-32767,0]);
			fingers.down(2,at(L.z));
			fingers.down(3,at(L.a));
			fingers.down(4,at(L.cd));
			assert.equal(fingers.mask(),bit.z|bit.a|bit.cd);
			fingers.move(4,at(L.cl));
			assert.equal(fingers.mask(),bit.z|bit.a|bit.cl);
			fingers.up(1);
			assert.equal(fingers.stick(),null);
			fingers.clear();
			assert.equal(fingers.mask(),0);
		}
		cases++;
	}
}
console.log('N64 controls: '+cases+' layouts, digital inputs, analog ranges and packet format passed');
