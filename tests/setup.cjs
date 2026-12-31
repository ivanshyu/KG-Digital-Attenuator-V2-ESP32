// Browser end of Direct provisioning. The radio and NVS are mocked.
const {chromium}=require('playwright'), assert=require('node:assert/strict');
require('node:fs').mkdirSync('build/tests',{recursive:true});
const hex=s=>Buffer.from(s).toString('hex');
(async()=>{
 const browser=await chromium.launch({executablePath:process.env.CHROME_PATH||undefined});
 try{
  const p=await browser.newPage({viewport:{width:320,height:690},isMobile:true,hasTouch:true});
  p.setDefaultTimeout(4000);
  let direct=1, scans=0, joins=0, mute=0, home=1, busy=0, phase='ready';
  let pairing=null, replacements=0;
  const errors=[], name='書房 <A & B> + %', pass='a&b=%+ guest';
  p.on('pageerror',e=>errors.push(e.message));
  await p.route('**/*',async route=>{
    const r=route.request();
    if(r.method()==='GET')return route.fulfill({path:'firmware/volume/remote.html',contentType:'text/html'});
    assert.match(r.headers()['x-volume-key'],/^[a-f0-9]{32}$/);
    assert(!r.url().includes(hex(pass)));
    let json={direct,phase,revision:1,code:110,limit:0,theme:0,presets:[120,90,60],home,mute,busy};
    if(pairing){
      if(r.postData()==='replace'){replacements++;pairing={pair:'pending',number:123456};}
      return route.fulfill({json:pairing});
    }
    if(r.postData()==='scan')json=scans++?{networks:[hex(name),hex(name)]}:{scanning:true};
    else if(r.postData()!=='status'){
      assert.equal(r.postData(),'join '+hex(name)+' '+hex(pass));
      json={joining:++joins===2};
    }
    return route.fulfill({json});
  });
  direct=0;
  await p.goto('http://volume.local/');await p.waitForSelector('#controls');
  assert(await p.isHidden('#setup'));
  direct=1;await p.goto('http://192.168.4.1/');
  await p.waitForSelector('#setup');
  assert(await p.isDisabled('#join'));
  assert.match(await p.textContent('#gate'),/Mute/);
  phase='waiting';mute=1;home=0;
  await p.getByText(/Close the menu/).waitFor();
  assert(await p.isHidden('#controls') && await p.isDisabled('#scan'));
  home=1;busy=1;await p.getByText(/Wait for relay/).waitFor();
  assert(await p.isDisabled('#join'));
  busy=0;pairing={pair:'other'};
  await p.getByText('Already paired').waitFor();
  assert(await p.isHidden('#setup') && await p.isHidden('#connect'));
  pairing.replace=1;
  await p.getByRole('button',{name:'Pair this tab instead',exact:true}).tap();
  await p.getByText('123456').waitFor();
  assert.equal(replacements,1);
  assert(await p.isHidden('#setup'));
  pairing=null;
  await p.waitForSelector('#setup');
  assert(await p.isHidden('#controls'));
  assert((await p.locator('#scan').boundingBox()).y<400);
  assert(await p.isEnabled('#join'));
  await p.screenshot({path:'build/tests/direct-setup.png'});
  await p.tap('#scan');await p.waitForSelector('#nearby');
  await p.selectOption('#nearby',name);
  assert.equal(await p.inputValue('#ssid'),name);
  assert.equal(await p.locator('#nearby option').count(),2);
  await p.fill('#password','short');await p.tap('#join');assert.equal(joins,0);
  await p.fill('#password',pass);await p.tap('#join');
  await p.waitForFunction(()=>document.querySelector('#networkNote').textContent.includes('Unable'));
  assert.equal(await p.inputValue('#password'),'');
  await p.fill('#password',pass);await p.tap('#join');await p.waitForSelector('#joining');
  await p.waitForTimeout(800);
  assert.equal(joins,2);assert(await p.isHidden('#controls'));
  assert.deepEqual(errors,[]);console.log('Direct only, scan, SSID escaping, mute gate, password clearing, save failure and transition OK');
 }finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1});
