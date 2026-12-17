function check(value, msg) {
    if (!value) throw Error(msg);
}
function sample(source, theme, mode='auto') {
    const result = Reader.render(source, 'https://example.org/posts/page', mode);
    const doc = new DOMParser().parseFromString(result,'text/html');
    check(doc.body.dataset.theme === theme, 'theme '+theme);
    check(doc.querySelectorAll('button').length === 3 && doc.querySelector('header .theme')?.value === mode, 'actions');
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
    const styled = sample('<article class="product_page"><p class="price_color">€ 7</p></article>','blog','blog');
    check(styled.querySelector('.theme').dataset.detected === 'shop'
        && styled.querySelector('.price').textContent === '€ 7', 'price survives a theme override');
    const jsonLD = value => '<script type="application/ld+json">'+JSON.stringify(value)+'<\/script>';
    const article = {'@type':'https://schema.org/NewsArticle',headline:'Edição de domingo',
        author:{name:'Vera'},datePublished:'2026-01-01',isAccessibleForFree:true,
        articleBody:'Primeiro parágrafo com <b>texto literal</b>.\nUma segunda linha de notícia.'};
    const paper = sample(jsonLD(article),'news');
    check(paper.title === article.headline && paper.querySelector('.byline').textContent.includes('Vera')
        && paper.querySelectorAll('section p').length === 2 && !paper.querySelector('b'), 'article metadata');
    for (const value of [false, 'False', undefined]) {
        const restricted = sample(jsonLD({...article,isAccessibleForFree:value}),'news');
        check(!restricted.body.textContent.includes('Primeiro parágrafo'), 'missing or restricted access');
    }
    const product = {'@type':'Product',name:'Livro',url:'livros',offers:{price:9,priceCurrency:'BRL'}};
    const offers = sample(jsonLD({'@type':'ItemList',itemListElement:[
        {'@type':'ListItem',item:product}, {...product,name:'<img>',url:'javascript:void(0)'}]}),'shop');
    check(offers.querySelectorAll('.item').length === 2 && offers.querySelectorAll('a').length === 1
        && offers.querySelector('a').href === 'https://example.org/posts/livros'
        && !offers.querySelector('img') && offers.body.textContent.includes('BRL 9'), 'structured catalog');
    const long = sample('<main><h2 id="pb-section-1">Início</h2><h2>Meio</h2>'
        + '<span></span>'.repeat(14500) + '<h2 id="pb-section-1">Fim</h2></main>','text');
    const links = [...long.querySelectorAll('.outline a')];
    check(links.length === 3 && links.every(a=>long.getElementById(a.hash.slice(1)).textContent === a.textContent)
        && !long.querySelector('.notice')?.textContent.includes('parcial'), 'long document outline');
    const huge = sample('<p>texto</p>'.repeat(8000), 'text');
    check(huge.querySelector('.notice').textContent.includes('parcial'), 'bounded output');
    const inert = sample('<title>App</title><script>throw 1<\/script><link rel=stylesheet><style>x{}<\/style><svg onload="1"></svg><iframe></iframe><a href="javascript:alert(1)" onclick="1">test</a>','text');
    check(!inert.querySelector('a[href]') && inert.querySelector('.notice'), 'script-only fallback');
    document.body.textContent = 'reader cases OK';
} catch(e) { document.body.textContent = e.toString(); }
