"use strict";
const test=require("node:test");
const assert=require("node:assert/strict");
const fs=require("node:fs");
const os=require("node:os");
const path=require("node:path");
const {createLanWebServer}=require("../server/lan_web_server");
test("LAN web server serves index and static assets with no-store headers",async()=>{
  const root=fs.mkdtempSync(path.join(os.tmpdir(),"ckb-web-"));
  fs.writeFileSync(path.join(root,"index.html"),"<h1>CKB</h1>");
  fs.writeFileSync(path.join(root,"app.js"),"window.CKB = {};");
  const app=createLanWebServer({root,host:"127.0.0.1",port:0});
  try{
    const address=await app.listen();
    const response=await fetch("http://127.0.0.1:"+address.port+"/");
    assert.equal(response.status,200);
    assert.match(response.headers.get("content-type"),/text\/html/);
    assert.equal(response.headers.get("cache-control"),"no-store");
    assert.equal(await response.text(),"<h1>CKB</h1>");
    const asset=await fetch("http://127.0.0.1:"+address.port+"/app.js");
    assert.equal(asset.status,200);
    assert.match(asset.headers.get("content-type"),/javascript/);
    assert.equal(await asset.text(),"window.CKB = {};");
  }finally{await app.close();fs.rmSync(root,{recursive:true,force:true});}
});
test("LAN web server rejects unsupported methods and missing files",async()=>{
  const root=fs.mkdtempSync(path.join(os.tmpdir(),"ckb-web-"));
  const app=createLanWebServer({root,host:"127.0.0.1",port:0});
  try{
    const address=await app.listen();
    const method=await fetch("http://127.0.0.1:"+address.port+"/",{method:"POST"});
    assert.equal(method.status,405);
    const missing=await fetch("http://127.0.0.1:"+address.port+"/missing.js");
    assert.equal(missing.status,404);
  }finally{await app.close();fs.rmSync(root,{recursive:true,force:true});}
});
