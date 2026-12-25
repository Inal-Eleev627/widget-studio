// Run from the repository root. sharp is only needed by this offline comparison.
const sharp = require('sharp');
const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const { execFileSync } = require('node:child_process');
const contours = require('../tests/drop-contours.json');

async function compare(temp) {
  const output = process.argv[2] || 'out/comparison';
  fs.mkdirSync(output, { recursive: true });
  execFileSync(path.resolve('out/windows-x64/bin/Release/drop_render_tests.exe'), [temp]);
  const bg = await sharp('assets/lake.png').resize(800, 800).removeAlpha().raw().toBuffer();
  const ref = await sharp('docs/design/drop-space.png').removeAlpha().raw().toBuffer();
  if (ref.length !== 1672 * 941 * 3) throw Error('Unexpected reference size');
  const results = [];
  for (const [step, left, top] of [[0, 8, 56], [40], [100, 858, 59]]) {
    const raw = fs.readFileSync(path.join(temp, step + '.bgra'));
    const rgb = Buffer.alloc(800 * 800 * 3);
    const radii = contours[step];
    let sum = 0, count = 0;
    for (let i = 0; i < 800 * 800; i++) {
      const x = i % 800, y = Math.floor(i / 800);
      const alpha = raw[i * 4 + 3];
      // Union of the frozen design silhouette and every visible rendered pixel.
      const dx = x - 399.5, dy = y - 399.5;
      const a = Math.atan2(dy, dx) * 64 / Math.PI + 128;
      const k = Math.floor(a), f = a - k;
      const radius = radii && (radii[k % 128] * (1 - f) + radii[(k + 1) % 128] * f);
      const score = radii && (alpha || Math.hypot(dx, dy) <= radius);
      for (let c = 0; c < 3; c++) {
        const value = Math.min(255, Math.round(raw[i * 4 + 2 - c] + bg[i * 3 + c] * (1 - alpha / 255)));
        rgb[i * 3 + c] = value;
        if (score) {
          sum += Math.abs(value - ref[((y + top) * 1672 + x + left) * 3 + c]);
          count++;
        }
      }
    }
    await sharp(rgb, { raw: { width: 800, height: 800, channels: 3 } })
      .png().toFile(path.join(output, 'drop-' + step + '.png'));
    if (!radii) continue; // no reference for intermediate motion
    const mae = sum / count;
    const similarity = 100 * (1 - mae / 255);
    results.push({step, pixels: count / 3, mae, similarity});
    if (!(similarity >= 98)) process.exitCode = 1;
  }
  console.table(results);
  fs.writeFileSync(path.join(output, 'scores.json'), JSON.stringify(results, null, 2));
}
const temp = fs.mkdtempSync(path.join(os.tmpdir(), 'widget-render-'));
compare(temp).finally(() => fs.rmSync(temp, {recursive: true, force: true}));
