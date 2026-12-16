function check(value, msg) {
    if (!value) throw Error(msg);
}
function sample(source, theme, mode='auto') {
    const result = Reader.render(source, 'https://example.org/posts/page', mode);
    const doc = new DOMParser().parseFromString(result,'text/html');
    check(doc.body.dataset.theme === theme, 'theme '+theme);
    check(doc.querySelectorAll('button').length === 2, 'actions');
    check(!doc.querySelector('script,style,link,iframe,form,object,svg,[onclick],[onerror]'), 'remote markup');
    return doc;
}
try {
    const blog = sample('<article><h1>Café</h1><p>Primeiro <i>item</i></p><a href="outro">Ler</a></article>','blog');
    check(blog.querySelector('a').href === 'https://example.org/posts/outro', 'relative link');
    check(blog.querySelectorAll('h1').length===1 && blog.title==='Café', 'one heading');
    const shop = sample('<script type="application/ld+json">{"@graph":[{"@type":"Product","name":"Livro","offers":{"priceCurrency":"BRL","price":79}}]}<\/script><main><form><input></form></main>','shop');
    check(shop.querySelector('.price').textContent === 'BRL 79','price');
    sample('<article><h1>Título</h1><meta property="article:section" content="Cidade"></article>','news');
    sample('<h1>Joana</h1><h2>Experiência</h2><h2>Formação</h2>','resume');
    sample('<h1>Arquivo</h1>','text');
    sample('<article><h1>Artigo</h1></article>','news','news');
    const listing = sample('<ul>'+['A','B'].map((name,i)=>'<li><article class="product-card"><h3>'+name+'</h3><p class="price">R$ '+(i+1)+'</p></article></li>').join('')+'</ul>', 'shop');
    check(!listing.querySelector('.price') && listing.querySelectorAll('.item').length === 2
        && listing.body.textContent.includes('R$ 2'), 'no catalog-wide price');
    const single = sample('<article class="product_page"><h1>Livro</h1><p class="price_color">R$ 10</p></article>', 'shop');
    check(single.body.textContent.split('R$ 10').length === 2, 'single product price');
    const headlines = '<a href="/noticia/pais">País</a>'.repeat(5);
    sample('<main>'+headlines+'</main>', 'news');
    sample('<main><div id="mw-content-text">'+headlines+'</div></main>', 'text');
    const guide = sample('<meta property="article:section" content="getting-started"><article><h2 id="top">A</h2><a href="#top">Topo</a></article>', 'text');
    check(guide.querySelector('#top') && guide.querySelector('a').hash === '#top', 'anchor');
    const inert = sample('<title>App</title><script>throw 1<\/script><link rel=stylesheet><style>x{}<\/style><svg onload="1"></svg><iframe></iframe><a href="javascript:alert(1)" onclick="1">test</a>','text');
    check(!inert.querySelector('a[href]') && inert.querySelector('.notice'), 'script-only fallback');
    document.body.textContent = 'reader cases OK';
} catch(e) { document.body.textContent = e.toString(); }
