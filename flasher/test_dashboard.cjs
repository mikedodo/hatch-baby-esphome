// Run with node flasher/test_dashboard.cjs. No browser or device; python3 (or $PYTHON) supplies the server's own
// reading of model and firmware, so the page is checked against what the server really says.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const {execFileSync} = require('node:child_process');

class FakeElement {
  constructor(tag) {
    Object.assign(this, {tag, value: '', files: [], checked: false, hidden: false, disabled: false, textContent: '',
      className: '', dataset: {}, options: [], children: [], attrs: {}, style: {}});
  }
  addEventListener(type, fn) { this['on_' + type] = fn; }
  append(...kids) { this.children.push(...kids); }
  replaceChildren(...kids) { this.children = kids; }
  setAttribute(key, value) { this.attrs[key] = value; }
  contains() { return false; }
  focus() {}
  get text() { return [this.textContent, ...this.children.map(c => typeof c === 'string' ? c : c.text)].join(' '); }
}
const elements = new Map();
const element = id => { if (!elements.has(id)) elements.set(id, new FakeElement('#' + id)); return elements.get(id); };
let confirms = [];
let source = fs.readFileSync(__dirname + '/dashboard.html', 'utf8').split('<script>')[1].split('</script>')[0];
source = source.replace(/updateControls\(\);\s*poll\(\);\s*$/, '');
const context = vm.createContext({console, Intl, Date, JSON, Math, Number, String, Object, Array, Boolean, encodeURIComponent,
  document: {getElementById: element, createElement: tag => new FakeElement(tag), activeElement: null,
    querySelectorAll: () => [element('copy-mac'), element('copy-ap')]},
  window: {addEventListener() {}, confirm(text) { confirms.push(text); return true; }},
  navigator: {}, Option: function (text, value) { this.text = text; this.value = value; },
  setTimeout() {}, fetch: async () => { throw Error('Unexpected request'); }});
vm.runInContext(source, context);
const run = code => vm.runInContext(code, context);

// The server's own description of each reading (stock_protocol.describe).
const readings = JSON.parse(execFileSync(process.env.PYTHON || 'python3', ['-c', `
import json; from stock_protocol import describe
cases = [("RIOT Plus","7.1.345"),("RIOT Plus","7.1.503"),("RIOT Plus","7.1.650"),("RIOT","7.1.650"),("RIOT Plus","7.1.660"),("Rest Baby","11.1.345"),("Rest Baby","11.1.650"),("Rest Baby","11.1.660"),("Other","7.1.650")]
print(json.dumps({m+" "+f: {"model":m,"firmware":f,"hardware":"8.0.2",**describe(m,f)} for m,f in cases}))`], {cwd: __dirname}));

function serverState(extra) {
  return Object.assign({firmware_image_safety: 1, busy: false, advertise: '192.168.1.23', port: 8000,
    devices: [{address: '24:DC:C3:12:34:58', name: 'RIOT Plus123458', wsup_service: true, rssi: -50},
              {address: 'AA:BB:CC:DD:EE:FF', name: 'Other', wsup_service: false}],
    images: {esphome: {filename: '/x/hatch-rest.ota.bin', sha256: 'abc', bytes: 1924112}}, events: [], transfer: {sent: 0, total: 0}}, extra);
}
function show(reading, extra) {
  context.__status = serverState(Object.assign({device_info: Object.assign({address: '24:DC:C3:12:34:58'}, reading)}, extra));
  run(`status = __status; online = true; selected = '24:DC:C3:12:34:58'; byId('update-protocol').value = 'auto'; step = 2; updateControls();`);
}
const title = node => node.children[0]?.textContent;

(async () => {
  // Verdicts, from the server's readings.
  const expected = {
    'RIOT Plus 7.1.345': [/^Its stock firmware is too old for the install$/, true],
    'RIOT Plus 7.1.503': [/^Ready to install \(route state\.rF\)$/, false],
    'RIOT Plus 7.1.650': [/^Ready to install \(route WSUP\)$/, false],
    'RIOT 7.1.650': [/^Ready to install \(route WSUP\)$/, false],
    'RIOT Plus 7.1.660': [/^Unknown version: you can try \(route WSUP\)$/, false],
    'Rest Baby 11.1.345': [/^Its stock firmware is too old for the install$/, true],
    'Rest Baby 11.1.650': [/^Ready to install \(route WSUP\)$/, false],
    'Rest Baby 11.1.660': [/^Unknown version: you can try \(route WSUP\)$/, false],
    'Other 7.1.650': [/^Not a Rest or Rest\+ \(2nd gen\)$/, true],
  };
  for (const [key, [pattern, blocked]] of Object.entries(expected)) {
    show(readings[key]);
    assert.match(title(element('verdict')), pattern, key);
    assert.equal(element('next').disabled, blocked, key + ': Next');
    assert.equal(element('r-firmware').textContent, readings[key].firmware);
  }
  show(readings['RIOT Plus 7.1.660']);
  assert.match(element('verdict').text, /Report how it went/);
  assert.equal(element('verdict').children[2].children[0].href, 'https://github.com/redi2001/hatch-rest-esphome/issues/new/choose');
  // Another Hatch model: nothing to install, and a link that reports what the Find step read (never the address).
  show(readings['Other 7.1.650']);
  assert.match(element('verdict').text, /Report this model/);
  const report = element('verdict').children.map(c => c.children && c.children[0] && c.children[0].href).find(Boolean);
  assert.ok(report.startsWith('https://github.com/redi2001/hatch-rest-esphome/issues/new?title='), report);
  const said = decodeURIComponent(report);
  assert.match(said, /Model it reports: Other/); assert.match(said, /Stock firmware: 7\.1\.650/); assert.match(said, /Nothing was installed/);
  assert.doesNotMatch(said, /([0-9A-F]{2}:){5}[0-9A-F]{2}/i);
  show(readings['RIOT Plus 7.1.650']);
  assert.equal(element('r-model').textContent, 'Hatch Rest+ (2nd gen)');
  assert.equal(element('r-picture').dataset.drawing, 'rest-plus');
  const picture = run(`PICTURES`);
  assert.equal(element('r-picture').src, picture['rest-plus']);
  assert.match(picture['rest-plus'], /^data:image\/jpeg;base64,\/9j\//, 'the page carries its own pictures');
  assert.equal(element('r-picture').hidden, false);
  show(readings['RIOT 7.1.650']);
  assert.equal(element('r-model').textContent, 'Hatch Rest (2nd gen)');
  assert.equal(element('r-picture').dataset.drawing, 'rest');
  assert.equal(element('r-picture').src, picture['rest']);
  assert.notEqual(picture['rest'], picture['rest-plus']);
  show(readings['Rest Baby 11.1.650']);
  assert.equal(element('r-model').textContent, 'Hatch Rest Baby');
  assert.equal(element('r-picture').dataset.drawing, 'unknown');
  assert.equal(element('r-picture').hidden, true);
  show(readings['Other 7.1.650']);
  assert.equal(element('r-picture').dataset.drawing, 'unknown');
  assert.equal(element('r-picture').hidden, true, 'no picture for a model it does not know');
  // Too old: the verdict says what to do and has its own Scan again.
  show(readings['RIOT Plus 7.1.345']);
  assert.match(element('verdict').text, /open the app, add the Hatch, let it update \(it can take 10 minutes\), then hold the two-arrows button and Scan again/);
  const again = element('verdict').children.find(c => c.tag === 'button');
  assert.equal(again.textContent, 'Scan again');
  assert.equal(element('reading').hidden, false);
  assert.equal(element('r-firmware').textContent, '7.1.345');

  // Step 2 says what it is doing while it works, and what went wrong.
  const stage = (extra, action) => {
    context.__status = serverState(Object.assign({device_info: null}, extra));
    run(`status = __status; online = true; selected = '24:DC:C3:12:34:58'; lastAction = ${JSON.stringify(action)}; step = 2; updateControls();`);
    return element('find-status').hidden ? null : [element('find-status').className.trim(), element('find-status').textContent];
  };
  assert.deepEqual(stage({busy: true, operation: 'Scanning'}, '/api/scan'), ['stage working', 'Looking for Hatches nearby… (15 s)']);
  assert.deepEqual(stage({busy: true, operation: 'Connecting to selected device'}, '/api/probe'), ['stage working', 'Connecting to RIOT Plus123458…']);
  assert.equal(element('reading').hidden, true, 'no result card before the reading');
  assert.deepEqual(stage({busy: true, operation: 'Reading its model and firmware'}, '/api/probe'), ['stage working', 'Reading its model and firmware…']);
  assert.deepEqual(stage({error: 'Device not found'}, '/api/probe'), ['stage bad', 'Could not connect: is it still in pairing mode? Hold the two-arrows button again.']);
  assert.equal(element('error').hidden, true, 'the error is said once, in the step');
  assert.deepEqual(stage({error: 'Bluetooth is off'}, '/api/scan'), ['stage bad', 'Scan did not work: Bluetooth is off']);
  assert.equal(stage({}, '/api/probe'), null);
  run(`lastAction = '';`);

  // Step 1: what the flasher checked, what is left to do, and problems, each with its own word.
  const lines = extra => {
    context.__status = serverState(extra);
    run(`status = __status; online = true; step = 1; updateControls();`);
    return element('checks').children.map(li => [li.className, li.children[0].textContent, li.children[1].textContent, li.children[2]?.textContent || '']);
  };
  const fine = {checks: {running: false, bluetooth: {state: 'ok', text: '', earlier: false}, address: {state: 'ok', address: '192.168.1.23', text: ''}}};
  assert.deepEqual(lines(fine), [
    ['ok', 'Bluetooth is on.', 'Checked', ''],
    ['ok', "Your computer's address: 192.168.1.23", 'Checked', ''],
    ['ok', 'Firmware: hatch-rest.ota.bin (1.9 MB)', 'Checked', ''],
    ['todo', 'The Hatch will join the same Wi-Fi as this computer, and can reach it on TCP 8000.', 'To do', 'If the firewall asks, allow the flasher on private networks.'],
    ['todo', 'The Hatch is plugged in and close by.', 'To do', 'Checked in the next step.'],
    ['todo', "It runs Hatch's own firmware, 7.1.503 or newer.", 'To do', 'The next step reads it.']]);
  assert.equal(element('next').textContent, 'Start');
  assert.equal(element('next').className, 'primary');
  assert.equal(element('next').disabled, false);
  assert.equal(element('check-again').disabled, false);
  const bad = lines({images: {}, checks: {running: false,
    bluetooth: {state: 'problem', text: 'Bluetooth is off: turn it on in Windows Settings, Bluetooth.', earlier: false},
    address: {state: 'problem', address: '192.168.1.23', text: '192.168.1.23 is not an address of this computer.'}}});
  assert.deepEqual(bad[0], ['problem', 'Bluetooth', 'Problem', 'Bluetooth is off: turn it on in Windows Settings, Bluetooth.']);
  assert.deepEqual(bad[1], ['problem', "Your computer's address: 192.168.1.23", 'Problem', '192.168.1.23 is not an address of this computer.']);
  assert.deepEqual(bad[2], ['problem', 'No firmware loaded', 'Problem', 'Start the flasher with the firmware file, or load one under Advanced.']);
  assert.equal(element('next').textContent, 'Continue anyway');
  assert.equal(element('next').className, '', 'secondary style');
  assert.equal(element('next').disabled, false);
  const checking = lines({checks: {running: true, bluetooth: {state: 'unchecked', text: '', earlier: false}, address: {state: 'unchecked', address: '192.168.1.23', text: ''}}});
  assert.deepEqual(checking.slice(0, 2).map(l => [l[0], l[2]]), [['checking', 'Checking'], ['checking', 'Checking']]);
  assert.equal(element('check-again').disabled, true, 'not while a check runs');
  assert.equal(element('next').textContent, 'Start');
  const earlier = lines({checks: {...fine.checks, bluetooth: {state: 'ok', text: '', earlier: true}}});
  assert.equal(earlier[0][2], 'Checked earlier');
  const old = lines({});                           // a server without checks: nothing claimed as checked
  assert.deepEqual(old.slice(0, 2).map(l => l[0]), ['todo', 'todo']);
  assert.equal(element('check-again').disabled, true);


  // The Wi-Fi address shown is the Bluetooth address minus 2, with the borrow; on a Mac, the name's end minus 2.
  const mac = (a, n) => run(`wifiAddress(${JSON.stringify(a)}, ${JSON.stringify(n)})`);
  assert.equal(mac('24:DC:C3:12:34:58').full, '24:DC:C3:12:34:56');
  assert.equal(mac('aa:bb:cc:00:01:01').full, 'AA:BB:CC:00:00:FF');
  assert.equal(mac('00:00:00:00:00:01').full, 'FF:FF:FF:FF:FF:FF');
  assert.deepEqual({...mac('6F1C2A3B-0000-4000-8000-123456789ABC', 'RIOT PlusD6ED01')}, {full: null, tail: 'D6:EC:FF'});
  assert.equal(run(`setupName('24:DC:C3:D6:ED:D2', 'RIOT PlusD6EDD2')`), 'hatch-d6edd0');
  assert.equal(mac('02:00:00:12:34:56', 'Rest Baby123456').full, '02:00:00:12:34:54');
  assert.equal(run(`setupName('02:00:00:12:34:56', 'Rest Baby123456')`), 'hatch-123454');
  assert.equal(run(`setupName('6F1C2A3B-0000-4000-8000-123456789ABC', 'Rest Baby123456')`), 'hatch-123454');
  assert.equal(run(`setupName('6F1C2A3B-0000-4000-8000-123456789ABC', 'Hatch')`), 'hatch-xxxxxx');
  // Five steps; no block step. The block recipe lives under Advanced, and only a block set there is recalled at the end.
  assert.deepEqual([...run(`SHORT`)], ['Start', 'Find', 'Wi-Fi', 'Install', 'Set up']);
  run(`step = 3; updateControls();`);
  assert.equal(element('wifi-mac').textContent, '24:DC:C3:12:34:56');
  assert.equal(element('next').disabled, false, 'Wi-Fi can be passed');
  assert.equal(element('next').textContent, 'Next: install');
  run(`step = 5; updateControls();`);
  assert.equal(element('ap-name').textContent, 'hatch-123456');
  assert.equal(element('unblock-note').hidden, true, 'no block chosen: no reminder');
  element('block-done').checked = true; element('block-done').on_change();
  assert.equal(element('unblock-note').hidden, false);
  element('block-done').checked = false; element('block-done').on_change();

  // Text is written only when it changes, so a selection in it survives the page's looks at the flasher.
  let writes = 0;
  const watched = element('ap-name');
  let value = watched.textContent;
  Object.defineProperty(watched, 'textContent', {get() { return value; }, set(v) { writes++; value = v; }, configurable: true});
  run(`updateControls(); updateControls();`);
  assert.equal(writes, 0, 'same text: not rewritten');
  const advancedLog = element('events').children;
  run(`updateControls();`);
  assert.equal(element('events').children, advancedLog, 'same log: not rebuilt');

  // Install: confirmation, payload, progress and the advice for each way it can end.
  const posts = [];
  context.fetch = async (path, options) => {
    if (options?.method === 'POST') posts.push([path, JSON.parse(options.body)]);
    return {ok: true, json: async () => context.__status};
  };
  show(readings['RIOT Plus 7.1.650']);
  run(`step = 4; updateControls();`);
  assert.equal(element('flash').disabled, false);
  assert.equal(element('next').hidden, true, 'no Next before the install');
  confirms = [];
  await run(`confirmFlash('esphome')`);
  assert.match(confirms[0], /Install the firmware on RIOT Plus123458 \(24:DC:C3:12:34:58\)\?/);
  assert.match(confirms[0], /Route: WSUP\nFile: hatch-rest\.ota\.bin · 1\.9 MB/);
  assert.deepEqual(posts.pop(), ['/api/flash', {address: '24:DC:C3:12:34:58', image: 'esphome', image_sha256: 'abc', confirm: true}]);
  show(readings['RIOT Plus 7.1.660']);
  confirms = [];
  await run(`step = 4; confirmFlash('esphome')`);
  assert.match(confirms[0], /No install has been run on stock 7\.1\.660 yet/);
  assert.equal(posts.pop()[1].protocol, 'wsup', 'an untested version is sent with the route to try');
  show(readings['RIOT Plus 7.1.345']);
  run(`step = 4; updateControls();`);
  assert.equal(element('flash').disabled, true, 'too old: no install without a route chosen by hand');

  const record = fields => Object.assign({address: '24:DC:C3:12:34:58', image: 'esphome', route: 'wsup', stage: 'sent',
    answer: null, time: null, cloud: false, outcome: null, error: null}, fields);
  const at = (fields, transfer) => { show(readings['RIOT Plus 7.1.650'], {install: record(fields), transfer: transfer || {sent: 0, total: 0}}); run(`step = 4; updateControls();`); };
  const stages = () => element('install-progress').children.filter(c => c.className !== 'elapsed').map(c => c.className);
  at({stage: 'downloading', answer: 'OK', time: true}, {sent: 600000, total: 1924112});
  assert.deepEqual(stages(), ['done', 'done', 'done', 'active', '']);
  assert.match(element('install-progress').text, /Downloading the firmware \(600 KB of 1\.9 MB\)/);
  assert.equal(element('flash').hidden, true);
  at({stage: 'downloaded', answer: 'OK', time: true});
  assert.deepEqual(stages(), ['done', 'done', 'done', 'done', 'active'], 'whole firmware down: restarting');
  assert.equal(element('install-progress').children[4].children[0].textContent, 'Restarting on the new firmware');
  assert.equal(element('next').hidden, true);
  at({stage: 'downloaded', answer: 'OK', time: true, outcome: 'installed'});
  assert.deepEqual(stages(), ['done', 'done', 'done', 'done', 'done']);
  assert.equal(title(element('install-outcome')), 'Installed. The Hatch is restarting into its set-up Wi-Fi.');
  assert.equal(element('install-outcome').className, 'note ok done');
  assert.equal(element('next').hidden, false);
  assert.equal(element('next').disabled, false);
  assert.equal(element('next').textContent, 'Next: set it up');
  at({answer: 'E01', outcome: 'refused', error: 'wsup update request rejected: E01.'});
  assert.equal(title(element('install-outcome')), 'The Hatch answered E01');
  assert.match(element('install-outcome').text, /other route: choose it under Advanced/);
  assert.equal(element('flash').textContent, 'Try again');
  at({answer: 'OK', outcome: 'not_fetched'});
  assert.equal(title(element('install-outcome')), 'It answered OK, then did not download');
  assert.match(element('install-outcome').text, /reach this computer on TCP 8000: allow the flasher in the firewall/);
  assert.match(element('install-outcome').text, /block it from the internet except time\.hatchbaby\.com \(TCP 80\), or use the Windows Mobile Hotspot route/);
  const macLine = element('install-outcome').children.find(c => c.className === 'copy');
  assert.equal(macLine.children[1].textContent, '24:DC:C3:12:34:56', 'its Wi-Fi address, with Copy');
  assert.equal(macLine.children[2].textContent, 'Copy');
  assert.match(element('install-outcome').text, /Mobile Hotspot route/);
  at({answer: 'OK', time: false, outcome: 'not_fetched'});
  assert.match(element('install-outcome').text, /could not get the time/);
  at({outcome: 'not_fetched'});
  assert.equal(title(element('install-outcome')), 'No answer from the Hatch');
  assert.deepEqual(stages(), ['done', 'failed', '', '', '']);
  assert.match(element('install-progress').children[1].text, /No answer from the Hatch/);
  assert.match(element('install-outcome').text, /pairing mode.*try again.*TCP 8000/s);
  at({answer: 'OK', cloud: true, outcome: 'not_fetched'});
  assert.equal(title(element('install-outcome')), "It reached Hatch's cloud");
  assert.doesNotMatch(element('install-outcome').text, /step 3/);

  // Wi-Fi: the confirmation names the network, the password leaves the field.
  show(readings['RIOT Plus 7.1.650']);
  run(`step = 3; updateControls();`);
  element('wifi-ssid').value = 'Home Wi-Fi'; element('wifi-password').value = 'example-password';
  confirms = [];
  element('wifi-form').on_submit({preventDefault() {}});
  assert.match(confirms[0], /Send the Wi-Fi name and password for “Home Wi-Fi” to RIOT Plus123458\?/);
  assert.equal(element('wifi-password').value, '');
  await new Promise(r => setImmediate(r));
  assert.deepEqual(posts.pop(), ['/api/wifi_configure', {address: '24:DC:C3:12:34:58', confirm: true, ssid: 'Home Wi-Fi', password: 'example-password'}]);

  // Selecting a Hatch reads it at once; one already read is not read again; one without the service cannot be chosen.
  context.__status = serverState({device_info: null});
  run(`status = __status; selected = ''; online = true; step = 2; updateControls();`);
  await run(`selectDevice('24:DC:C3:12:34:58')`);
  assert.deepEqual(posts.pop(), ['/api/probe', {address: '24:DC:C3:12:34:58', confirm: true}]);
  context.__status.device_info = Object.assign({address: '24:DC:C3:12:34:58'}, readings['RIOT Plus 7.1.650']);
  run(`status = __status; updateControls();`);
  await run(`selectDevice('24:DC:C3:12:34:58')`);
  assert.equal(posts.length, 0);
  assert.equal(element('devices').children[1].children[0].disabled, true);
  assert.match(element('devices').children[1].text, /not a stock Hatch/);
  show(readings['Rest Baby 11.1.650'], {
    devices: [{address: '02:00:00:12:34:56', name: 'Rest Baby123456', wsup_service: false, inspect_failed: true, rssi: -52}],
  });
  assert.match(element('devices').children[0].text, /could not inspect/);

  // Advanced: a route chosen by hand.
  show(readings['RIOT Plus 7.1.345']);
  element('update-protocol').value = 'state_rf';
  run(`step = 4; updateControls();`);
  assert.equal(element('i-route').textContent, 'state.rF (set by hand)');
  assert.equal(element('flash').disabled, false);
  await run(`confirmFlash('esphome')`);
  assert.equal(posts.pop()[1].protocol, 'state_rf');

  // Advanced: restore stock, only with a stock image loaded.
  show(readings['RIOT Plus 7.1.650']);
  assert.equal(element('restore').disabled, true);
  show(readings['RIOT Plus 7.1.650'], {images: {esphome: serverState().images.esphome, stock: {filename: 'stock.bin', sha256: 'def', bytes: 3}}});
  assert.equal(element('restore').disabled, false);
  confirms = [];
  await run(`confirmFlash('stock')`);
  assert.match(confirms[0], /Put the stock image back on RIOT Plus123458/);
  assert.deepEqual(posts.pop()[1], {address: '24:DC:C3:12:34:58', image: 'stock', image_sha256: 'def', confirm: true});

  // Advanced: the subnet check asks before an install across subnets.
  show(readings['RIOT Plus 7.1.650']);
  element('target-ip').value = '10.0.0.5';
  run(`step = 4; updateControls();`);
  assert.match(element('subnet-status').textContent, /Different subnets/);
  confirms = [];
  context.window.confirm = text => { confirms.push(text); return false; };
  await run(`confirmFlash('esphome')`);
  assert.equal(confirms.length, 1);
  assert.match(confirms[0], /another subnet/);
  assert.equal(posts.length, 0);
  context.window.confirm = text => { confirms.push(text); return true; };
  element('target-ip').value = '';

  // Advanced: loading another image. A chosen file that is not loaded blocks the install.
  show(readings['RIOT Plus 7.1.650']);
  run(`step = 4; updateControls();`);
  assert.equal(element('flash').disabled, false);
  element('esphome-file').files = [{name: 'other.ota.bin', size: 3, arrayBuffer: async () => new ArrayBuffer(3)}];
  element('esphome-file').on_change();
  assert.equal(element('flash').disabled, true);
  assert.match(element('image-selection').textContent, /Not loaded yet: other\.ota\.bin/);
  await run(`confirmFlash('esphome')`);
  assert.equal(posts.length, 0, 'no install of the old image while another is chosen');
  context.fetch = async () => ({ok: false, status: 400, text: async () => 'Invalid image'});
  await run('loadEsphomeImage()');
  assert.equal(element('flash').disabled, true);
  assert.match(element('error').textContent, /Image load failed/);
  context.fetch = async () => ({ok: true, json: async () => serverState({device_info: context.__status.device_info,
    images: {esphome: {filename: 'other.ota.bin', sha256: 'new', bytes: 3}}})});
  Object.defineProperty(element('esphome-file'), 'value', {set(v) { if (v === '') this.files = []; }, get() { return ''; }});
  await run('loadEsphomeImage()');
  assert.equal(element('flash').disabled, false);
  assert.match(element('esphome-info').textContent, /Loaded: other\.ota\.bin · 0 KB · SHA-256 new/);
  // An older server without the image safeguards: every firmware action is off.
  run('delete status.firmware_image_safety; updateControls();');
  assert.equal(element('flash').disabled, true);
  assert.equal(element('restore').disabled, true);
  assert.equal(element('image-server-warning').hidden, false);

  // Set it up: the page asks the flasher to look for the Hatch on the home Wi-Fi, then shows where it is.
  const asked = [];
  let answer = {name: 'hatch-123456', state: 'looking', looks: 2, hatch: null};
  context.fetch = async path => { asked.push(path); return {ok: true, json: async () => path === '/api/status' ? context.__status : answer}; };
  show(readings['RIOT Plus 7.1.650']);
  run(`step = 5; found = null; findAsked = 0; updateControls();`);
  await run('lookForHatch()');
  assert.deepEqual(asked, ['/api/find?name=hatch-123456']);
  assert.equal(element('finding-wait').hidden, false);
  assert.equal(element('found').hidden, true);
  await run('lookForHatch()');
  assert.equal(asked.length, 1, 'every few seconds, not every poll');
  answer = {name: 'hatch-123456', state: 'found', looks: 3, hatch: {name: 'hatch-123456', address: '192.168.1.23',
    fw: '2026.12.20', label: '', url: 'http://hatch-123456.local/', ip_url: 'http://192.168.1.23/'}};
  run(`findAsked = 0;`);
  await run('lookForHatch()');
  assert.equal(element('finding-wait').hidden, true);
  assert.equal(element('found').hidden, false);
  assert.equal(element('found-open').href, 'http://hatch-123456.local/');
  assert.equal(element('found-ip').href, 'http://192.168.1.23/');
  assert.equal(element('found-address').textContent, '192.168.1.23');
  assert.equal(element('found-name').textContent, 'hatch-123456.local');
  assert.equal(element('found-fw').textContent, '2026.12.20');
  run(`findAsked = 0;`);
  await run('lookForHatch()');
  assert.equal(asked.length, 2, 'found: no more looks');
  run(`step = 4; findAsked = 0; found = null;`);
  await run('lookForHatch()');
  assert.equal(asked.length, 2, 'only on the last step');

  console.log('Installer page: step 1 checks, step 2 stages and pictures, verdicts, Wi-Fi address, install progress and advice, set-up lookup, Wi-Fi, read-on-select and Advanced passed.');
})().catch(error => { console.error(error); process.exitCode = 1; });
