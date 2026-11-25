'use strict';

const assert = require('node:assert/strict');
const { findWebFontFaces } = require('../tools/we_web_font_faces.cjs');

assert.deepEqual(findWebFontFaces(String.raw`
  @charset "utf-8";
  @import url(other.css);
  @layer custom;
  /* @font-face { font-family: Comment; src: url(no.ttf) } */
  .demo { content: "@font-face { font-family: String; src: url(no.ttf) }"; }
  @media print { @font-face { font-family: Print; src: url(no.ttf) } }
  @supports (display: grid) { @layer nested {
    @font-face { font-family: Nested; src: url(no.ttf) }
  } }
  @FONT-FACE/**/{
    FONT-FAMILY: "Document; { Font }";
    font-weight: NoRmAl;
    font-style: normal;
    font-stretch: normal;
    src: local("Local, Font"), url("fonts/a (1).otf?v=1;2") format("opentype"),
      /* fallback */ url(fonts/font.ttf#name)/**/format(truetype);
  }
  @font-face {
    font-family: Multi/**/ Word   Font;
    font-weight: 400;
    font-stretch: 100%;
    src: url("file:///wallpaper/fonts/a%20b.ttf"),
      url('data:font/ttf;base64,actual-data'), url('https://example.org/font.ttf'),
      url('unsupported.ttf') format('embedded-opentype');
  }
`), [
  { family: 'Document; { Font }', sources: ['fonts/a (1).otf?v=1;2', 'fonts/font.ttf#name'] },
  { family: 'Multi Word Font', sources: [
    'file:///wallpaper/fonts/a%20b.ttf', 'data:font/ttf;base64,actual-data', 'https://example.org/font.ttf',
  ] },
]);

assert.deepEqual(findWebFontFaces(String.raw`
  @font-face unexpected { font-family: Wrong Prelude; src: url(no.ttf); }
  @font-face { font-family: Italic; font-style: italic; src: url(no.ttf); }
  @font-face { font-family: Bold; font-weight: 400 700; src: url(no.ttf); }
  @font-face { font-family: Narrow; font-stretch: condensed; src: url(no.ttf); }
  @font-face { font-family: Subset; unicode-range: U+0-7F; src: url(no.ttf); }
  @font-face { font-family: Variable; src: var(--font); }
  @font-face { font-family: Empty; src: local("Only Local"); }
  @font-face { font-family: Escaped URL; src: url(no\\ space.ttf); }
  @font-face { font-family: Escaped Variant; font-\\73 tyle: italic; src: url(no.ttf); }
  @font-face { font-family: Comments In URL; src: url(/* comment */"no.ttf"); }
  @font-face { font-family: Important; src: url(no.ttf), url(also-no.ttf) !important; }
  @font-face { font-family: Duplicate; font-family: Again; src: url(no.ttf); }
  @font-face { font-family: First, Second; src: url(no.ttf); }
  @font-face { font-family: Missing End; src: url(no.ttf);
`), []);

const normal = '@font-face { font-family: Test; src: url(ok.ttf) }';
assert.deepEqual(findWebFontFaces('\ufeff<!-- -->' + normal), [{ family: 'Test', sources: ['ok.ttf'] }]);
assert.equal(findWebFontFaces(normal.repeat(70)).length, 64);
assert.deepEqual(findWebFontFaces(normal + ' '.repeat(1024 * 1024)), []);
assert.deepEqual(findWebFontFaces('@font-face { font-family: Long; src: url(' + 'a'.repeat(4097) + '); }'), []);
assert.deepEqual(findWebFontFaces('@font-face { font-family: Many; src: ' + 'url(a),'.repeat(16) + 'url(b); }'), []);
