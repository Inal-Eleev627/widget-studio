// Compare native BGRA frames with the source plates at their original pixel scale.
// No reference File Explorer labels, thumbnails or titles enter the color score.
const { readFileSync } = require('node:fs');
const { execFileSync } = require('node:child_process');
const frames = readFileSync(process.argv[2] || 'out/solar.bgra');
let offset = 0;
const plates = [
    { name: 'nova', closed: [200, 506], open: [931, 492], diameter: 1280,
      sky: [[0, 5, 12, 30], [300, 6, 18, 44], [500, 9, 30, 71], [580, 16, 43, 98],
            [650, 32, 66, 138], [750, 100, 134, 200], [808, 30, 69, 134], [940, 21, 44, 90]] },
    { name: 'eclipse', closed: [235, 512], open: [957, 499], diameter: 1160,
      sky: [[0, 11, 11, 15], [300, 17, 16, 19], [440, 31, 26, 28], [550, 57, 41, 36],
            [600, 78, 53, 44], [666, 131, 80, 52], [716, 143, 89, 55], [780, 37, 30, 30], [940, 18, 16, 20]] },
];
// Interpolate the sky from unobstructed strips of the original landscape.
function background(plate, y) {
    const rows = plate.sky;
    const i = rows.findIndex(row => row[0] >= y);
    if (i <= 0) return rows[i ? rows.length - 1 : 0].slice(1);
    const a = rows[i - 1], b = rows[i];
    return [1, 2, 3].map(c => a[c] + (b[c] - a[c]) * (y - a[0]) / (b[0] - a[0]));
}
for (const plate of plates) {
    const reference = execFileSync('ffmpeg', ['-v', 'error', '-i', 'assets/' + plate.name + '.png',
        '-f', 'rawvideo', '-pix_fmt', 'bgra', '-'], {maxBuffer: 8e6});
    for (let step = -1; step < 12; step++) {
        const time = step < 0 ? null : step * .5;
        const open = time !== null;
        const [cx, cy] = open ? plate.open : plate.closed;
        const side = open ? plate.diameter : 300;
        let count = 0, error = 0;
        for (let y = 0; y < side; y++) {
            const v = cy + y - side / 2;
            if (v < 0 || v >= 1024) continue;
            const sky = background(plate, v);
            for (let x = 0; x < side; x++) {
                const u = cx + x - side / 2;
                if (u < 0 || u >= 1536) continue;
                if (open && ((u > 620 && u < 1310 && v > 300 && v < 780) ||
                             (u > 818 && u < 1106 && v > 154 && v < 275))) continue;
                const pos = offset + 4 * (y * side + x);
                const alpha = frames[pos + 3] / 255;
                if (alpha < .1) continue;
                for (let c = 0; c < 3; c++) {
                    const value = frames[pos + c] + (1 - alpha) * sky[2 - c];
                    error += Math.abs(value - reference[4 * (1536 * v + u) + c]);
                }
                count++;
            }
        }
        offset += 4 * side * side;
        const mae = error / (3 * count), score = 100 * (1 - mae / 255);
        console.log(plate.name, open ? time + 's' : 'rest', count, 'pixels, MAE', mae.toFixed(3),
                    'RGB similarity', score.toFixed(2) + '%');
        if (count < (open ? 300000 : 24000) || !(score >= 98)) process.exitCode = 1;
    }
}
if (offset !== frames.length) throw Error('Unexpected solar sample size');
