// Compare the native renderer with the five original opaque black emission plates.
// Use a reference-defined mask so lost filaments cannot disappear from the score.
const fs = require('node:fs');
const {execFileSync} = require('node:child_process');
const input = fs.openSync(process.argv[2] || 'out/nebula-gallery.bgra', 'r');
const profiles = fs.readFileSync('src/core/nebula_profiles.hpp','utf8').replace(/\r/g,'');
const size = 1254;
let offset = 0;
for (const name of ['butterfly','helix','catseye','hourglass','crab']) {
    const half = Number(profiles.split('// ' + name + '\n')[1].match(/\{(\d+),/)[1]);
    const side = half*2;
    const frame = Buffer.alloc(side*side*4);
    const ref = execFileSync('ffmpeg', ['-v','error','-i','assets/nebula-' + name + '.png',
        '-f','rawvideo','-pix_fmt','bgra','-'], {maxBuffer: 8e6});
    const mask = [];
    for (let y=0; y<size; ++y) {
        for (let x=0; x<size; ++x) {
            const j=4*(y*size+x);
            if (Math.max(ref[j],ref[j+1],ref[j+2]) >= 10)
                mask.push(j);
        }
    }
    const scores = [];
    for (let step=-1; step<8; ++step) {
        if (fs.readSync(input,frame,0,frame.length,offset) !== frame.length)
            throw Error('Incomplete frame');
        offset+=frame.length;
        let error=0, count=0;
        for (const j of mask) {
            const x=j/4%size-size/2, y=Math.floor(j/4/size)-size/2;
            if (step>=0 && Math.abs(x)<105 && Math.abs(y)<123) continue; // live demo item
            const k=4*((y+half)*side+x+half);
            for (let c=0;c<3;c++)
                error+=Math.abs(frame[k+c]-ref[j+c]);
            ++count;
        }
        const score=100*(1-error/(3*count*255));
        scores.push(score.toFixed(2));
        if (count < 100000 || !(score >= 98)) process.exitCode=1;
    }
    console.log(name, 'reference pixels',mask.length,'rest',scores[0],'open',scores.slice(1).join(' '));
}
if (offset !== fs.fstatSync(input).size) throw Error('Unexpected sample length');
fs.closeSync(input);
