// Opens the OBS pages in Chromium over a picture, like a Browser source over video. Usage: node web_test.js bg.png out.png
const {chromium}=require('playwright'),fs=require('fs'),bg=fs.readFileSync(process.argv[2]).toString('base64');
(async()=>{const b=await chromium.launch();const p=await b.newPage({viewport:{width:1000,height:1080}});
 const u='http://127.0.0.1:6162';let n=0;p.on('response',r=>{if(r.url().includes('/frame')&&r.status()===200)n++});
 await p.setContent(`<body style="margin:0;background:url(data:image/png;base64,${bg}) 0 0/cover"><style>iframe{border:0;position:absolute}</style>
 <iframe src="${u}/" style="left:20px;top:10px;width:820px;height:526px"></iframe><iframe src="${u}/screen" style="left:20px;top:560px;width:800px;height:480px"></iframe>`);
 await p.waitForTimeout(1500);n=0;await p.waitForTimeout(8000);console.log('new pictures per second and page',(n/2/8).toFixed(2));
 await p.screenshot({path:process.argv[3]});await b.close()})();
