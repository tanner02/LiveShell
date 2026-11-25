'use strict';

// Match comments and strings before URL functions so their contents stay literal.
const cssUrls = /\/\*[\s\S]*?(?:\*\/|$)|"(?:\\[\s\S]|[^"\\])*"|'(?:\\[\s\S]|[^'\\])*'|(?<![\w\u0080-\uffff\\-])url\(\s*(?:"((?:\\[\s\S]|[^"\\])*)"|'((?:\\[\s\S]|[^'\\])*)'|([^\s"'()\\]*))\s*\)/gi;

function resolveStylesheetPath(reference, name, safeName) {
  const path = decodeURIComponent(reference.split(/[?#]/, 1)[0]);
  if (!path || /^\//.test(path) || /[\\\x00-\x1f\x7f]|^[a-z][a-z0-9+.-]*:/i.test(path)) {
    throw Error('expected a relative project path');
  }
  const parts = name.split('/').slice(0, -1);
  for (const segment of path.split('/')) {
    if (!segment || segment === '.') continue;
    if (segment === '..') {
      if (!parts.length) throw Error('path escapes the project root');
      parts.pop();
    } else parts.push(segment);
  }
  return safeName(parts.join('/'));
}

function resolveStylesheetUrls(source, name, { safeName, warn }) {
  let invalid = false, usesVirtualUrls = false;
  const css = source.replace(cssUrls, (token, double, single, unquoted) => {
    const reference = double ?? single ?? unquoted;
    if (!reference || /^(?:[a-z][a-z0-9+.-]*:|[#?/])/i.test(reference) || reference.includes('\\')) return token;
    try {
      const suffix = reference.search(/[?#]/);
      const resource = resolveStylesheetPath(reference, name, safeName).split('/').map(encodeURIComponent).join('/');
      const query = suffix < 0 ? '' : reference.slice(suffix).replace(/["<>\x00-\x1f\x7f]/g, encodeURIComponent);
      usesVirtualUrls = true;
      return 'url("file:///wallpaper/' + resource + query + '")';
    } catch {
      invalid = true;
      return 'url("about:invalid")';
    }
  });
  if (invalid) warn('Skipped a malformed or out-of-project URL in stylesheet ' + name + '.');
  return { css, usesVirtualUrls };
}

function inlineStylesheet(css, attrs) {
  let tag = '<style';
  for (const name of ['media', 'type']) {
    if (attrs[name] === undefined) continue;
    const escaped = attrs[name].replaceAll('&', '&amp;').replaceAll('"', '&quot;')
      .replaceAll('<', '&lt;').replaceAll('>', '&gt;');
    tag += ' ' + name + '="' + escaped + '"';
  }
  return tag + '>' + css + '</style>';
}

function rewriteDocumentTags(html, { linked, inline, base, script }) {
  // Match the host's documentTags rules for quoted attributes and inert markup.
  const tags = /<!--[\s\S]*?(?:-->|$)|<[!?](?:[^"'<>]|"[^"]*"|'[^']*')*>|<(\/?)([a-z][a-z0-9:-]*)(?=[\s/>])((?:[^"'<>]|"[^"]*"|'[^']*')*)>|<script(?=[\s/>]|$)/gi;
  const rawTags = /^(?:script|style|title|textarea|xmp|iframe|noembed|noframes)$/;
  const parts = [];
  let start = 0, templates = 0, inHead = false, match;
  while ((match = tags.exec(html))) {
    const [opening, closing, name, attrs] = match;
    if (!name) {
      if (script && !templates && opening.toLowerCase() === '<script') {
        throw Error('Unparsed script tag unsupported');
      }
      continue;
    }
    const tag = name.toLowerCase();
    if (tag === 'template') {
      templates = Math.max(0, templates + (closing ? -1 : 1));
      continue;
    }
    if (!templates && tag === 'head') inHead = !closing;
    if (!templates && tag === 'body') inHead = false;
    if (closing) continue;
    if (tag === 'plaintext') break;

    let replacement;
    if (rawTags.test(tag)) {
      const endTag = new RegExp('</' + tag + '\\s*>', 'gi');
      endTag.lastIndex = tags.lastIndex;
      const end = endTag.exec(html);
      if (!end) {
        if (script && !templates && tag === 'script') throw Error('Unparsed script tag unsupported');
        break;
      }
      if (!templates) {
        const rewrite = tag === 'style' ? inline : tag === 'script' ? script : undefined;
        replacement = rewrite?.(opening, attrs, html.slice(tags.lastIndex, end.index), end[0]);
      }
      tags.lastIndex = endTag.lastIndex;
    } else if (!templates && tag === 'link') {
      replacement = linked?.(opening, attrs);
    } else if (!templates && inHead && tag === 'base') {
      base?.(attrs);
    }
    if (replacement === undefined) continue;
    parts.push(html.slice(start, match.index), replacement);
    start = tags.lastIndex;
  }
  return parts.length ? parts.join('') + html.slice(start) : html;
}

module.exports = { resolveStylesheetPath, resolveStylesheetUrls, inlineStylesheet, rewriteDocumentTags };
