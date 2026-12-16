'use strict';
const get = id => document.getElementById(id);
const send = message => browser.runtime.sendMessage(message);
async function setup() {
    const state = await send({action:'state'});
    get('site').textContent = state?.host || 'Abra um site em uma janela comum.';
    if (!state) return;
    get('mode').value = state.mode;
    get('toggle').textContent = state.reading ? 'Abrir original agora' : 'Ler esta página';
    get('actions').hidden = false;
    get('toggle').onclick = () => send({action:'toggle'}).then(() => window.close());
    get('save').onclick = () => send({action:'save',mode:get('mode').value}).then(() => window.close());
}
setup();
