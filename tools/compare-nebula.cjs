// Run from the repository root after drop_render_tests --nebula-samples out/nebula-samples.bgra.
// ffmpeg only decodes the reference PNGs. The measured frames come from the D3D renderer.
const {execFileSync} = require('node:child_process');
const {readFileSync} = require('node:fs');

function decode(name) {
    return execFileSync('ffmpeg', ['-v', 'error', '-i', 'assets/' + name,
        '-f', 'rawvideo', '-pix_fmt', 'bgra', '-'], {maxBuffer: 12e6});
}

const pixels = readFileSync(process.argv[2] || 'out/nebula-samples.bgra');
const reference = decode('nebula-emission.png');
const small = decode('nebula-rest.png');
const sky = decode('nebula-sky.png');
if (pixels.length !== 4 * (320 ** 2 + 3 * 1424 ** 2))
    throw new Error('Expected one resting and three expanded frames at source scale.');

function compare(frame) {
    const full = frame !== 0;
    const source = full ? reference : small;
    const [side, width, height, cx, cy] = full ? [1424, 1536, 1024, 955, 500] : [320, 312, 228, 168, 120];
    const start = full ? 320 ** 2 + (frame - 1) * side ** 2 : 0;
    let count = 0, error = 0;
    for (let y = 0; y < side; y++) {
        const v = cy + y - side / 2;
        if (v < 0 || v >= height) continue;
        for (let x = 0; x < side; x++) {
            const u = cx + x - side / 2;
            if (u < 0 || u >= width) continue;
            // Keep the original file grid and title out of the color comparison.
            if (full && ((u > 615 && u < 1310 && v > 280 && v < 803) ||
                         (u > 695 && u < 1200 && v > 133 && v < 280))) continue;
            const j = 4 * (start + y * side + x);
            const alpha = pixels[j + 3] / 255;
            if (alpha < .10) continue;
            const index = 4 * (v * width + u);
            for (let c = 0; c < 3; c++) {
                const background = full ? sky[index + c] :
                    [38, 18, 23][c] + [39, 22, 38][c] * (v / height) ** 2.2;
                const actual = pixels[j + c] + (1 - alpha) * background;
                error += Math.abs(source[index + c] - actual);
            }
            count++;
        }
    }
    if (!count) throw new Error('No visible pixels');
    const mae = error / (3 * count);
    console.log(full ? 'Expanded ' + (frame * .61).toFixed(2) + ' s' : 'Rest',
                count, 'pixels, MAE', mae.toFixed(3), 'RGB similarity', (100 * (1 - mae / 255)).toFixed(2) + '%');
}

for (let frame = 0; frame < 4; frame++) compare(frame);
