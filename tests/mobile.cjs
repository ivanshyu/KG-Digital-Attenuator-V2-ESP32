// Run with Node and Playwright. Intercept all requests, including the local device URL.
const { chromium }=require('playwright');
const fs=require('node:fs'), assert=require('node:assert/strict');
const {spawn,execFileSync}=require('node:child_process');
const readline=require('node:readline');
fs.mkdirSync('build/tests',{recursive:true});
const bin='build/tests/remote_host';
execFileSync(process.env.CXX||'c++',['-std=c++17','-Ifirmware/common','-Ifirmware/volume','tests/remote_host.cpp','-o',bin]);
const host=spawn(bin);
const wait=[];
readline.createInterface({input:host.stdout}).on('line',s=>wait.shift()(s));
const send=s=>new Promise(done=>{wait.push(done);host.stdin.write(s+'\n');});
const delay=t=>new Promise(done=>setTimeout(done,t));
(async()=>{
 const browser=await chromium.launch({headless:true,executablePath:process.env.CHROME_PATH||undefined});
 try {
  const page=await browser.newPage({viewport:{width:390,height:844},hasTouch:true,isMobile:true});
  page.setDefaultTimeout(4800);
  const errors=[],acted=[];
  page.on('pageerror',e=>errors.push(e.message));
  let offline=false;
  await page.route('**/*',async route=>{
    const req=route.request(),url=req.url();
    if(url==='http://192.168.4.1/') return route.fulfill({path:'firmware/volume/remote.html',contentType:'text/html'});
    if(!url.endsWith('/api')||offline)return route.abort();
    const body=req.postData();
    if(body!=='status')acted.push(body);
    return route.fulfill({contentType:'application/json',body:await send(req.headers()['x-volume-key']+'|'+body)});
  });
  await page.goto('http://192.168.4.1/');
  await page.tap('#connect');
  await page.waitForFunction(()=>document.querySelector('#number').textContent==='123456');
  await send('approve');await page.waitForSelector('#controls');
  await page.tap('#mute');await delay(220);assert.equal(await page.textContent('#mode'),'Muted');
  const box=await page.locator('#mute').boundingBox();
  await page.mouse.move(box.x+20,box.y+20);await page.mouse.down();await delay(1150);await page.mouse.up();
  await delay(450);
  assert.equal(await page.textContent('#mode'),'Volume',acted.join(','));
  await page.tap('[data-d="1"]');
  await page.waitForFunction(()=>document.querySelector('#reading').textContent==='−49.5');
  await send('turn');await page.waitForFunction(()=>document.querySelector('#reading').textContent==='−50.0');
  await page.screenshot({path:'build/tests/phone.png'});
  await page.locator('#volume').focus();
  await page.keyboard.press('ArrowLeft');
  await page.waitForFunction(()=>document.querySelector('#reading').textContent==='−50.5');
  const slider=await page.locator('#volume').boundingBox();
  await page.mouse.click(slider.x+slider.width*.98,slider.y+slider.height/2);
  await page.waitForSelector('#confirm[open]');
  await page.tap('#cancel');
  assert.equal(await page.textContent('#reading'),'−50.5');
  await page.tap('[data-d="1"]');
  await page.waitForFunction(()=>document.querySelector('#reading').textContent==='−50.0');
  await page.tap('#dim');await page.waitForFunction(()=>document.querySelector('#reading').textContent==='−70.0');
  await page.tap('#dim');await page.tap('#accept');
  await page.waitForFunction(()=>document.querySelector('#reading').textContent==='−50.0');
  await page.tap('#memory button:nth-child(3)');await page.tap('#cancel');
  assert.equal(await page.textContent('#reading'),'−50.0');
  await page.tap('#memory button:nth-child(3)');await page.tap('#accept');
  await page.waitForFunction(()=>document.querySelector('#reading').textContent==='−30.0');
  await page.selectOption('#theme',{index:3});await delay(400);
  assert.equal(await page.inputValue('#theme'),'Minimal');
  await page.tap('#mute');await delay(300);
  const count=acted.length;offline=true;
  await page.waitForFunction(()=>document.querySelector('#link').textContent==='Offline');
  assert(await page.isDisabled('#mute'));
  offline=false;await page.waitForFunction(()=>document.querySelector('#link').textContent==='Connected');
  assert.equal(await page.textContent('#mode'),'Muted');
  assert.equal(acted.length,count);
  for(const width of [320,375,430,900]){
    await page.setViewportSize({width,height:700});
    assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
  }
  assert.deepEqual(errors,[]);
  console.log('Paired, physical turn synced, tap and hold, dim, preset, theme, offline recovery and widths OK');
 } finally { await browser.close(); }
})().catch(err=>{console.error(err);process.exitCode=1;}).finally(()=>host.kill());
