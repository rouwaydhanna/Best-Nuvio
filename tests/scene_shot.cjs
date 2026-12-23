// The screenshot of the paused film (plugin-service/src/scene-shot.js) against a pretend
// TV: its remote-control door with TLS and WebSocket, and its own bus. The pretend TV is as
// strict as a 2025 one: it hangs up on 127.0.0.1 and on the old signed certificate.
const assert = require("assert"), crypto = require("crypto"), fs = require("fs");
const https = require("https"), os = require("os");
const [,,dir] = process.argv;
const PICTURE = Buffer.from("a picture of the film, larger than one small frame. ".repeat(4000));
const KEY = "key-from-the-tv";
const seen = {prompts:0,methods:[],loopback:0,sizes:[]};
let mode = "yes";

const server = https.createServer({key:fs.readFileSync(dir+"/key.pem"),cert:fs.readFileSync(dir+"/cert.pem")},
  (req,res) => { res.writeHead(req.url === "/shot.jpg" ? 200 : 404); res.end(req.url === "/shot.jpg" ? PICTURE : ""); });
server.on("upgrade",(req,socket) => {
  const accept = crypto.createHash("sha1").update(req.headers["sec-websocket-key"]+"258EAFA5-E914-47DA-95CA-C5AB0DC85B11").digest("base64");
  socket.write("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: "+accept+"\r\n\r\n");
  socket.on("error",() => {});
  const frame = (data,opcode=1) => {
    const head = data.length < 126 ? Buffer.from([0x80|opcode,data.length]) : Buffer.from([0x80|opcode,126,data.length>>8,data.length&255]);
    return Buffer.concat([head,data]);
  };
  const say = message => socket.write(frame(Buffer.from(JSON.stringify(message))));
  if (/127\.0\.0\.1/.test(req.socket.remoteAddress)) { seen.loopback++; socket.end(frame(Buffer.from([1008>>8,1008&255]),8)); return; }
  let buffer = Buffer.alloc(0);
  socket.on("data",chunk => {
    buffer = Buffer.concat([buffer,chunk]);
    for (;;) {
      if (buffer.length < 6) return;
      let size = buffer[1]&127, at = 2;
      assert.ok(buffer[1]&128,"a client masks what it sends");
      if (size === 126) { size = buffer.readUInt16BE(2); at = 4; }
      if (buffer.length < at+4+size) return;
      const mask = buffer.slice(at,at+4), data = Buffer.from(buffer.slice(at+4,at+4+size)).map((b,i) => b^mask[i&3]);
      const opcode = buffer[0]&15; buffer = buffer.slice(at+4+size);
      if (opcode !== 1) continue;
      const m = JSON.parse(data.toString());
      if (m.type === "register") {
        assert.ok(!m.payload.manifest.signed && !m.payload.manifest.signatures,"unsigned");
        assert.ok(!m.payload.manifest.permissions.some(p => /POWER|UPDATE|CHANNEL_|RECORD/.test(p)),"only the screen");
        if (m.payload["client-key"] === KEY) { say({type:"registered",id:m.id,payload:{"client-key":KEY}}); continue; }
        seen.prompts++;
        say({type:"response",id:m.id,payload:{pairingType:"PROMPT",returnValue:true}});
        socket.write(frame(Buffer.from("still there?"),9));
        setTimeout(() => mode === "no" ? say({type:"error",id:m.id,error:"403 User rejected pairing"})
          : say({type:"registered",id:m.id,payload:{"client-key":KEY}}),50);
      } else {
        assert.strictEqual(m.uri,"ssap://tv/executeOneShot");
        seen.methods.push(m.payload.method);
        if (m.payload.method === "VIDEO") { say({type:"error",id:m.id,error:"500 Application error"}); continue; }
        const host = mode === "elsewhere" ? "example.org" : req.headers.host.split(":")[0];
        const answer = Buffer.from(JSON.stringify({type:"response",id:m.id,payload:{returnValue:true,imageUri:"https://"+host+":"+server.address().port+"/shot.jpg"}}));
        // In two pieces, as a TV may send it.
        socket.write(Buffer.concat([Buffer.from([1,20]),answer.slice(0,20)]));
        socket.write(frame(answer.slice(20),0));
      }
    }
  });
});

const denied = {call:(uri,params,done) => done({payload:{returnValue:false,errorText:"Denied method call \"executeOneShot\" for category \"/\""}})};
const allowed = {call:(uri,params,done) => {
  if (!/com\.webos\.service\.tv\.capture/.test(uri)) { done({payload:{returnValue:false,errorText:"Service does not exist: com.webos.service.capture."}}); return; }
  fs.writeFileSync(params.path,PICTURE); done({payload:{returnValue:true}});
}};

server.listen(0,"0.0.0.0",async () => {
  try {
    const lan = Object.values(os.networkInterfaces()).flat().some(a => !a.internal && a.family === "IPv4");
    process.env.NUVIO_SSAP_PORT = String(server.address().port);
    const {sceneShot} = require("../plugin-service/src/scene-shot.js");
    const pictures = r => r.attempts.filter(a => a.jpg).map(a => a.method);
    // The TV lets the app in by itself: no question on the screen.
    let r = await sceneShot(allowed,{});
    assert.strictEqual(r.attempts[0].error,"Service does not exist: com.webos.service.capture.");
    assert.strictEqual(pictures(r).length,4);
    assert.ok(Buffer.from(r.attempts[1].jpg,"base64").equals(PICTURE));
    assert.strictEqual(seen.prompts,0);
    if (!lan) { console.log("scene-shot: ok (no network address here, remote route skipped)"); process.exit(0); }
    // It does not: the remote's door, with one question even when asked twice at once.
    let both = await Promise.all([sceneShot(denied,{}),sceneShot(denied,{})]);
    r = both[0];
    assert.strictEqual(seen.prompts,1);
    assert.strictEqual(r.clientKey,KEY);
    assert.strictEqual(r.attempts.filter(a => a.route === "inside").length,2,"refused once per name, not per method");
    assert.deepStrictEqual(pictures(r),["DISPLAY","SCREEN_WITH_SOURCE_VIDEO","SOURCE"]);
    assert.strictEqual(r.attempts[2].error,"500 Application error");
    // With the key there is no question.
    r = await sceneShot(denied,{clientKey:KEY});
    assert.strictEqual(seen.prompts,1);
    assert.strictEqual(pictures(r).length,3);
    // Nothing is fetched from anywhere but this TV.
    mode = "elsewhere";
    r = await sceneShot(denied,{clientKey:KEY});
    assert.strictEqual(pictures(r).length,0);
    assert.ok(/not on this TV/.test(r.attempts[3].error));
    // Somebody says no: one question, and the reason comes back.
    mode = "no"; seen.prompts = 0;
    r = await sceneShot(denied,{});
    assert.strictEqual(seen.prompts,1);
    assert.strictEqual(r.error,"403 User rejected pairing");
    assert.strictEqual(seen.loopback,0);
    console.log("scene-shot: ok");
    process.exit(0);
  } catch (error) { console.error(error); process.exit(1); }
});
