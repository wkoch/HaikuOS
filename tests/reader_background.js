'use strict';

// Exercise the shipped response and message listeners without a network or a
// browser profile. DOM extraction is covered separately in reader_cases.js.
const assert = require('node:assert/strict');
let request, message, removed, stream;
let reloads = 0;
const prefs = {};
const applied = [];
const tab = {id:7, url:'https://site.example/one#chapter'};
const popup = {url:'moz-extension://local/popup.html'};
global.browser = {
    storage:{local:{
        get: async key => ({[key]:prefs[key]}),
        set: async change => Object.assign(prefs, change),
        remove: async key => delete prefs[key],
    }},
    tabs:{
        sendMessage: async (id, msg, target) => {
            assert.equal(id,tab.id);
            assert.equal(msg.url,tab.url.split('#')[0]);
            assert.equal(msg.action,'applyTheme');
            assert.equal(target.frameId,0);
            applied.push(msg.mode);
        },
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
    for (const host of ['google.com','www.google.com.br','news.ycombinator.com',
        'www.youtube.com','duckduckgo.com','www.bing.com'])
        assert.equal(await navigate({url:'https://'+host+'/x'}),'original');
    for (const host of ['notgoogle.com','google.example.org','ycombinator.com'])
        assert.notEqual(await navigate({url:'https://'+host+'/x'}),'original');
    prefs['site:news.ycombinator.com'] = 'news';
    assert.match(await navigate({url:'https://news.ycombinator.com/'}),/^news /);
    delete prefs['site:news.ycombinator.com'];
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
    const before = reloads;
    await message({action:'save',mode:'auto'},popup);
    assert.deepEqual(applied,['auto']);
    assert.deepEqual(prefs,{});
    assert.deepEqual(await message({action:'save',mode:'shop'},page), {saved:true});
    assert.equal(await navigate(),'shop café');
    assert.deepEqual(await message({action:'save',mode:'auto'},page), {saved:true});
    assert.equal(reloads,before);
    assert.deepEqual(prefs,{});
    assert.equal(await navigate(),'auto café');
    await message({action:'toggle'},popup);
    removed(tab.id);
    assert.equal(await navigate(),'auto café');
    const utf = {responseHeaders:[
        {name:'Content-Type',value:'text/html'}, {name:'X-Frame-Options',value:'DENY'}]};
    const long = 'a'.repeat(1023)+'🙂'+'ção';
    assert.equal(await navigate(utf,Buffer.from(long)), 'auto '+long);
    const meta = '<meta charset="windows-1252">olá';
    assert.equal(await navigate(utf,Buffer.from(meta,'latin1')),'auto '+meta);
    const empty = Buffer.alloc(0);
    assert.equal(await navigate(utf,empty),'auto ');
    const whole = Buffer.alloc(3*1024*1024,97);
    assert.equal((await navigate(utf,whole)).length,whole.length+5);
    assert.match(await navigate({},Buffer.alloc(3*1024*1024+1)), /Prévia indisponível/);
    const late = async () => {
        await request({...utf,tabId:tab.id,url:tab.url,method:'GET',statusCode:200});
        stream.ondata({data:Buffer.from('delayed')});
        return stream;
    };
    const stale = await late();
    assert.equal(await navigate({url:'https://other.example/'}),'auto café');
    stale.onstop();
    assert.equal((await message({action:'state'},popup)).reading,false);
    const closed = await late();
    removed(tab.id);
    closed.onstop();
    assert.equal((await message({action:'state'},popup)).reading,false);
})().catch(error => { console.error(error); process.exitCode = 1; });
