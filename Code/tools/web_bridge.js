'use strict';
const http = require('node:http');
const https = require('node:https');
const { Resolver } = require('node:dns').promises;
const { BlockList, isIP } = require('node:net');

const limit = 30 * 1024;
const blocked = new BlockList();
for (const [address, prefix] of [
    ['0.0.0.0', 8], ['10.0.0.0', 8], ['100.64.0.0', 10], ['127.0.0.0', 8],
    ['169.254.0.0', 16], ['172.16.0.0', 12], ['192.0.0.0', 24], ['192.0.2.0', 24],
    ['192.168.0.0', 16], ['198.18.0.0', 15], ['198.51.100.0', 24], ['203.0.113.0', 24],
    ['224.0.0.0', 3],
]) blocked.addSubnet(address, prefix);

async function fetchPage(url, redirects, signal) {
    if (url.protocol !== 'https:' || url.port || url.username || url.password)
        throw new Error('Use a public HTTPS site on port 443.');
    if (isIP(url.hostname) || !url.hostname.includes('.') || url.hostname.endsWith('.localhost'))
        throw new Error('Enter a public website name.');
    signal.throwIfAborted();
    const resolver = new Resolver({ timeout: 1800, tries: 2 });
    const cancel = () => resolver.cancel();
    signal.addEventListener('abort', cancel, { once: true });
    let addresses;
    try {
        addresses = await resolver.resolve4(url.hostname);
    } finally {
        signal.removeEventListener('abort', cancel);
    }
    if (!addresses.length || addresses.some(address => blocked.check(address)))
        throw new Error('The site must resolve to public IPv4 addresses.');
    return new Promise((resolve, reject) => {
        const options = {
            signal, family: 4, agent: false, rejectUnauthorized: true,
            lookup: (_host, _options, callback) => callback(null, addresses[0], 4),
            headers: { 'Accept-Encoding': 'identity', Accept: 'text/html, text/plain' },
        };
        const upstream = https.get(url, options, response => {
            const location = response.headers.location;
            if ([301, 302, 303, 307, 308].includes(response.statusCode) && location && redirects) {
                response.destroy();
                try {
                    resolve(fetchPage(new URL(location, url), redirects - 1, signal));
                } catch (error) {
                    reject(error);
                }
                return;
            }
            const type = (response.headers['content-type'] || '').split(';')[0].trim().toLowerCase();
            if (response.statusCode !== 200 || !['text/html', 'text/plain'].includes(type) ||
                (response.headers['content-encoding'] && response.headers['content-encoding'] !== 'identity')) {
                response.destroy();
                reject(new Error('This preview needs a plain text or HTML response.'));
                return;
            }
            const chunks = [];
            let size = 0;
            response.on('data', chunk => {
                size += chunk.length;
                if (size > limit) {
                    reject(new Error('The page exceeds the 30 KiB preview limit.'));
                    response.destroy();
                } else chunks.push(chunk);
            });
            response.on('error', reject);
            response.on('aborted', () => reject(new Error('The site closed the connection.')));
            response.on('end', () => resolve({ type, body: Buffer.concat(chunks, size), url }));
        });
        upstream.on('error', reject);
    });
}

function reply(response, type, body, url) {
    const bytes = Buffer.from(body);
    const headers = { 'Content-Type': type, 'Content-Length': bytes.length, Connection: 'close' };
    if (url) headers['X-YAAI-Final-URL'] = url.href;
    response.writeHead(200, headers);
    response.end(bytes);
}

let active = false;
const server = http.createServer({ maxHeaderSize: 2048 }, async (req, res) => {
    const match = /^\/fetch\/([!-~]{1,383})$/.exec(req.url);
    if (req.method !== 'GET' || !match || req.headers.origin || req.headers['sec-fetch-mode']) {
        res.writeHead(404, { Connection: 'close' }).end();
        return;
    }
    if (active) {
        reply(res, 'text/plain', 'The browser bridge is busy. Try Reload.');
        return;
    }
    active = true;
    const controller = new AbortController();
    const timer = setTimeout(() => {
        controller.abort();
        if (!res.headersSent) reply(res, 'text/plain', 'The DNS or HTTPS request timed out.');
    }, 5500);
    res.once('close', () => controller.abort());
    try {
        const url = new URL(match[1]);
        const result = await fetchPage(url, 3, controller.signal);
        if (!res.headersSent && !res.destroyed)
            reply(res, result.type, result.body, result.url.href.length < 384 ? result.url : undefined);
    } catch (error) {
        if (!res.headersSent && !res.destroyed) {
            const message = error.code ? 'DNS or HTTPS connection failed (' + error.code + ').' : error.message;
            reply(res, 'text/plain', message);
        }
    } finally {
        clearTimeout(timer);
        active = false;
    }
});
server.maxConnections = 6;
server.listen(8081, '127.0.0.1', () => console.log('YAAI HTTPS bridge listening on 127.0.0.1:8081.'));
