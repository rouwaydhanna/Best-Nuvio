// FAKE XMLHttpRequest for tests/texgif-tizen.sh (Node). Serves the file from
// NV_TEXGIF_GIF for URLs with "gif" and the one from NV_TEXGIF_JPG for the rest,
// and COUNTS the requests: it is the count that the test compares. Only what
// nv_http (src/net.c) uses: open/overrideMimeType/setRequestHeader/send, status,
// responseURL, getResponseHeader and responseText in latin-1 (the x-user-defined
// trick).
if (typeof XMLHttpRequest === 'undefined' && typeof require === 'function') {
  var nvFs = require('fs');
  globalThis.nvXhrN = globalThis.nvXhrN || 0;
  globalThis.XMLHttpRequest = function () {};
  XMLHttpRequest.prototype.open = function (m, u) { this.u = u; };
  XMLHttpRequest.prototype.overrideMimeType = function () {};
  XMLHttpRequest.prototype.setRequestHeader = function () {};
  XMLHttpRequest.prototype.getResponseHeader = function () { return null; };
  XMLHttpRequest.prototype.send = function () {
    var file = this.u.indexOf('gif') >= 0 ? process.env.NV_TEXGIF_GIF : process.env.NV_TEXGIF_JPG;
    globalThis.nvXhrN++;
    this.status = 200;
    this.responseURL = this.u;
    this.responseText = nvFs.readFileSync(file).toString('latin1');
  };
}
