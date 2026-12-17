'use strict';
if (document.body?.id === 'pb-leitura-v1') {
    function bind(selector, message) {
        document.querySelector(selector)?.addEventListener('click', event => {
            if (event.isTrusted) browser.runtime.sendMessage(message);
        });
    }
    bind('header .original',{action:'toggle'});
    bind('header .remember',{action:'save',mode:'original'});

    const picker = document.querySelector('header .theme');
    const save = document.querySelector('header .save-theme');
    if (picker && save) {
        function apply(mode, saved) {
            const theme = mode === 'auto' ? picker.dataset.detected : mode;
            const option = Array.from(picker.options).find(item => item.value === theme);
            if (!option || theme === 'auto') return;
            // Preserve the paragraph under the sticky bar across reflow.
            const y = document.querySelector('header').getBoundingClientRect().bottom + 24;
            const anchor = window.scrollY > 0 && document.elementFromPoint(innerWidth/2, y)
                ?.closest('p,li,blockquote,h1,h2,h3,h4,figure,pre,tr');
            const top = anchor && anchor.getBoundingClientRect().top;
            picker.value = mode;
            document.body.dataset.theme = theme;
            document.querySelector('main .kind').textContent = option.textContent;
            if (anchor) window.scrollBy(0,anchor.getBoundingClientRect().top-top);
            save.textContent = saved ? (mode === 'auto' ? 'Automático' : 'Tema salvo') : 'Salvar tema';
        }
        picker.addEventListener('change', () => apply(picker.value,false));
        save.addEventListener('click', async event => {
            if (!event.isTrusted) return;
            const mode = picker.value;
            save.disabled = true;
            try {
                const result = await browser.runtime.sendMessage({action:'save', mode});
                if (!result?.saved) throw Error('unavailable');
                if (picker.value === mode) apply(mode,true);
            } catch {
                save.textContent = 'Tentar de novo';
            } finally { save.disabled = false; }
        });
        if (typeof browser !== 'undefined') {
            browser.runtime.onMessage.addListener(msg => {
                if (msg.action === 'applyTheme' && msg.url === location.href.split('#')[0]) {
                    apply(msg.mode,true);
                    return Promise.resolve({applied:true});
                }
            });
        }
    }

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
