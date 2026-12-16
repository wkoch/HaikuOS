'use strict';

// Exercise the shipped response and message listeners without a network or a
// browser profile. DOM extraction is covered separately in reader_cases.js.
const assert = require('node:assert/strict');
let request, message, removed, stream;
let reloads = 0;
const prefs = {};
const tab = {id:7, url:'https://site.example/one#chapter'};
const popup = {url:'moz-extension://local/popup.html'};
global.browser = {
    storage:{local:{
        get: async key => ({[key]:prefs[key]}),
        set: async change => Object.assign(prefs, change),
        remove: async key => delete prefs[key],
    }},
    tabs:{
        query: async () => [tab],
        reload: async id => { assert.equal(id,tab.id); ++reloads; },
        onRemoved:{addListener: fn => { removed = fn; }},
    },
    runtime:{
        getURL: path => 'moz-extension://local/' + path,
        onMessage:{addListener: fn => { message = fn; }},
    },
    webRequest:{
        onHeadersReceived:{addListener: (fn, rules) => {
            assert.deepEqual(rules.types,['main_frame']);
            request = fn;
        }},
        filterResponseData: () => {
            stream = {
                write: data => { stream.output = new TextDecoder().decode(data); },
                close: () => { stream.closed = true; },
            };
            return stream;
        },
    },
};
global.Reader = {render: (html, url, mode) => mode + ' ' + html};
require('../reader/background.js');

async function navigate(change = {}, data = Buffer.from('café','latin1')) {
    const headers = [
        {name:'Content-Type',value:'text/html; charset=iso-8859-1'},
        {name:'Link',value:'</site.css>; rel=preload'},
        {name:'Refresh',value:'1'},
        {name:'X-Frame-Options',value:'DENY'},
    ];
    stream = null;
    const result = await request({tabId:tab.id, url:tab.url, statusCode:200,
        method:'GET', responseHeaders:headers, ...change});
    if (!result) {
        assert.equal(stream,null);
        return 'original';
    }
    assert.ok(result.responseHeaders.some(h => h.name === 'X-Frame-Options'));
    assert.ok(result.responseHeaders.some(h => h.name === 'Content-Security-Policy'
        && h.value.includes("default-src 'none'")));
    assert.ok(!result.responseHeaders.some(h => ['Link','Refresh'].includes(h.name)));
    for (const part of [data.subarray(0,2), data.subarray(2)]) stream.ondata({data:part});
    stream.onstop();
    assert.ok(stream.closed);
    return stream.output;
}

(async () => {
    for (const event of [{method:'POST'}, {incognito:true}, {statusCode:302}, {tabId:-1},
        {responseHeaders:[{name:'Content-Type',value:'application/pdf'}]},
        {responseHeaders:[{name:'Content-Type',value:'text/html'},
            {name:'Content-Disposition',value:'attachment'}]}])
        assert.equal(await navigate(event),'original');
    assert.equal(await navigate(),'auto café');
    const page = {tab,url:tab.url,frameId:0};
    await message({action:'toggle'}, {...page, frameId:2});
    await message({action:'toggle'}, {...page, url:'https://other.example/'});
    assert.equal(reloads,0);
    await message({action:'toggle'},page);
    assert.equal(await navigate({tabId:8}),'auto café');
    assert.equal(await navigate(),'original');
    assert.equal(await navigate(),'auto café');
    await message({action:'save',mode:'original'},page);
    assert.equal(await navigate({url:'http://site.example:8080/two'}),'original');
    assert.equal(await navigate({url:'https://sub.site.example/one'}),'auto café');
    assert.equal(await navigate({url:'https://other.example/one'}),'auto café');
    await message({action:'save',mode:'resume'},popup);
    assert.equal(await navigate(),'resume café');
    await message({action:'save',mode:'auto'},popup);
    assert.deepEqual(prefs,{});
    assert.equal(await navigate(),'auto café');
    await message({action:'toggle'},popup);
    removed(tab.id);
    assert.equal(await navigate(),'auto café');
    assert.match(await navigate({},Buffer.alloc(3*1024*1024+1)), /Prévia indisponível/);
})().catch(error => { console.error(error); process.exitCode = 1; });
