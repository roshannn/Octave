export async function startPlayback(ctx, streams, destinations, report, showDelay) {
    const {default: createReceiver} = await import('./receiver.mjs');
    const wasm = await createReceiver();
    const scratch = wasm._malloc(1275);
    const receivers = streams.map(() => wasm._playback_create());
    let tick = 0, next = ctx.currentTime + 0.04, remaining = 0, recoveredAt = -1, timer;
    let jitterUntil=0;
    const delayed = new Map();
    const frameIndex=[0,0,0], due=[0,0,0]; let skew=0;
    function deliver(i, frame, age=0) {
        const packet = streams[i][frame % streams[i].length];
        wasm.HEAPU8.set(packet, scratch);
        if (!wasm._playback_push_at(receivers[i], frame, scratch, packet.length,age)) throw Error('Receiver rejected an Opus packet.');
    }
    function pump() {
        next = Math.max(next, ctx.currentTime + 0.005);
        while (next < ctx.currentTime + 0.08) {
            for (let i = 0; i < streams.length; ++i) {
                if (Math.round(due[i])<=tick*480) {
                    const frame=frameIndex[i]++, age=tick*480-Math.round(due[i]);
                    due[i]+=960/(1+(i===0?skew:0)/1e6);
                    if (i === 0 && remaining > 0) {
                        if (--remaining === 0) recoveredAt = tick + 6;
                    } else if(i===0 && tick<jitterUntil && frame%2===0) {
                        delayed.set(tick+8,[frame,age]);
                    } else deliver(i,frame,age);
                }
                if(i===0 && delayed.has(tick)){deliver(0,...delayed.get(tick));delayed.delete(tick);}
                const offset = wasm._playback_render(receivers[i]) >>> 1;
                const buffer = ctx.createBuffer(1, 480, 48000);
                const channel = buffer.getChannelData(0);
                for (let n = 0; n < channel.length; ++n) channel[n] = wasm.HEAP16[offset+n] / 32768;
                const source = ctx.createBufferSource();
                source.buffer = buffer; source.connect(destinations[i]); source.start(next);
            }
            if (tick === recoveredAt) { recoveredAt = -1; report('A resumed after three dropped packets. B and C kept receiving packets.'); }
            if(tick%10===0) showDelay(receivers.map(r=>wasm._playback_delay_ms(r)),receivers.map(r=>wasm._playback_ppm(r)));
            ++tick; next += 0.01;
        }
    }
    function stop() {
        clearInterval(timer);
        for (const receiver of receivers.splice(0)) wasm._playback_destroy(receiver);
        wasm._free(scratch);
    }
    try { pump(); } catch (error) { stop(); throw error; }
    timer = setInterval(() => { try { pump(); } catch (error) { clearInterval(timer); report(error.message); } }, 20);
    return {stop, setSkew(ppm){skew=ppm;}, jitter(){jitterUntil=tick+300;report('Jitter test: delaying alternate A packets by 80 ms for three seconds.');}, drop() { if (!remaining && recoveredAt < 0) { remaining = 3; report('Dropping three packets from A.'); } }};
}
