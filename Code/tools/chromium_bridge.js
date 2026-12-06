'use strict';
const http = require('node:http');
const net = require('node:net');
const { Resolver } = require('node:dns').promises;
const { chromium } = require('playwright');
const { PNG } = require('pngjs');

const width = 720, height = 480;
const denied = new net.BlockList();
for (const [address, bits] of [
    ['0.0.0.0', 8], ['10.0.0.0', 8], ['100.64.0.0', 10], ['127.0.0.0', 8],
    ['169.254.0.0', 16], ['172.16.0.0', 12], ['192.0.0.0', 24], ['192.0.2.0', 24],
    ['192.168.0.0', 16], ['198.18.0.0', 15], ['198.51.100.0', 24], ['203.0.113.0', 24],
    ['224.0.0.0', 3],
]) denied.addSubnet(address, bits);

const proxy = http.createServer((_req, res) => res.writeHead(403).end());
proxy.on('connect', async (req, client, head) => {
    client.on('error', () => client.destroy());
    client.setTimeout(15000, () => client.destroy());
    try {
        const match = /^([a-z0-9.-]+):443$/i.exec(req.url);
        if (!match) throw new Error('Only public HTTPS is available');
        const resolver = new Resolver({ timeout: 2000, tries: 1 });
        const addresses = await resolver.resolve4(match[1]);
        if (client.destroyed) return;
        if (!addresses.length || addresses.some(a => denied.check(a))) throw new Error('Private address');
        const upstream = net.createConnection(443, addresses[0]);
        upstream.setTimeout(15000, () => upstream.destroy());
        upstream.on('error', () => client.destroy());
        upstream.on('close', () => client.destroy());
        client.on('close', () => upstream.destroy());
        upstream.once('connect', () => {
            client.write('HTTP/1.1 200 Connection Established\r\n\r\n');
            if (head.length) upstream.write(head);
            client.pipe(upstream).pipe(client);
        });
    } catch {
        client.end('HTTP/1.1 403 Forbidden\r\nConnection: close\r\n\r\n');
    }
});

function frame(image, address) {
    const url = Buffer.from(address);
    const urlSize = url.length < 384 ? url.length : 0;
    const data = Buffer.alloc(10 + urlSize + width * height * 2);
    data.write('YBR1');
    data.writeUInt16LE(width, 4);
    data.writeUInt16LE(height, 6);
    data.writeUInt16LE(urlSize, 8);
    if (urlSize) url.copy(data, 10);
    for (let pixel = 0, offset = 10 + urlSize; pixel < image.data.length; pixel += 4, offset += 2) {
        const red = image.data[pixel], green = image.data[pixel + 1], blue = image.data[pixel + 2];
        data.writeUInt16LE(((red >> 3) << 11) | ((green >> 2) << 5) | (blue >> 3), offset);
    }
    return data;
}

const special = new Map([
    [8, 'Backspace'], [9, 'Tab'], [10, 'Enter'], [128, 'ArrowLeft'], [129, 'ArrowRight'],
    [130, 'ArrowUp'], [131, 'ArrowDown'], [132, 'Home'], [133, 'End'],
    [134, 'PageUp'], [135, 'PageDown'], [136, 'Delete'], [176, 'Control+a'],
]);

async function main() {
    await new Promise((resolve, reject) => {
        proxy.once('error', reject);
        proxy.listen(0, '127.0.0.1', resolve);
    });
    const browser = await chromium.launch({
        channel: process.env.YAAI_BROWSER_CHANNEL || 'msedge',
        chromiumSandbox: true,
        proxy: { server: 'http://127.0.0.1:' + proxy.address().port, bypass: '<-loopback>' },
        args: ['--disable-quic'],
    });
    const context = await browser.newContext({
        viewport: { width, height }, acceptDownloads: false, serviceWorkers: 'block',
    });
    const page = await context.newPage();
    context.on('page', popup => { if (popup !== page) void popup.close().catch(() => {}); });
    page.on('dialog', dialog => { void dialog.dismiss().catch(() => {}); });
    let busy = false;
    const server = http.createServer({ maxHeaderSize: 2048 }, async (req, res) => {
        if (req.method !== 'GET' || req.headers.host !== '10.0.2.2:8082' ||
            req.headers['x-yaai-browser'] !== '1' || req.headers.origin || req.headers['sec-fetch-mode']) {
            res.writeHead(404, { Connection: 'close' }).end();
            return;
        }
        if (busy) {
            res.writeHead(503, { Connection: 'close' }).end();
            return;
        }
        busy = true;
        try {
            if (req.url.startsWith('/open/')) {
                const url = new URL(req.url.slice(6));
                if (url.protocol !== 'https:' || url.username || url.password || url.port ||
                    net.isIP(url.hostname) || !url.hostname.includes('.')) throw new Error('Enter a public HTTPS site name.');
                await page.goto(url.href, { waitUntil: 'domcontentloaded', timeout: 6500 });
            } else if (req.url === '/back') {
                if (page.url() !== 'about:blank') await page.goBack({ waitUntil: 'domcontentloaded', timeout: 6500 });
            } else if (req.url === '/forward') {
                await page.goForward({ waitUntil: 'domcontentloaded', timeout: 6500 });
            } else if (req.url === '/reload') {
                await page.reload({ waitUntil: 'domcontentloaded', timeout: 6500 });
            } else if (req.url !== '/frame') {
                const click = /^\/click\/(\d{1,3})\/(\d{1,3})$/.exec(req.url);
                const key = /^\/key\/(\d{1,3})$/.exec(req.url);
                const wheel = /^\/wheel\/(\d{1,3})\/(\d{1,3})\/(-?\d{1,4})$/.exec(req.url);
                if (wheel && +wheel[1] < width && +wheel[2] < height && Math.abs(+wheel[3]) <= 1440) {
                    await page.mouse.move(+wheel[1], +wheel[2]);
                    await page.mouse.wheel(0, +wheel[3]);
                } else if (click && +click[1] < width && +click[2] < height) {
                    await page.mouse.click(+click[1], +click[2]);
                } else if (key && special.has(+key[1])) {
                    await page.keyboard.press(special.get(+key[1]));
                } else if (key && +key[1] >= 32 && +key[1] <= 126) {
                    await page.keyboard.type(String.fromCharCode(+key[1]));
                } else {
                    res.writeHead(404, { Connection: 'close' }).end();
                    return;
                }
            }
            let png;
            try {
                png = await page.screenshot({ timeout: 1800, animations: 'allow' });
            } catch {
                png = await page.screenshot({ timeout: 1800, animations: 'allow' });
            }
            const data = frame(PNG.sync.read(png), page.url());
            res.writeHead(200, { 'Content-Type': 'application/x-yaai-frame', 'Content-Length': data.length, Connection: 'close' });
            res.end(data);
        } catch (error) {
            const message = error.message.includes('ERR_CERT') ? 'The site certificate could not be verified.' :
                error.message.startsWith('Enter a public') ? error.message : 'Chromium could not load or capture this page.';
            const data = Buffer.from(message);
            res.writeHead(200, { 'Content-Type': 'text/plain', 'Content-Length': data.length, Connection: 'close' });
            res.end(data);
        } finally {
            busy = false;
        }
    });
    server.maxConnections = 4;
    server.on('error', async error => {
        console.error(error.message);
        await browser.close();
        proxy.close();
        process.exitCode = 1;
    });
    server.listen(8082, '127.0.0.1', () => console.log('YAAI Chromium bridge listening on 127.0.0.1:8082.'));
}

main().catch(error => {
    console.error(error.message);
    proxy.close();
    process.exitCode = 1;
});
