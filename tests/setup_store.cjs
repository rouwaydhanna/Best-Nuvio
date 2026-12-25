// The app's service keeping the copy of the setup in the TV's database: see
// plugin-service/src/setup-store.js, and tests/webos for the pretend TV.
const assert = require("assert"), fs = require("fs"), http = require("http");
const FILE = process.env.DB8_FILE, PORT = 28562;
process.env.NUVIO_PLUGIN_PORT = PORT; process.env.NUVIO_PLUGIN_FETCH_PORT = 28563;
const Service = require("webos-service");
const mode = m => fs.writeFileSync(FILE + ".mode", m);
const db = () => JSON.parse(fs.readFileSync(FILE, "utf8"));
const objects = () => Object.values(db().objects);
const A = "aaaaaaaaaaaaaaaa", B = "bbbbbbbbbbbbbbbb";
const text = (n, c) => { let s = ""; while (s.length < n) s += c + s.length.toString(36); return s.slice(0, n); };

const post = (body, type = "application/json") => new Promise((resolve, reject) => {
  const req = http.request({host: "127.0.0.1", port: PORT, path: "/setup", method: "POST", headers: {"Content-Type": type}}, res => {
    let t = ""; res.on("data", c => t += c); res.on("end", () => resolve(res.statusCode === 200 ? JSON.parse(t) : res.statusCode));
  });
  req.on("error", reject); req.end(typeof body === "string" ? body : JSON.stringify(body));
});

(async () => {
  const createSetupStore = require("../plugin-service/src/setup-store.js");
  require("../plugin-service/src/index.js").start();
  await new Promise(r => setTimeout(r, 100));

  // Nothing yet; then a copy of several parts, which comes back the same, and only its own.
  assert.deepStrictEqual(await post({do: "load"}), {ok: true, copies: []});
  const big = text(200000, "x"), small = text(70, "y");
  assert.deepStrictEqual(await post({do: "save", name: A, data: big}), {ok: true});
  assert.deepStrictEqual(await post({do: "save", name: B, data: small}), {ok: true});
  assert.strictEqual(objects().length, 6);
  assert.deepStrictEqual(await post({do: "load", name: A}), {ok: true, copies: [{name: A, data: big}]});
  assert.deepStrictEqual((await post({do: "load"})).copies.map(c => c.name).sort(), [A, B]);
  // The kind must stay when the app is deleted.
  assert.deepStrictEqual(Object.values(db().kinds), [{owner: "com.bestnuvio.app.plugin", private: false}]);

  // A new one takes the place of the old one, and leaves the other's alone.
  const again = text(60000, "z");
  await post({do: "save", name: A, data: again});
  assert.strictEqual(objects().length, 3);
  assert.strictEqual((await post({do: "load", name: A})).copies[0].data, again);

  // The power went while a newer one was written: the last whole one counts.
  { const d = db(); d.objects["++z"] = {_id: "++z", _kind: "com.bestnuvio.app.plugin.setup:1", name: A, gen: Date.now() + 9e6, part: 0, parts: 2, data: "half"};
    fs.writeFileSync(FILE, JSON.stringify(d)); }
  assert.strictEqual((await post({do: "load", name: A})).copies[0].data, again);
  await post({do: "save", name: A, data: small});
  assert.strictEqual((await post({do: "load", name: A})).copies[0].data, small);
  assert.strictEqual(objects().length, 2);

  // No room for the new one: said in the TV's words, and the old one is still there.
  process.env.DB8_QUOTA = "2000";
  assert.deepStrictEqual(await post({do: "save", name: A, data: again}), {ok: false, why: "put: -3962 db: quota exceeded"});
  delete process.env.DB8_QUOTA;
  assert.strictEqual((await post({do: "load", name: A})).copies[0].data, small);

  // Signing out: that one goes, the other stays.
  assert.deepStrictEqual(await post({do: "forget", name: A}), {ok: true});
  assert.deepStrictEqual((await post({do: "load"})).copies, [{name: B, data: small}]);

  // Several at once are answered one after the other.
  await Promise.all([1, 2, 3].map(i => post({do: "save", name: A, data: text(60000, String(i))})));
  assert.strictEqual(objects().filter(o => o.name === A).length, 2);

  // Not for a web page in the TV's browser, nor for anything else that is not a copy.
  assert.strictEqual(await post({do: "load"}, "text/plain"), 403);
  assert.strictEqual((await post({do: "save", name: "../x", data: "a"})).ok, false);
  assert.strictEqual((await post({do: "save", name: A, data: ""})).ok, false);
  assert.strictEqual(await post("{half"), 400);

  // The service stays awake while it answers, and may sleep afterwards.
  await new Promise(r => setTimeout(r, 50));
  assert.strictEqual(Service.last.alive, 0);
  const slow = post({do: "save", name: A, data: big});
  await new Promise(r => setTimeout(r, 4));
  assert.strictEqual(Service.last.alive, 1);
  await slow; await new Promise(r => setTimeout(r, 50));
  assert.strictEqual(Service.last.alive, 0);

  // A TV with the database at its newer address, one that refuses, and none at all.
  const other = () => createSetupStore(new Service("com.bestnuvio.app.plugin"));
  mode("alias"); assert.strictEqual((await other()({do: "load", name: B})).copies.length, 1);
  mode("refuse"); assert.deepStrictEqual(await other()({do: "load"}), {ok: false, why: "putKind: -1 Not permitted to send to com.palm.db."});
  assert.match((await createSetupStore({register() {}})({do: "load"})).why, /no bus here/);
  mode(""); assert.match((await createSetupStore(new Service("com.other.app"))({do: "load"})).why, /-3981/);
  console.log("setup_store: ok");
  process.exit(0);
})().catch(error => { console.error(error); process.exit(1); });
