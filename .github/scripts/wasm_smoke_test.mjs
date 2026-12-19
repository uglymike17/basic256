// Smoke test for the assembled WASM site: load it in headless Chromium the
// way a visitor would and fail if it does not come up.
//
// The wasm job used to stop at "it links and the site assembles". A shell
// change, a missing asset, a qtloader mismatch or a startup crash only showed
// once the page was opened by hand, which on main means after the deploy. This
// opens a few ?run= links against the site directory and fails on:
//   * any console.error, uncaught page error or failed request for a site file
//   * Qt exiting (onExit) -- the app is meant to keep running
//   * the program never starting: the WASM build logs "BASIC256: run started"
//     to the console when a program starts (RunController::startRun)
//   * a BASIC error: compile and runtime errors also go to console.error in
//     the WASM build, prefixed "BASIC256:", as does a ?run= name that does
//     not load (Main.cpp)
//   * GIF pictures not readable: at startup Main.cpp logs "BASIC256: image
//     formats: ..." and "gif" must be in the list
//
// Usage: node wasm_smoke_test.mjs <site-dir> [query ...]
// Each query is a page query string such as "run=hello". With none given, the
// default set below is used. Needs the playwright package and its Chromium
// (npx playwright install --with-deps chromium).

import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { chromium } from 'playwright';

const siteDir = path.resolve(process.argv[2] || 'public');
const queries = process.argv.length > 3 ? process.argv.slice(3) : [
    // graphics only, the embedded-player mode, a program that runs to its end
    'run=Mandelbrot-256&mode=graph',
    // full IDE; loads lady.png over HTTP, so a missing site asset shows here
    'run=ImageStatementDemo',
    // records (TYPE ... END TYPE), an animation that never ends
    'run=particles_records&mode=app',
];
// How long a program must run without an error after it started. Programs
// that end before this are fine: the time is a ceiling, not a requirement.
const SETTLE_MS = 8000;
// Load and compile of a 17 MB wasm on a CI runner, plus the program's start.
const START_TIMEOUT_MS = 90000;

if (!fs.existsSync(path.join(siteDir, 'index.html'))) {
    console.error(`no index.html in ${siteDir}`);
    process.exit(2);
}

// A static server with the two headers SharedArrayBuffer (and so the
// multithreaded Qt build) needs. GitHub Pages cannot send them, which is what
// coi-serviceworker is for; sending them here means the page is already
// cross-origin isolated and the service worker has nothing to do, so the test
// does not depend on its reload trick.
const types = {
    '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript',
    '.wasm': 'application/wasm', '.png': 'image/png', '.svg': 'image/svg+xml',
    '.mp3': 'audio/mpeg', '.json': 'application/json', '.kbs': 'text/plain',
};
const server = http.createServer((req, res) => {
    const urlPath = decodeURIComponent(new URL(req.url, 'http://x').pathname);
    let file = path.join(siteDir, urlPath === '/' ? 'index.html' : urlPath);
    if (!file.startsWith(siteDir)) { res.writeHead(403).end(); return; }
    fs.readFile(file, (err, data) => {
        const headers = {
            'Cross-Origin-Opener-Policy': 'same-origin',
            'Cross-Origin-Embedder-Policy': 'require-corp',
            'Cross-Origin-Resource-Policy': 'same-origin',
        };
        if (err) { res.writeHead(404, headers).end('not found'); return; }
        headers['Content-Type'] = types[path.extname(file).toLowerCase()] || 'application/octet-stream';
        res.writeHead(200, headers).end(data);
    });
});
await new Promise(r => server.listen(0, '127.0.0.1', r));
const base = `http://127.0.0.1:${server.address().port}/`;

const browser = await chromium.launch();
let failed = 0;

for (const query of queries) {
    const url = `${base}?${query}`;
    const page = await browser.newPage({ viewport: { width: 1280, height: 800 } });
    const problems = [];
    const log = [];
    let started = false;
    let gifReadable = false;
    let startedResolve;
    const startedPromise = new Promise(r => { startedResolve = r; });

    page.on('console', msg => {
        const text = msg.text();
        log.push(`[${msg.type()}] ${text}`);
        if (text.includes('BASIC256: run started')) { started = true; startedResolve(); }
        if (/BASIC256: image formats:.*\bgif\b/.test(text)) gifReadable = true;
        if (msg.type() === 'error') problems.push(`console.error: ${text}`);
    });
    page.on('pageerror', err => problems.push(`page error: ${err.message}`));
    page.on('requestfailed', req => problems.push(`request failed: ${req.url()} (${req.failure()?.errorText})`));
    page.on('response', resp => {
        if (resp.url().startsWith(base) && resp.status() >= 400)
            problems.push(`HTTP ${resp.status()}: ${resp.url()}`);
    });
    page.on('crash', () => problems.push('page crashed'));

    process.stdout.write(`--- ${query}\n`);
    try {
        await page.goto(url, { waitUntil: 'load' });
        const isolated = await page.evaluate(() => self.crossOriginIsolated);
        if (!isolated) problems.push('page is not cross-origin isolated (COOP/COEP headers missing)');
        await Promise.race([
            startedPromise,
            new Promise(r => setTimeout(r, START_TIMEOUT_MS)),
        ]);
        if (!started) problems.push(`program did not start within ${START_TIMEOUT_MS / 1000}s`);
        else await page.waitForTimeout(SETTLE_MS);
        if (!gifReadable) problems.push('no "BASIC256: image formats:" line listing gif - GIF pictures cannot be read');
        // onExit puts "Application exit" in the loader's status line
        const status = await page.evaluate(() => document.querySelector('#qtstatus')?.textContent || '');
        if (status.includes('Application exit')) problems.push(`Qt exited: ${status}`);
    } catch (e) {
        problems.push(`exception: ${e.message}`);
    }

    for (const line of log) process.stdout.write(`    ${line}\n`);
    if (problems.length) {
        failed++;
        for (const p of problems) process.stdout.write(`FAIL ${query}: ${p}\n`);
    } else {
        process.stdout.write(`pass ${query}\n`);
    }
    await page.close();
}

await browser.close();
server.close();
if (failed) {
    console.error(`==> WASM smoke test failed: ${failed} of ${queries.length} page(s)`);
    process.exit(1);
}
console.log(`==> WASM smoke test passed (${queries.length} pages).`);
