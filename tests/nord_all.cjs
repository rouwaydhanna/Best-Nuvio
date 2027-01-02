// The plugin service with a way through the app: see nord_all.c.
const assert = require("assert"), http = require("http"), dns = require("dns");
dns.lookup = () => { throw new Error("it asked for a name by itself"); };
const {internalFetch, streams} = require("../plugin-service/src/index.js");
(async () => {
  await streams({repositories:[], tmdbId:"1", mediaType:"movie", through:process.env.THROUGH});
  const get = await internalFetch({url:process.env.WORLD+"/hello", method:"GET", timeoutMs:5000});
  assert.strictEqual(get.body, "hello"); assert.strictEqual(get.status, 200); assert.ok(get.ok && !get.truncated);
  const post = await internalFetch({url:process.env.WORLD+"/echo", method:"POST", headers:{"X-Mine":"b"}, body:"a=\u00e5\n\nc", timeoutMs:5000});
  assert.strictEqual(post.body, "POST|b|a=\u00e5\n\nc"); assert.strictEqual(post.headers["x-answer"], "yes");
  const away = await internalFetch({url:process.env.WORLD+"/away", maxResponseBytes:1000, timeoutMs:5000});
  assert.strictEqual(away.url, process.env.WORLD+"/film"); assert.ok(away.truncated);
  const none = await internalFetch({url:process.env.WORLD+"/none", timeoutMs:5000});
  assert.strictEqual(none.status, 404); assert.ok(!none.ok);
})().then(() => process.exit(0), error => { console.error(error); process.exit(1); });
