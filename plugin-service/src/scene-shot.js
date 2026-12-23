"use strict";

// A PICTURE OF WHAT IS ON THE TV RIGHT NOW, for the paused film (scene_shot.c).
//
// The app cannot photograph the film itself: LG draws it on a plane of its own,
// behind the app. The TV has a screenshot call, reached in two ways:
//
//   inside  luna://com.webos.service.capture (com.webos.service.tv.capture before
//           webOS 5). Free, but an app from outside LG may be refused.
//   remote  the same call through the TV's remote-control door (SSAP, port 3001),
//           as phone remotes do. The TV asks once whether to allow it and gives a
//           key; the app keeps that key.
//
// Newer firmware refuses two things here: the signed test certificate every old
// remote library ships, so the request below is unsigned, and connections that
// come from 127.0.0.1, so the TV is called by its address on the home network.
// The picture never leaves the TV: it goes back to the app and is not saved.
const crypto = require("crypto");
const fs = require("fs");
const http = require("http");
const https = require("https");
const os = require("os");
const tls = require("tls");
const url = require("url");

const METHODS = ["VIDEO","DISPLAY","SCREEN_WITH_SOURCE_VIDEO","SOURCE"];
const WIDTH = 960, HEIGHT = 540, MAX_PICTURE = 3*1024*1024;
const PROMPT_MS = 45000, CALL_MS = 5000;
const SOCKET_PORT = Number(process.env.NUVIO_SSAP_PORT) || 3001;
// What has to do with the screen and with what is playing. Nothing about power,
// channels, recordings, Bluetooth or updates.
const PERMISSIONS = ["TEST_OPEN","TEST_PROTECTED","TEST_SECURE","CONTROL_DISPLAY",
  "CONTROL_TV_SCREEN","READ_APP_STATUS","READ_RUNNING_APPS","READ_INSTALLED_APPS",
  "READ_SETTINGS","READ_TV_CONTENT_STATE","READ_CURRENT_CHANNEL","READ_INPUT_DEVICE_LIST"];

function short(error) { return String(error && error.message || error || "").slice(0,160); }

function ownAddresses() {
  const out = [], all = os.networkInterfaces();
  Object.keys(all).forEach(name => all[name].forEach(entry => {
    if (!entry.internal && (entry.family === "IPv4" || entry.family === 4)) out.push(entry.address);
  }));
  out.push("127.0.0.1");
  return out;
}

// ---------------------------------------------------------------- inside
function lunaCall(service, name, method, file) {
  return new Promise(resolve => {
    const timer = setTimeout(() => resolve({error:"no answer"}),CALL_MS);
    try {
      service.call("luna://"+name+"/executeOneShot",
        {path:file,method,format:"JPG",width:WIDTH,height:HEIGHT},answer => {
          clearTimeout(timer);
          const reply = answer && answer.payload || {};
          resolve(reply.returnValue ? {} : {error:short(reply.errorText || reply.errorCode || "refused")});
        });
    } catch (error) { clearTimeout(timer); resolve({error:short(error)}); }
  });
}

async function insideShots(service) {
  const attempts = [];
  if (!service || typeof service.call !== "function") return attempts;
  for (const name of ["com.webos.service.capture","com.webos.service.tv.capture"]) {
    for (const method of METHODS) {
      const file = "/tmp/roroflix-scene-"+process.pid+".jpg", began = Date.now();
      const answer = await lunaCall(service,name,method,file);
      const attempt = {route:"inside",method,ms:Date.now()-began};
      if (answer.error) attempt.error = answer.error;
      else {
        try { attempt.jpg = fs.readFileSync(file).toString("base64"); }
        catch (error) { attempt.error = "taken, but not readable: "+short(error); }
      }
      try { fs.unlinkSync(file); } catch (error) { /* the TV never wrote it */ }
      attempts.push(attempt);
      // Refused is refused for every method; a method this TV lacks is not.
      if (/denied|permission|not exist|no answer|unknown/i.test(attempt.error || "")) break;
    }
    if (attempts.some(attempt => attempt.jpg)) break;
  }
  return attempts;
}

// ---------------------------------------------------------------- remote
// The little of WebSocket that this needs: text messages, one at a time.
function openSocket(host) {
  return new Promise((resolve,reject) => {
    const options = {host,port:SOCKET_PORT,
      // The TV signs its own certificate, and it is the TV this runs on.
      rejectUnauthorized:false};
    if (parseFloat(process.versions.openssl) >= 1.1) options.ciphers = "DEFAULT:@SECLEVEL=0";
    const key = crypto.randomBytes(16).toString("base64");
    const listeners = {message:null,close:null};
    let buffer = Buffer.alloc(0), open = false, parts = [];
    const socket = tls.connect(options,() => {
      socket.write("GET / HTTP/1.1\r\nHost: "+host+":"+SOCKET_PORT+"\r\nUpgrade: websocket\r\n"+
        "Connection: Upgrade\r\nSec-WebSocket-Key: "+key+"\r\nSec-WebSocket-Version: 13\r\n\r\n");
    });
    function send(opcode,data) {
      const mask = crypto.randomBytes(4), long = data.length > 125;
      const head = Buffer.alloc(long ? 4 : 2), body = Buffer.alloc(data.length);
      head[0] = 0x80 | opcode;
      if (long) { head[1] = 0x80 | 126; head.writeUInt16BE(data.length,2); }
      else head[1] = 0x80 | data.length;
      for (let i = 0; i < data.length; i++) body[i] = data[i] ^ mask[i & 3];
      socket.write(Buffer.concat([head,mask,body]));
    }
    function closed(reason) {
      clearTimeout(timer);
      socket.destroy();
      if (!open) reject(new Error(reason));
      else if (listeners.close) { const tell = listeners.close; listeners.close = null; tell(reason); }
    }
    const timer = setTimeout(() => closed("no answer from the TV"),CALL_MS);
    const api = {
      send:message => send(1,Buffer.from(JSON.stringify(message),"utf8")),
      listen:(message,close) => { listeners.message = message; listeners.close = close; },
      end:() => { listeners.close = null; socket.destroy(); }
    };
    socket.on("error",error => closed(short(error)));
    socket.on("close",() => closed("the TV closed the connection"));
    socket.on("data",chunk => {
      buffer = Buffer.concat([buffer,chunk]);
      if (!open) {
        const end = buffer.indexOf ? buffer.indexOf("\r\n\r\n") : buffer.toString("binary").indexOf("\r\n\r\n");
        if (end < 0) return;
        const status = buffer.slice(0,end).toString("utf8").split("\r\n")[0];
        if (!/ 101 /.test(status+" ")) { closed("the TV answered "+status.slice(0,60)); return; }
        buffer = buffer.slice(end+4); open = true; clearTimeout(timer); resolve(api);
      }
      for (;;) {
        if (buffer.length < 2) return;
        let size = buffer[1] & 127, at = 2;
        if (size === 126) { if (buffer.length < 4) return; size = buffer.readUInt16BE(2); at = 4; }
        else if (size === 127) { if (buffer.length < 10) return; size = buffer.readUInt32BE(6); at = 10; }
        if (size > MAX_PICTURE) { closed("the answer is too large"); return; }
        if (buffer.length < at+size) return;
        const last = buffer[0] & 0x80, opcode = buffer[0] & 15, data = buffer.slice(at,at+size);
        buffer = buffer.slice(at+size);
        if (opcode === 8) {
          closed("the TV closed the connection"+(size >= 2 ? " ("+data.readUInt16BE(0)+")" : "")); return;
        }
        if (opcode === 9) { send(10,data); continue; }
        if (opcode > 2) continue;
        parts.push(data);
        if (!last) continue;
        const whole = Buffer.concat(parts); parts = [];
        let message = null;
        try { message = JSON.parse(whole.toString("utf8")); } catch (error) { continue; }
        if (listeners.message) listeners.message(message);
      }
    });
  });
}

// One question, its answer. `accept` picks the answer among what arrives.
function ask(socket,message,ms,accept) {
  return new Promise((resolve,reject) => {
    const timer = setTimeout(() => { socket.listen(null,null); reject(new Error("no answer")); },ms);
    socket.listen(answer => {
      if (answer.id !== message.id) return;
      if (answer.type === "error") { clearTimeout(timer); reject(new Error(answer.error || "refused")); return; }
      if (!accept(answer)) return;
      clearTimeout(timer); resolve(answer.payload || {});
    },reason => { clearTimeout(timer); reject(new Error(reason)); });
    socket.send(message);
  });
}

async function register(socket,clientKey) {
  const payload = {forcePairing:false,pairingType:"PROMPT",manifest:{manifestVersion:1,
    appVersion:"1.0",permissions:PERMISSIONS}};
  if (clientKey) payload["client-key"] = clientKey;
  const began = Date.now();
  const reply = await ask(socket,{type:"register",id:"register_0",payload},PROMPT_MS,
    answer => answer.type === "registered");
  // The question has just left the screen; give it time to fade.
  if (Date.now()-began > 1500) await new Promise(resolve => setTimeout(resolve,1200));
  return String(reply["client-key"] || clientKey || "");
}

function downloadPicture(address) {
  return new Promise((resolve,reject) => {
    const from = url.parse(address);
    // The TV answers with an address of its own, and nothing else is fetched.
    if (ownAddresses().indexOf(from.hostname) < 0) { reject(new Error("the picture is not on this TV")); return; }
    const options = {hostname:from.hostname,port:from.port,path:from.path};
    if (from.protocol === "https:") {
      options.rejectUnauthorized = false;
      if (parseFloat(process.versions.openssl) >= 1.1) options.ciphers = "DEFAULT:@SECLEVEL=0";
    }
    const request = (from.protocol === "https:" ? https : http).get(options,response => {
      const parts = []; let size = 0;
      if (response.statusCode !== 200) { request.abort(); reject(new Error("picture: HTTP "+response.statusCode)); return; }
      response.on("data",part => { size += part.length; if (size > MAX_PICTURE) request.abort(); else parts.push(part); });
      response.on("end",() => size > 0 && size <= MAX_PICTURE ? resolve(Buffer.concat(parts)) : reject(new Error("empty picture")));
    });
    request.setTimeout(CALL_MS,() => request.abort());
    request.on("error",reject);
  });
}

async function remoteShots(clientKey) {
  const out = {attempts:[],clientKey:"",error:""};
  let socket = null;
  for (const host of ownAddresses()) {
    try {
      socket = await openSocket(host);
      out.clientKey = await register(socket,clientKey);
      out.error = "";
      break;
    } catch (error) {
      const asked = !!socket;
      if (socket) socket.end();
      socket = null;
      out.error = short(error);
      // Someone said no, or nobody answered the question: asking again through
      // another address would put it on the screen twice.
      if (asked && /reject|denied|403|no answer/i.test(out.error)) break;
    }
  }
  if (!socket) return out;
  for (let i = 0; i < METHODS.length; i++) {
    const attempt = {route:"remote",method:METHODS[i]}, began = Date.now();
    try {
      const reply = await ask(socket,{type:"request",id:"shot_"+i,uri:"ssap://tv/executeOneShot",
        payload:{method:METHODS[i],format:"JPG",width:WIDTH,height:HEIGHT}},CALL_MS,
        answer => answer.type === "response");
      if (!reply.imageUri) throw new Error(reply.errorText || "no picture in the answer");
      attempt.jpg = (await downloadPicture(String(reply.imageUri))).toString("base64");
    } catch (error) { attempt.error = short(error); }
    attempt.ms = Date.now()-began;
    out.attempts.push(attempt);
    if (/closed|no such service/i.test(attempt.error || "")) break;
  }
  socket.end();
  return out;
}

async function shots(service,clientKey) {
  const attempts = await insideShots(service);
  if (attempts.some(attempt => attempt.jpg)) return {attempts,error:""};
  const remote = await remoteShots(clientKey);
  return {attempts:attempts.concat(remote.attempts),clientKey:remote.clientKey,error:remote.error};
}

// One at a time: asked again while the TV's question is on the screen, the answer is
// the same one.
let running = null;
function sceneShot(service,request) {
  if (!running) {
    const over = () => { running = null; };
    running = shots(service,String(request && request.clientKey || "").slice(0,128));
    running.then(over,over);
  }
  return running;
}

module.exports = {sceneShot};
