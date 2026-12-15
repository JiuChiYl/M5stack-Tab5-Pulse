// Generate the 4-bit anti-aliased text atlas used on the P4. No font engine at runtime.
const { createCanvas, GlobalFonts } = require('@napi-rs/canvas');
const fs = require('node:fs');
const root = '../../firmware/main/';
const source = fs.readdirSync(root).filter(f => /\.(cpp|hpp)$/.test(f))
  .map(f => fs.readFileSync(root + f, 'utf8')).join('');
const chars = new Set(Array.from({ length: 95 }, (_, i) => i + 32));
for (const ch of source + '°·…') if (ch.charCodeAt(0) > 126) chars.add(ch.charCodeAt(0));
for (const [family, file, alias] of [
  ['manrope', '700Bold/Manrope_700Bold.ttf', 'PulseLatin'],
  ['noto-sans-sc', '500Medium/NotoSansSC_500Medium.ttf', 'PulseCN']
]) {
  const dir = 'node_modules/@expo-google-fonts/' + family + '/';
  if (!GlobalFonts.registerFromPath(dir + file, alias)) throw Error(file);
  fs.copyFileSync(dir + 'LICENSE_FONT', family + '-OFL.txt');
}
const ctx = createCanvas(128, 128).getContext('2d');
const headers = [], images = [];
let offset = 0;
for (const size of [18, 22, 28, 36, 52, 68]) {
  for (const code of [...chars].sort((a, b) => a - b)) {
    const ch = String.fromCharCode(code);
    if (size >= 52 && !'0123456789.-%'.includes(ch) && !(size === 68 && 'Pulse'.includes(ch))) continue;
    const cn = code > 255 && ch !== '…';
    ctx.clearRect(0, 0, 128, 128);
    ctx.font = size + 'px ' + (cn ? 'PulseCN' : 'PulseLatin');
    ctx.fillStyle = '#fff';
    ctx.fillText(ch, 10, Math.round(64 + size * (cn ? 0.36 : 0.365)));
    const pixels = ctx.getImageData(0, 0, 128, 128).data;
    let left = 128, right = -1, top = 128, bottom = -1;
    for (let i = 3; i < pixels.length; i += 4) {
      if (pixels[i] < 8) continue;
      const x = (i >> 2) & 127, y = i >> 9;
      left = Math.min(left, x); right = Math.max(right, x);
      top = Math.min(top, y); bottom = Math.max(bottom, y);
    }
    const width = Math.max(right - left + 1, 0), height = Math.max(bottom - top + 1, 0);
    const header = Buffer.alloc(16);
    header.writeUInt32LE((size << 16) | code);
    header.writeUInt32LE(offset, 4);
    header.writeInt8(left - 10, 8);
    header.writeInt8(top - 64, 9);
    header[10] = width; header[11] = height; header[12] = Math.round(ctx.measureText(ch).width);
    const image = Buffer.alloc(Math.ceil(width * height / 2));
    let p = 0;
    for (let y = top; y <= bottom; y++) for (let x = left; x <= right; x++) {
      const a = Math.round(pixels[(y * 128 + x) * 4 + 3] / 17);
      image[p >> 1] |= a << (4 * (p & 1)); p++;
    }
    images.push(image); headers.push(header);
    offset += image.length;
  }
}
const count = Buffer.alloc(4);
if (headers.length > 65535) throw Error('Glyph table exceeded the 16-bit count.');
count.writeUInt32LE(headers.length);
fs.writeFileSync(root + 'fonts.bin', Buffer.concat([count, ...headers, ...images]));
console.log(headers.length, 'glyphs,', offset, 'bytes of image data');
