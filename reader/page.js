'use strict';
if (document.body?.id === 'pb-leitura-v1') {
    function bind(selector, message) {
        document.querySelector(selector)?.addEventListener('click', event => {
            if (event.isTrusted) browser.runtime.sendMessage(message);
        });
    }
    bind('header .original',{action:'toggle'});
    bind('header .remember',{action:'save',mode:'original'});

    const menu = document.querySelector('header .outline');
    if (menu) {
        document.addEventListener('click', event => {
            if (menu.open && (!menu.contains(event.target) || event.target.closest('a')))
                menu.open = false;
        });
        document.addEventListener('keydown', event => {
            if (event.key === 'Escape' && menu.open) {
                menu.open = false;
                menu.querySelector('summary').focus();
            }
        });
    }
}
