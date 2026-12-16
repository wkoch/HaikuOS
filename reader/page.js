'use strict';
if (document.body?.id === 'pb-leitura-v1') {
    function bind(selector, message) {
        document.querySelector(selector)?.addEventListener('click', event => {
            if (event.isTrusted) browser.runtime.sendMessage(message);
        });
    }
    bind('header .original',{action:'toggle'});
    bind('header .remember',{action:'save',mode:'original'});
}
