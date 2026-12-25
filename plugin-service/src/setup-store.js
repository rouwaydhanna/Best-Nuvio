"use strict";

// THE COPY OF THE PERSON'S SETUP (src/backup.c) in the TV's own database, DB8. A TV in
// Developer Mode lets an app write only to its own folder, which goes when the app does. A
// kind of the database that is not "private" stays then (LG's reference, putKind), and only
// a service has a name on the bus that may own one, so the app asks this one.
//
// What arrives is sealed already (src/seal.c). It is cut into parts, because a message on the
// bus is no place for a megabyte; the parts of one copy share a number that grows, and a new
// copy only replaces the old one after it was read back whole.
const OWNER = "com.bestnuvio.app.plugin";
const KIND = OWNER + ".setup:1";
const ADDRESSES = ["luna://com.palm.db/", "luna://com.webos.service.db/"];
const PART = 48 * 1024;
const NAMES = 4;            // accounts that signed in on this TV and never signed out
const WAIT = 8000;

module.exports = function createSetupStore(service) {
  let address = null;
  let last = Promise.resolve();

  function askAt(where, method, params) {
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => reject(new Error(method + ": no answer")), WAIT);
      const done = (error, value) => { clearTimeout(timer); if (error) reject(error); else resolve(value); };
      try {
        if (typeof service.call !== "function") throw "no bus here";
        service.call(where + method, params, message => {
          const said = message && message.payload || {};
          if (said.returnValue === true) done(null, said);
          else done(new Error(method + ": " + (said.errorCode || "") + " " + String(said.errorText || "refused").slice(0, 100)));
        });
      } catch (error) { done(new Error(method + ": " + String(error && error.message || error).slice(0, 100))); }
    });
  }
  const ask = (method, params) => askAt(address, method, params);

  // Declaring the kind again changes nothing, and is how a new installation gets at it.
  async function open() {
    const kind = {id: KIND, owner: OWNER, private: false};
    let first = null;
    for (const where of address ? [address] : ADDRESSES) {
      try { await askAt(where, "putKind", kind); address = where; return; }
      catch (error) { first = first || error; }
    }
    throw first;
  }

  // Every part there is, without what is in it.
  async function parts() {
    const found = [];
    let page;
    do {
      const query = {from: KIND, select: ["_id", "name", "gen", "part", "parts"], limit: 100};
      if (page) query.page = page;
      const said = await ask("find", {query});
      found.push(...(said.results || []));
      page = said.next;
    } while (page && found.length < 1000);
    return found;
  }

  // The newest whole copy of a name, or null.
  async function newest(name, all) {
    const mine = all.filter(p => p.name === name);
    const gens = Array.from(new Set(mine.map(p => p.gen))).sort((a, b) => b - a);
    for (const gen of gens) {
      const those = mine.filter(p => p.gen === gen).sort((a, b) => a.part - b.part);
      if (those.length !== those[0].parts || those.some((p, i) => p.part !== i)) continue;
      let data = "";
      for (const p of those) {
        const got = (await ask("get", {ids: [p._id]})).results || [];
        data += got[0] && got[0].data || "";
      }
      return {gen, data};
    }
    return null;
  }

  async function erase(ids) {
    for (let i = 0; i < ids.length; i += 50) await ask("del", {ids: ids.slice(i, i + 50), purge: true});
  }

  async function save(name, data) {
    if (!data) throw new Error("nothing to keep");
    await open();
    const before = (await parts()).filter(p => p.name === name);
    const gen = before.reduce((most, p) => Math.max(most, p.gen + 1), Date.now());
    const count = Math.ceil(data.length / PART);
    try {
      for (let i = 0; i < count; i++)
        await ask("put", {objects: [{_kind: KIND, name, gen, part: i, parts: count, data: data.slice(i * PART, (i + 1) * PART)}]});
      const back = await newest(name, await parts());
      if (!back || back.gen !== gen || back.data !== data) throw new Error("put: it did not come back the same");
    } catch (error) {
      try { await erase((await parts()).filter(p => p.name === name && p.gen === gen).map(p => p._id)); } catch (e) { /* the next one tries */ }
      throw error;
    }
    await erase(before.map(p => p._id)).catch(() => {});
    return {};
  }

  async function load(name) {
    await open();
    const all = await parts();
    const names = name ? [name] : Array.from(new Set(all.sort((a, b) => b.gen - a.gen).map(p => p.name))).slice(0, NAMES);
    const copies = [];
    for (const n of names) {
      const copy = await newest(n, all);
      if (copy) copies.push({name: n, data: copy.data});
    }
    return {copies};
  }

  async function forget(name) {
    await open();
    await erase((await parts()).filter(p => p.name === name).map(p => p._id));
    return {};
  }

  // One at a time, in the order they came.
  return function answer(asked) {
    const name = asked && typeof asked.name === "string" && /^[0-9a-f]{16}$/.test(asked.name) ? asked.name : "";
    const run = () => {
      if (asked && asked.do === "load") return load(name);
      if (asked && asked.do === "save" && name && typeof asked.data === "string") return save(name, asked.data);
      if (asked && asked.do === "forget" && name) return forget(name);
      throw new Error("not understood");
    };
    const mine = last.then(run).then(said => Object.assign({ok: true}, said),
      error => ({ok: false, why: String(error && error.message || error).slice(0, 140)}));
    last = mine;
    return mine;
  };
};
