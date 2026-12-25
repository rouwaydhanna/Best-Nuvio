"use strict";
// A pretend webOS for the app's service (NODE_PATH=tests/webos): the bus module, with the
// TV's database behind it. It follows what LG writes about DB8: only the owner of a kind may
// use it, an unknown kind is an error, a kind that is not private outlives the app, `find`
// gives pages, and there is a quota. What it holds is in the file DB8_FILE, with
//   DB8_MODE = "" | "alias" (only the newer address exists) | "refuse" | "silent"
//   DB8_QUOTA = bytes, all objects together
const fs = require("fs");
const FILE = process.env.DB8_FILE;
const read = () => { try { return JSON.parse(fs.readFileSync(FILE,"utf8")); } catch (e) { return {kinds: {}, objects: {}, n: 1}; } };
const mode = () => { try { return fs.readFileSync(FILE + ".mode","utf8").trim(); } catch (e) { return process.env.DB8_MODE || ""; } };
const no = (errorCode, errorText) => ({returnValue: false, errorCode, errorText});

const methods = {
  putKind(db, who, p) {
    if (p.owner !== who) return no(-3981, "db: invalid owner for kind");
    if (!/:\d+$/.test(p.id)) return no(-3970, "db: kind has no version");
    db.kinds[p.id] = {owner: who, private: !!p.private};
  },
  put(db, who, p) {
    const results = [];
    for (const o of p.objects) {
      const kind = db.kinds[o._kind];
      if (!kind) return no(-3970, "db: kind not registered: '" + o._kind + "'");
      if (kind.owner !== who) return no(-3963, "db: permission denied");
      const id = o._id || "++" + (db.n++).toString(36);
      db.objects[id] = Object.assign({}, o, {_id: id, _rev: db.n++});
      results.push({id, rev: db.objects[id]._rev});
    }
    if (JSON.stringify(db.objects).length > Number(process.env.DB8_QUOTA || 1e9)) return no(-3962, "db: quota exceeded");
    return {results};
  },
  find(db, who, p) {
    const kind = db.kinds[p.query.from];
    if (!kind) return no(-3970, "db: kind not registered: '" + p.query.from + "'");
    if (kind.owner !== who) return no(-3963, "db: permission denied");
    if (p.query.limit > 500) return no(-3991, "db: limit too big");
    const all = Object.keys(db.objects).sort().map(id => db.objects[id]).filter(o => o._kind === p.query.from);
    const from = Number(p.query.page || 0), some = all.slice(from, from + Math.min(p.query.limit || 500, 3));   // small pages
    const pick = o => p.query.select ? p.query.select.reduce((r, k) => { if (k in o) r[k] = o[k]; return r; }, {}) : o;
    const said = {results: some.map(pick)};
    if (from + some.length < all.length) said.next = String(from + some.length);
    return said;
  },
  get: (db, who, p) => ({results: p.ids.map(id => db.objects[id]).filter(Boolean)}),
  del(db, who, p) { for (const id of p.ids) delete db.objects[id]; return {results: p.ids.map(id => ({id}))}; }
};

module.exports = class Service {
  constructor(id) {
    this.id = id; this.alive = 0;
    this.activityManager = {
      create: (name, done) => setImmediate(() => { this.alive++; done({name}); }),
      complete: (activity, done) => { this.alive--; if (done) setImmediate(done); }
    };
    Service.last = this;
  }
  register() {}
  call(uri, params, answer) {
    const m = /^luna:\/\/([\w.]+)\/(\w+)$/.exec(uri), how = mode();
    if (JSON.stringify(params).length > 100000) throw "message too long for the bus";
    if (how === "silent") return;
    const reply = payload => setImmediate(() => answer({payload: Object.assign({returnValue: true}, payload)}));
    if (m[1] !== (how === "alias" ? "com.webos.service.db" : "com.palm.db")) return reply(no(-1, "Service does not exist: " + m[1] + "."));
    if (how === "refuse") return reply(no(-1, "Not permitted to send to " + m[1] + "."));
    const db = read(), said = methods[m[2]](db, this.id, params) || {};
    if (said.returnValue !== false) fs.writeFileSync(FILE, JSON.stringify(db));
    reply(said);
  }
};
