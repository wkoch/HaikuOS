'use strict';

const pageOnce = new Map();
const reading = new Map();
const pending = new Map();
const targets = {urls:['https://*/*','http://*/*'],types:['main_frame']};
const maxBytes = 3 * 1024 * 1024;
const key = url => 'site:' + new URL(url).hostname;
const canonical = url => url.split('#')[0];
const modes = ['auto','original','blog','news','resume','shop','text'];
// Search pages challenge a rewritten visit, and these lists and apps lose their
// layout in reading mode. A theme saved by the user still wins.
const originals = /(^|\.)(google\.[a-z]{2,3}(\.[a-z]{2})?|bing\.com|duckduckgo\.com|youtube\.com|youtu\.be|news\.ycombinator\.com)$/;
async function setting(url) {
    const name = key(url);
    const value = (await browser.storage.local.get(name))[name];
    if (modes.includes(value)) return value;
    return originals.test(new URL(url).hostname) ? 'original' : 'auto';
}

// Keep only the first KiB for charset detection. Feed subsequent chunks
// directly to a streaming decoder, including split multibyte characters.
function htmlStream(type) {
    let prefix = new Uint8Array(1024);
    let bytes = 0, used = 0, decoder, text = '';
    function start() {
        const first = prefix.subarray(0,used);
        const probe = new TextDecoder().decode(first);
        const name = /charset\s*=\s*["']?([\w.-]+)/i.exec(type)?.[1]
            || /<meta\b[^>]*charset\s*=\s*["']?([\w.-]+)/i.exec(probe)?.[1] || 'utf-8';
        try { decoder = new TextDecoder(name); }
        catch { decoder = new TextDecoder(); }
        text = decoder.decode(first,{stream:true});
        prefix = null;
    }
    return {
        push(data) {
            if (bytes > maxBytes) return;
            bytes += data.byteLength;
            if (bytes > maxBytes) {
                text = '';
                decoder = prefix = null;
                return;
            }
            let chunk = data instanceof Uint8Array ? data : new Uint8Array(data);
            if (!decoder) {
                const take = Math.min(prefix.length-used,chunk.length);
                prefix.set(chunk.subarray(0,take),used);
                used += take;
                if (used < prefix.length) return;
                start();
                chunk = chunk.subarray(take);
            }
            text += decoder.decode(chunk,{stream:true});
        },
        finish() {
            if (bytes > maxBytes) throw Error('size');
            if (!decoder) start();
            const result = text + decoder.decode();
            text = '';
            return result;
        },
    };
}

// The regular browser makes the GET. Intercept only the final HTML body,
// retaining the URL, redirects, cookies and HTTP security headers.
async function response(event) {
    const {tabId, method, statusCode, url, responseHeaders: headers} = event;
    if (tabId < 0) return;
    const once = pageOnce.get(tabId);
    pageOnce.delete(tabId);
    if (method !== 'GET' || statusCode !== 200 || event.incognito) return;
    const header = name => headers.find(h => h.name.toLowerCase() === name)?.value || '';
    const type = header('content-type');
    if (!/^text\/html(?:;|$)/i.test(type) || /attachment/i.test(header('content-disposition'))) return;
    reading.delete(tabId);
    pending.set(tabId,event);
    const mode = once?.url === canonical(url) && once.expires > Date.now() ? once.mode : await setting(url);
    if (pending.get(tabId) !== event) return;
    if (mode === 'original') {
        pending.delete(tabId);
        return;
    }
    const filter = browser.webRequest.filterResponseData(event.requestId);
    const stream = htmlStream(type);
    filter.ondata = ({data}) => stream.push(data);
    filter.onstop = () => {
        try {
            if (pending.get(tabId) !== event) return;
            pending.delete(tabId);
            let markup;
            try { markup = Reader.render(stream.finish(), url, mode); }
            catch { markup = Reader.render('<h1>Prévia indisponível</h1>',url,'text'); }
            filter.write(new TextEncoder().encode(markup));
            reading.set(tabId,canonical(url));
        } finally { filter.close(); }
    };
    filter.onerror = () => {
        if (pending.get(tabId) === event) pending.delete(tabId);
    };
    const keep = headers.filter(h => !['content-length','content-type','refresh','link','cache-control']
        .includes(h.name.toLowerCase()));
    keep.push({name:'Content-Type',value:'text/html; charset=UTF-8'},
        {name:'Cache-Control',value:'no-store'},
        {name:'Content-Security-Policy',value:"default-src 'none'; img-src https: http:; base-uri 'none'; form-action 'none'"});
    return {responseHeaders:keep};
}
browser.webRequest.onHeadersReceived.addListener(response,targets,['blocking','responseHeaders']);
browser.tabs.onRemoved.addListener(id => { pageOnce.delete(id); reading.delete(id); pending.delete(id); });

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
        if (inReader && msg.mode !== 'original') {
            if (popup) await browser.tabs.sendMessage(tab.id, {action:'applyTheme',url,mode:msg.mode}, {frameId:0});
            return {saved:true};
        }
    } else if (msg.action === 'toggle') {
        pageOnce.set(tab.id,{url,mode:inReader?'original':'auto',expires:Date.now()+15000});
    } else return;
    await browser.tabs.reload(tab.id,{bypassCache:true});
});
