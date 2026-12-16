'use strict';

// All remote markup stays in an inert template. Build a small allowlist of
// fresh nodes. Never insert a node from the original page into a live DOM.
const Reader = (() => {
    const inert = document.implementation.createHTMLDocument('');
    const themes = {blog:'Blog', news:'Jornal', shop:'Loja', resume:'Currículo', text:'Leitura'};
    const clean = s => (s || '').replace(/\s+/g, ' ').trim();
    function safeURL(value, base) {
        if (!value || value.length > 4096) return '';
        try {
            const url = new URL(value, base);
            return /^https?:$/.test(url.protocol) && !url.username && !url.password ? url.href : '';
        } catch { return ''; }
    }
    function el(tag, text, cls) {
        const node = inert.createElement(tag);
        if (text) node.textContent = text;
        if (cls) node.className = cls;
        return node;
    }
    function schemas(root) {
        const results = [];
        function visit(data, depth) {
            if (!data || typeof data !== 'object' || depth > 5 || results.length >= 50) return;
            if (Array.isArray(data)) {
                for (const item of data.slice(0,50)) visit(item, depth+1);
            } else {
                if (data['@type']) results.push(data);
                visit(data['@graph'], depth+1);
                visit(data.mainEntity, depth+1);
            }
        }
        for (const block of Array.from(root.querySelectorAll('script[type="application/ld+json"]')).slice(0,12)) {
            if (block.textContent.length > 200000) continue;
            try { visit(JSON.parse(block.textContent), 0); } catch { /* malformed metadata */ }
        }
        return results;
    }
    function render(html, address, mode) {
        const template = inert.createElement('template');
        template.innerHTML = html;
        const root = template.content;
        const text = selector => clean(root.querySelector(selector)?.textContent);
        const meta = key => clean(root.querySelector('meta[property="'+key+'"],meta[name="'+key+'"]')?.content);
        const data = schemas(root);
        const schema = type => data.find(d => [d['@type']].flat().includes(type));
        const product = schema('Product');
        const base = safeURL(root.querySelector('base')?.getAttribute('href'),address) || address;
        const title = clean(typeof product?.name === 'string' ? product.name : '')
            || text('main h1,article h1') || text('h1') || meta('og:title') || text('title');
        const headings = Array.from(root.querySelectorAll('h2,h3')).slice(0,30)
            .map(n => clean(n.textContent)).join(' ');
        const kind = (meta('og:type')+' '+(root.querySelector('[itemtype]')?.getAttribute('itemtype') || '')).toLowerCase();
        const items = root.querySelectorAll('.product_pod,.product-card,.product-item,[data-product-id],[itemtype$="/Product"]');
        const prices = root.querySelectorAll('[itemprop="price"],.price,.price_color,.product-price,[data-price]');
        const catalog = items.length > 1 || (!product && prices.length > 1);
        const newsLinks = root.querySelectorAll('a[href*="/noticia/"],a[href*="/noticias/"],a[href*="/news/"]');
        const reference = /getting.started|tutorial|documentation|documentação/i.test(meta('article:section'))
            || root.querySelector('#mw-content-text,[itemtype$="/TechArticle"]') || schema('TechArticle');
        let theme = 'text';
        if (product || /product/.test(kind) || meta('product:price:amount') || root.querySelector('[itemprop="price"]')
            || (prices.length && (items.length || root.querySelector('.product_main,.product-detail,.product_page'))))
            theme = 'shop';
        else if (schema('NewsArticle') || /newsarticle/.test(kind)
            || (!reference && (newsLinks.length >= 4 || meta('article:section'))))
            theme = 'news';
        else if (/curr[ií]culo|résumé|\bresume\b|curriculum vitae/i.test(title)
            || (/experi[eê]ncia|experience/i.test(headings) && /formaç[aã]o|education|habilidades|skills/i.test(headings)))
            theme = 'resume';
        else if (!reference && (schema('BlogPosting') || schema('Article') || /article|blog/.test(kind) || root.querySelector('article')))
            theme = 'blog';
        if (Object.hasOwn(themes, mode)) theme = mode;
        const offers = Array.isArray(product?.offers) ? product.offers[0] : product?.offers;
        const field = (obj,k) => ['string','number'].includes(typeof obj?.[k]) ? clean(String(obj[k])) : '';
        const price = field(offers,'price') || meta('product:price:amount') ||
            clean(prices[0]?.getAttribute('content') || prices[0]?.getAttribute('data-price') || prices[0]?.textContent);
        const currency = field(offers,'priceCurrency') || meta('product:price:currency');
        const description = field(product,'description') || meta('description') || meta('og:description');
        const byline = [meta('author') || text('[rel=author]'), meta('article:published_time')?.slice(0,10) || text('time')]
            .filter(Boolean).join('   ·   ');
        root.querySelectorAll('title,script,style,noscript,template,link,meta,iframe,object,embed,canvas,svg,nav,footer,aside,form,button,input,textarea,select,[hidden],[aria-hidden="true"],[role=navigation],[role=banner],[role=dialog],.advertisement,.cookie-banner').forEach(n=>n.remove());
        const main = root.querySelector('main,[role=main]') || root.querySelector('#content,#content_inner,#main,#main-front') || root;
        const articles = main.querySelectorAll('article');
        const collection = catalog && articles.length > 1 && articles[0].closest('ul,ol');
        const source = main.querySelector('#mw-content-text') || (collection && collection.contains(articles[articles.length-1]) ? collection : null)
            || (articles.length > 1 ? main
            : main.querySelector('[itemprop=articleBody]') || articles[0] || main);
        const body = el('body');
        body.id = 'pb-leitura-v1';
        body.dataset.theme = theme;
        const bar = el('header');
        const brand = el('div','Leitura','brand');
        const hostname = new URL(address).hostname;
        const host = el('span',hostname,'host');
        const toggle = el('button','Abrir original','original');
        const remember = el('button','Sempre original aqui','remember');
        bar.append(brand,host,remember,toggle);
        const page = el('main');
        const tag = el('div',themes[theme],'kind');
        page.append(tag,el('h1',(title || hostname).slice(0,300)));
        if (byline && articles.length <= 1 && !catalog) page.append(el('div',byline.slice(0,240),'byline'));
        if (theme === 'shop' && price && !catalog) page.append(el('div',clean(currency+' '+price).slice(0,80),'price'));
        const copy = el(['ul','ol'].includes(source.localName) ? source.localName : 'section');
        let count = 0, pictures = 0, partial = false;
        const allowed = new Set('p h2 h3 h4 ul ol li blockquote pre code em strong b i a br hr figure figcaption time table thead tbody tr th td dl dt dd'.split(' '));
        function walk(node, parent, depth) {
            if (++count > 14000) return;
            if (depth > 55) { partial = true; return; }
            if (node.nodeType === 3) {
                if (clean(node.data) || parent.childNodes.length) parent.append(node.data);
                return;
            }
            if (node.nodeType !== 1 && node !== source) return;
            const name = node.localName || '';
            if (theme === 'shop' && !catalog && node === prices[0] && clean(node.textContent) === price) return;
            if (node !== source && name === 'h1' && clean(node.textContent) === title
                && !node.closest('a') && !node.querySelector('a')) return;
            if (name === 'img') {
                if (pictures >= 12 || !node.closest('article,main,figure,[role=main]')) return;
                const src = safeURL(node.getAttribute('data-src') || node.getAttribute('src'),base);
                if (!src || (address.startsWith('https:') && !src.startsWith('https:'))) return;
                const img = el('img');
                img.alt = (node.getAttribute('alt') || '').slice(0,200);
                img.loading = 'lazy';
                img.decoding = 'async';
                img.referrerPolicy = 'no-referrer';
                img.setAttribute('src',src);
                parent.append(img);
                ++pictures;
                return;
            }
            let dest = parent;
            if (node !== source && (allowed.has(name) || name === 'h1' || name === 'article' || name === 'div')) {
                const tag = name === 'h1' ? 'h2' : name;
                dest = el(tag);
                if (/^h[2-4]$/.test(tag) && node.id && node.id.length <= 160 && node.id !== body.id)
                    dest.id = node.id;
                if (tag === 'a') {
                    const url = safeURL(node.getAttribute('href'),base);
                    if (url) dest.setAttribute('href',url);
                }
                if (theme === 'shop' && catalog && name === 'article') dest.className = 'item';
                parent.append(dest);
            }
            for (const child of node.childNodes) {
                if (count > 14000) break;
                walk(child,dest,depth+1);
            }
        }
        walk(source,copy,0);
        const contents = clean(copy.textContent);
        if (description && contents.length < 140 && !contents.includes(description))
            page.append(el('p',description.slice(0,1500),'summary'));
        if (contents.length < 40 && !description && !price) {
            page.append(el('p','Pouco conteúdo no HTML. Abra o original para carregar os recursos interativos.','notice'));
        }
        page.append(copy);
        if (partial || count > 14000) page.append(el('p','Prévia parcial. Abra o original para continuar.','notice'));
        body.append(bar,page);
        // Serialize inert, newly created elements only. No event attributes,
        // application data, executable script, original CSS or embedded forms.
        const titleNode = el('title',(title || hostname).slice(0,300));
        return '<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">'
            + titleNode.outerHTML+'</head>'+body.outerHTML+'</html>';
    }
    return {render};
})();
