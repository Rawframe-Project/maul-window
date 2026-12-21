// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Runs a web test in headless Chrome: serves the test's directory, opens
// a page with a canvas of its own (#page-canvas) that loads the test,
// and carries out the commands the test prints ("mwin-test: <command>").
// The test ends by printing "mwin-test: exit <status>". Puppeteer comes
// from MWIN_NODE_MODULES; without it the test is skipped (status 77).
//
// A test built without Emscripten (a module) is a reactor: the
// page gives it a minimal WASI (standard output to the console, the
// clocks, random bytes) and the imports written beside it
// (<test>.mjs), then calls its main.
//
// usage: node web_runner.cjs <test.js | test module>

const http = require('http');
const fs = require('fs');
const path = require('path');

const modules = process.env.MWIN_NODE_MODULES;
let puppeteer = null;
try {
    puppeteer = require(path.join(modules || '', 'puppeteer'));
} catch (error) {
    console.log('puppeteer not found through MWIN_NODE_MODULES: skipped');
    process.exit(77);
}

const script = path.resolve(process.argv[2]);
const root = path.dirname(script);
// A WebAssembly module, by its first bytes: CMake names one with or
// without .wasm, as its version's WASI platform does.
const wasi = fs.readFileSync(script).subarray(0, 4).equals(Buffer.from([0, 0x61, 0x73, 0x6d]));
// A script that does not parse fails with no stack; where it failed is
// what says why.
const where = `<script>addEventListener('error', e => console.log(
    'page error at ' + e.filename + ':' + e.lineno + ':' + e.colno + ': ' + e.message));</script>`;
const loader = where + (wasi ? '<script type="module" src="/__wasi.mjs"></script>'
                             : `<script src="${path.basename(script)}"></script>`);
const page = `<!doctype html><html><head><meta charset="utf-8"></head><body>
<canvas id="page-canvas" style="width:200px;height:100px"></canvas>
${loader}</body></html>`;
const types = {'.js': 'text/javascript', '.mjs': 'text/javascript', '.wasm': 'application/wasm'};

// The page of a test without Emscripten: the calls of WASI a test makes,
// the rest answered ENOSYS.
const moduleFile = path.basename(script);
const name = path.basename(script, '.wasm');
const wasiPage = `import {maulWindowImports} from './${name}.mjs';
let instance = null;
const memory = () => instance.exports.memory.buffer;
const view = () => new DataView(memory());
const decoder = new TextDecoder();
let line = '';
const system = {
    fd_write(fd, vectors, count, written) {
        let total = 0;
        for (let i = 0; i < count; i++) {
            const at = view().getUint32(vectors + 8 * i, true);
            const length = view().getUint32(vectors + 8 * i + 4, true);
            line += decoder.decode(new Uint8Array(memory(), at, length));
            total += length;
        }
        for (let end = line.indexOf('\\n'); end >= 0; end = line.indexOf('\\n')) {
            console.log(line.slice(0, end));
            line = line.slice(end + 1);
        }
        view().setUint32(written, total, true);
        return 0;
    },
    fd_fdstat_get(fd, out) {
        view().setUint8(out, 2);
        view().setUint16(out + 2, 0, true);
        view().setBigUint64(out + 8, 0n, true);
        view().setBigUint64(out + 16, 0n, true);
        return 0;
    },
    fd_close: () => 0,
    fd_seek: () => 70,
    clock_time_get(id, precision, out) {
        view().setBigUint64(out, BigInt(Math.round(performance.now() * 1e6)), true);
        return 0;
    },
    random_get(at, length) {
        crypto.getRandomValues(new Uint8Array(memory(), at, length));
        return 0;
    },
    proc_exit(status) {
        throw new Error('exit ' + status);
    },
};
const wasiImports = new Proxy(system, {get: (target, key) => target[key] || (() => 52)});
const bytes = await (await fetch('./${moduleFile}')).arrayBuffer();
({instance} = await WebAssembly.instantiate(bytes, {
    env: maulWindowImports(() => instance.exports),
    wasi_snapshot_preview1: wasiImports,
}));
instance.exports._initialize();
instance.exports.main();
`;

const server = http.createServer((request, response) => {
    if (request.url === '/') {
        response.writeHead(200, {'Content-Type': 'text/html'});
        response.end(page);
        return;
    }
    if (wasi && request.url === '/__wasi.mjs') {
        response.writeHead(200, {'Content-Type': 'text/javascript'});
        response.end(wasiPage);
        return;
    }
    const file = path.join(root, path.normalize(decodeURIComponent(request.url)));
    if (!file.startsWith(root) || !fs.existsSync(file)) {
        response.writeHead(404);
        response.end();
        return;
    }
    response.writeHead(200, {'Content-Type': types[path.extname(file)] || 'application/octet-stream'});
    fs.createReadStream(file).pipe(response);
});

// A point of an element, from its top left, in the page.
async function pointOf(tab, selector, x, y) {
    const box = await tab.$eval(selector, element => {
        const rect = element.getBoundingClientRect();
        return [rect.left + element.clientLeft, rect.top + element.clientTop];
    });
    return [box[0] + Number(x), box[1] + Number(y)];
}

// A touch at a point, down, moved and up, through the DevTools protocol.
async function touch(tab, x, y) {
    const session = await tab.createCDPSession();
    const point = (dx, dy) => [{x: x + dx, y: y + dy, id: 1, force: 0.5, radiusX: 2, radiusY: 2}];
    await session.send('Input.dispatchTouchEvent', {type: 'touchStart', touchPoints: point(0, 0)});
    await session.send('Input.dispatchTouchEvent', {type: 'touchMove', touchPoints: point(10, 5)});
    await session.send('Input.dispatchTouchEvent', {type: 'touchEnd', touchPoints: []});
}

// A pen hovering with its barrel button held, down, and up with it let go.
async function pen(tab, x, y) {
    const session = await tab.createCDPSession();
    const send = (type, button, buttons, force) => session.send('Input.dispatchMouseEvent', {
        type, x, y, button, buttons, force, tiltX: 30, tiltY: -15, pointerType: 'pen',
        clickCount: type === 'mouseMoved' ? 0 : 1});
    await send('mouseMoved', 'none', 2, 0);
    await send('mousePressed', 'left', 3, 0.25);
    await send('mouseReleased', 'left', 0, 0);
}

// A pen pressed elsewhere, its barrel button held, drawn over a point and
// on to another.
async function penAcross(tab, x, y, toX, toY) {
    const session = await tab.createCDPSession();
    const move = (atX, atY) => session.send('Input.dispatchMouseEvent', {
        type: 'mouseMoved', x: atX, y: atY, button: 'none', buttons: 3, force: 0.25,
        pointerType: 'pen'});
    await move(x, y);
    await move(toX, toY);
}

// The commands a test may give.
async function carryOut(tab, command, args) {
    if (command === 'scale') {
        await tab.setViewport({width: 1024, height: 768, deviceScaleFactor: Number(args[0])});
    } else if (command === 'scheme') {
        await tab.emulateMediaFeatures([{name: 'prefers-color-scheme', value: args[0]}]);
    } else if (command === 'hdr') {
        // Without a user's gesture, which tab.evaluate would give.
        const session = await tab.createCDPSession();
        await session.send('Runtime.evaluate', {
            expression: `mwinTestSetHdr(${args[0] === 'high'})`,
            userGesture: false,
        });
        await session.detach();
    } else if (command === 'key' || command === 'down' || command === 'up') {
        await {key: tab.keyboard.press, down: tab.keyboard.down,
               up: tab.keyboard.up}[command].call(tab.keyboard, args[0]);
    } else if (command === 'move') {
        const [x, y] = await pointOf(tab, args[0], args[1], args[2]);
        await tab.mouse.move(x, y);
    } else if (command === 'press' || command === 'release') {
        await tab.mouse[command === 'press' ? 'down' : 'up']({button: args[0]});
    } else if (command === 'click') {
        const [x, y] = await pointOf(tab, args[0], args[1], args[2]);
        await tab.mouse.click(x, y);
    } else if (command === 'wheel') {
        await tab.mouse.wheel({deltaX: Number(args[0]), deltaY: Number(args[1])});
    } else if (command === 'touch') {
        const [x, y] = await pointOf(tab, args[0], args[1], args[2]);
        await touch(tab, x, y);
    } else if (command === 'compose' || command === 'commit') {
        // An input method's composition, and its result.
        const session = await tab.createCDPSession();
        if (command === 'compose') {
            await session.send('Input.imeSetComposition', {text: args[0],
                selectionStart: Number(args[1]), selectionEnd: Number(args[2])});
        } else {
            await session.send('Input.insertText', {text: args[0]});
        }
    } else if (command === 'pen') {
        const [x, y] = await pointOf(tab, args[0], args[1], args[2]);
        await pen(tab, x, y);
    } else if (command === 'across') {
        const from = await pointOf(tab, args[0], args[1], args[2]);
        const to = await pointOf(tab, args[0], args[3], args[4]);
        await penAcross(tab, ...from, ...to);
    } else {
        throw new Error('unknown command ' + command);
    }
}

// Commands run one after another, in the order the test gave them.
let queue = Promise.resolve();

async function main() {
    await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
    const browser = await puppeteer.launch({args: ['--no-sandbox']});
    let status = 1;
    try {
        const tab = await browser.newPage();
        await tab.setViewport({width: 1024, height: 768, deviceScaleFactor: 2});
        await tab.emulateMediaFeatures([{name: 'prefers-reduced-motion', value: 'reduce'}]);
        const done = new Promise((resolve, reject) => {
            tab.on('pageerror', error => {
                console.log('page error: ' + (error.stack || error.message));
                reject(error);
            });
            // The page's dialogs, answered as their message asks: "[alert]"
            // or "[confirm]" names the kind expected, "titled" a first line
            // of "Maul" and a blank one, "dismiss" a dismissal. Any other
            // dialog fails the run.
            tab.on('dialog', dialog => {
                const text = dialog.message();
                console.log(`runner: ${dialog.type()} ${JSON.stringify(text)}`);
                const kind = /\[(alert|confirm)\b([^\]]*)\]/.exec(text);
                if (!kind || kind[1] !== dialog.type() ||
                    (/titled/.test(kind[2]) && !text.startsWith('Maul\n\n'))) {
                    dialog.dismiss().catch(() => {});
                    reject(new Error('a dialog not as its message asks'));
                    return;
                }
                (/dismiss/.test(kind[2]) ? dialog.dismiss() : dialog.accept()).catch(reject);
            });
            tab.on('console', message => {
                const text = message.text();
                console.log(text);
                const match = /^mwin-test: (\w+) ?(.*)$/.exec(text);
                if (!match) {
                    return;
                }
                if (match[1] === 'exit') {
                    resolve(Number(match[2]));
                } else {
                    queue = queue.then(() => carryOut(tab, match[1], match[2].split(' ')))
                                 .catch(reject);
                }
            });
        });
        // An error while the page loads is reported where done is awaited,
        // not as a rejection nothing handles yet.
        done.catch(() => {});
        const origin = `http://127.0.0.1:${server.address().port}`;
        // The clipboard asks the user first; the test is the user. The
        // permissions named replace all others, which are then denied: the
        // motion sensors, which Chrome grants a page by itself, are named
        // too.
        await browser.defaultBrowserContext().overridePermissions(
            origin, ['clipboard-read', 'clipboard-write', 'clipboard-sanitized-write',
                     'accelerometer', 'gyroscope', 'magnetometer']);
        // Chrome cannot emulate dynamic-range: the page's matchMedia
        // answers it from what the hdr command sets, telling a change as
        // Chrome would.
        await tab.evaluateOnNewDocument(() => {
            const real = window.matchMedia.bind(window);
            const query = new EventTarget();
            let high = false;
            Object.defineProperty(query, 'matches', {get: () => high});
            window.mwinTestSetHdr = value => {
                high = value;
                query.dispatchEvent(new Event('change'));
            };
            window.matchMedia = text => text === '(dynamic-range: high)' ? query : real(text);
        });
        await tab.goto(`${origin}/`);
        const timeout = new Promise((_, reject) =>
            setTimeout(() => reject(new Error('timed out')), 20000));
        status = await Promise.race([done, timeout]);
    } catch (error) {
        console.log('runner: ' + error.message);
    } finally {
        await browser.close();
        server.close();
    }
    process.exit(status);
}

main();
