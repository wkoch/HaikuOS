'use strict';

const pageOnce = new Map();
const reading = new Map();
const targets = {urls:['https://*/*','http://*/*'],types:['main_frame']};
const maxBytes = 3 * 1024 * 1024;
const key = url => 'site:' + new URL(url).hostname;
const canonical = url => url.split('#')[0];
const modes = ['auto','original','blog','news','resume','shop','text'];
async function setting(url) {
    const name = key(url);
    const value = (await browser.storage.local.get(name))[name];
    return modes.includes(value) ? value : 'auto';
}

// The regular browser makes the GET. Intercept only the final HTML body,
// retaining the URL, redirects, cookies and HTTP security headers.
async function response(event) {
    const {tabId, method, statusCode, url, responseHeaders: headers} = event;
    if (tabId < 0) return;
    reading.delete(tabId);
    const once = pageOnce.get(tabId);
    pageOnce.delete(tabId);
    if (method !== 'GET' || statusCode !== 200 || event.incognito) return;
    const header = name => headers.find(h => h.name.toLowerCase() === name)?.value || '';
    const type = header('content-type');
    if (!/^text\/html(?:;|$)/i.test(type) || /attachment/i.test(header('content-disposition'))) return;
    const mode = once?.url === canonical(url) && once.expires > Date.now() ? once.mode : await setting(url);
    if (mode === 'original') return;
    const filter = browser.webRequest.filterResponseData(event.requestId);
    let bytes = 0, chunks = [];
    filter.ondata = ({data}) => {
        bytes += data.byteLength;
        if (bytes <= maxBytes) chunks.push(new Uint8Array(data));
        else chunks = [];
    };
    filter.onstop = () => {
        try {
            const content = new Uint8Array(bytes <= maxBytes ? bytes : 0);
            let at = 0;
            for (const chunk of chunks) { content.set(chunk,at); at += chunk.length; }
            const probe = new TextDecoder().decode(content.subarray(0,1024));
            const charset = /charset\s*=\s*["']?([\w.-]+)/i.exec(type)?.[1]
                || /<meta\b[^>]*charset\s*=\s*["']?([\w.-]+)/i.exec(probe)?.[1] || 'utf-8';
            let markup;
            try {
                if (bytes > maxBytes) throw Error('size');
                markup = Reader.render(new TextDecoder(charset).decode(content), url, mode);
            } catch {
                markup = Reader.render('<h1>Prévia indisponível</h1>',url,'text');
            }
            reading.set(tabId,canonical(url));
            filter.write(new TextEncoder().encode(markup));
        } finally { filter.close(); }
    };
    filter.onerror = () => { chunks = []; };
    const keep = headers.filter(h => !['content-length','content-type','refresh','link','cache-control']
        .includes(h.name.toLowerCase()));
    keep.push({name:'Content-Type',value:'text/html; charset=UTF-8'},
        {name:'Cache-Control',value:'no-store'},
        {name:'Content-Security-Policy',value:"default-src 'none'; img-src https: http:; base-uri 'none'; form-action 'none'"});
    return {responseHeaders:keep};
}
browser.webRequest.onHeadersReceived.addListener(response,targets,['blocking','responseHeaders']);
browser.tabs.onRemoved.addListener(id => { pageOnce.delete(id); reading.delete(id); });

browser.runtime.onMessage.addListener(async (msg, sender) => {
    const popup = sender.url === browser.runtime.getURL('popup.html');
    const tab = popup ? (await browser.tabs.query({active:true,currentWindow:true}))[0] : sender.tab;
    if (!tab || !/^https?:/.test(tab.url) || tab.incognito) return;
    const url = canonical(tab.url);
    const inReader = reading.get(tab.id) === url;
    if (!popup && (!inReader || sender.frameId !== 0 || canonical(sender.url) !== url)) return;
    if (msg.action === 'state')
        return {host:new URL(url).hostname, mode:await setting(url), reading:inReader};
    if (msg.action === 'save' && modes.includes(msg.mode)) {
        if (msg.mode === 'auto') await browser.storage.local.remove(key(url));
        else await browser.storage.local.set({[key(url)]:msg.mode});
    } else if (msg.action === 'toggle') {
        pageOnce.set(tab.id,{url,mode:inReader?'original':'auto',expires:Date.now()+15000});
    } else return;
    await browser.tabs.reload(tab.id,{bypassCache:true});
});
