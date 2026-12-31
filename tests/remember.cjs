// Local application interoperability test. All requests terminate in this process.
const {chromium}=require('playwright');
const {createPublicKey,randomBytes,verify}=require('node:crypto');
const assert=require('node:assert/strict');
const path=require('node:path');
(async()=>{
  const browser=await chromium.launch({executablePath:process.env.CHROME_PATH||undefined});
  try{
    const ctx=await browser.newContext({isMobile:true,hasTouch:true,viewport:{width:390,height:840}});
    let nameHex=Buffer.from('Viewe').toString('hex');
    let owner='',pending='',approved=false,pairs=0,proofs=0,pub,nonce='';
    const rotate=()=>{nonce=randomBytes(16).toString('hex');owner='';};
    const page=await ctx.newPage();
    page.setDefaultTimeout(5000);
    await ctx.route('**/*',async route=>{
      const req=route.request();
      if(req.method()==='GET')return route.fulfill({path:path.resolve(__dirname,'../firmware/volume/remote.html'),contentType:'text/html'});
      const key=req.headers()['x-volume-key'],body=req.postData();
      assert.match(key,/^[a-f0-9]{32}$/);
      if(body.startsWith('pair ')){
        const raw=body.slice(5);
        assert.match(raw,/^04[0-9a-f]{128}$/);
        const part=i=>Buffer.from(raw.slice(i,i+64),'hex').toString('base64url');
        pub=createPublicKey({key:{kty:'EC',crv:'P-256',x:part(2),y:part(66)},format:'jwk'});
        pairs++;pending=key;
      } else if(body.startsWith('resume ')){
        assert.match(body,/^resume [0-9a-f]{32} [0-9a-f]{128}$/);
        assert(nonce && pub);
        const sig=Buffer.from(body.split(' ')[2],'hex');
        assert(verify('sha256',Buffer.from('Volume-v1|'+nonce+'|'+key),{key:pub,dsaEncoding:'ieee-p1363'},sig));
        owner=key;proofs++;nonce='';
      } else if(body.startsWith('rename ')){
        assert.equal(key,owner);
        nameHex=body.slice(7);
      } else assert.equal(body,'status');
      if(pending && approved){owner=pending;pending='';approved=false;}
      const json=owner===key?{nameHex,phase:'waiting',direct:1,home:1,revision:1,mute:1,limit:0,code:112,presets:[100,110,120],theme:0}:
        pending===key?{pair:'pending',number:123456}:{pair:owner?'other':'request',remember:1,nonce};
      return route.fulfill({json});
    });
    await page.goto('http://volume.local/');
    await page.waitForSelector('#remember');
    assert(await page.isChecked('#remember'));
    await page.tap('#connect');
    await page.getByText('123456').waitFor();
    approved=true;
    await page.waitForSelector('#setup');
    await page.tap('#rename');
    await page.fill('#nameInput','客'.repeat(11));
    await page.tap('#nameSave');
    assert(await page.isVisible('#nameHint.error'));
    await page.fill('#nameInput',' 客廳 300B ');
    await page.tap('#nameSave');
    await page.waitForSelector('#nameDialog',{state:'hidden'});
    assert.equal(Buffer.from(nameHex,'hex').toString(),'客廳 300B');
    rotate();
    await page.waitForTimeout(1300);
    assert.equal(proofs,1);
    await page.close();
    rotate();
    const reopened=await ctx.newPage();
    reopened.setDefaultTimeout(5000);
    await reopened.goto('http://volume.local/');
    await reopened.waitForSelector('#setup');
    assert.equal(await reopened.textContent('#machineName'),'客廳 300B');
    assert.equal(proofs,2);
    assert.equal(pairs,1);
    owner='';
    await reopened.waitForSelector('#remember');
    assert(await reopened.isHidden('#setup'));
    console.log('One enrollment, two independently verified Wi-Fi resumes, revoke and no replayed controls OK');
  }finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1});
