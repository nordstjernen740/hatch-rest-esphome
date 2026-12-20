// Shared by the page and the card. Each new picker starts on this device. The level belongs to
// the picker, never to the step. A failed local preview must never switch on a room speaker.
class SoundPreview {
  constructor(volume, read, redraw, say) {
    this.volume = volume;
    this.read = read;
    this.redraw = redraw;
    this.say = say;
    this.hatch = false;
    this.job = null;
  }
  controls(action) {
    const phone = '<svg aria-hidden="true" viewBox="0 0 24 24"><rect x="6" y="2" width="12" height="20" rx="2.5"/><path d="M11 18.5h2"/></svg>';
    const lamp = '<svg aria-hidden="true" viewBox="0 0 24 24"><path d="M4.3 18 6 6Q6.4 3 12 3t6 3l1.7 12Q20.1 21 12 21t-7.7-3Z"/><path d="M5 15q7 2 14 0M7 5q5 2 10 0"/></svg>';
    const option = (h, text) => `<button class="${this.hatch === h ? "on" : ""}" ${action}="preview-to" data-v="${h ? "hatch" : "local"}" aria-pressed="${this.hatch === h}">${text}</button>`;
    return `<div class="previewctl"><div class="destrow"><span>Preview on</span>
      <div class="seg mini" role="group" aria-label="Preview on">${option(false, phone + "This device")}${option(true, lamp + "Hatch")}</div></div>
      ${this.hatch ? `<div class="levels"><span>${this.volume ? I.vol : I.mute}</span>
        <input type="range" min="0" max="100" value="${this.volume}" style="--p:${this.volume}%" data-k="preview-vol" aria-label="Preview volume on Hatch">
        <output>${this.label()}</output></div>` : ""}</div>`;
  }
  label() { return this.volume ? this.volume + "%" : "Muted · 0%"; }
  slide(input) {
    this.volume = Number(input.value);
    input.parentNode.querySelector("output").textContent = this.label();
    input.parentNode.querySelector("span").innerHTML = this.volume ? I.vol : I.mute;
  }
  onSpeaker(playing) { return this.hatch && !!playing && playing === this.speakerKey; }
  select(value) {
    this.stop();
    this.hatch = value === "hatch";
  }
  stop() {
    const job = this.job;
    if (!job) return;
    this.job = null;
    clearTimeout(job.timer);
    document.removeEventListener("visibilitychange", job.hide);
    window.removeEventListener("pagehide", job.end);
    if (job.ctx) job.ctx.close().catch(() => {});
    if (job.audio) {
      job.audio.pause();
      job.audio.removeAttribute("src");
      job.audio.load();
    }
  }
  async play(key, uri, stream, onHatch) {
    const repeat = this.job?.key === key;
    this.stop();
    if (repeat) { this.redraw(); return; }
    if (this.hatch) {
      if (!this.volume) return this.say("Preview muted");
      this.speakerKey = key;
      return onHatch(this.volume);
    }
    const job = this.job = { key, loading: true };
    const current = () => this.job === job;
    job.end = () => { if (current()) { this.stop(); this.redraw(); } };
    job.hide = () => { if (document.hidden) job.end(); };
    const fail = (msg) => { if (current()) { job.end(); this.say(msg || "Preview unavailable on this device"); } };
    document.addEventListener("visibilitychange", job.hide);
    window.addEventListener("pagehide", job.end);
    job.timer = setTimeout(() => fail("Preview timed out"), 15000);
    this.redraw();
    try {
      if (stream) {
        // Only catalogue streams use the browser's media player. Never send a library path to a server.
        const a = job.audio = new Audio();
        a.onended = job.end;
        a.onerror = () => fail();
        a.referrerPolicy = "no-referrer";
        a.src = uri;
        await a.play();
        if (!current()) return;
        job.loading = false;
        clearTimeout(job.timer);
        job.timer = setTimeout(job.end, 5000);
        this.redraw();
        return;
      }
      if (!uri || !uri.startsWith("hatch-library:///")) return fail();
      // Resume in the tap handler, before waiting for the first chunk (mobile browsers).
      const ctx = job.ctx = new (window.AudioContext || window.webkitAudioContext)();
      await ctx.resume();
      const bytes = new Uint8Array(96000);
      let offset = 0, rate, queued = 0, end = 0;
      while (current()) {
        const piece = await this.read({ op: "preview", uri, offset });
        if (!current()) return;
        if (piece.error) return fail(piece.error.includes("does not know") ? "Update the Hatch for device previews" : piece.error);
        const raw = atob(piece.data);
        if (rate == null) rate = piece.rate;
        if (rate !== piece.rate || !Number.isInteger(rate) || (rate !== 0 && (rate < 8000 || rate > 48000)) ||
            !raw.length || raw.length > 3000 || offset + raw.length > bytes.length) return fail();
        for (let i = 0; i < raw.length; i++) bytes[offset++] = raw.charCodeAt(i);
        const last = piece.next === -1;
        if (!last && (piece.next !== offset || raw.length !== 3000 || offset === bytes.length)) return fail();
        // Queue mono chunks while the rest arrives. MP3 frames need a contiguous prefix to decode.
        if (!last && (!rate || (!queued && offset < 9000))) continue;
        let buffer;
        if (rate) {
          buffer = ctx.createBuffer(1, offset - queued, rate);
          const samples = buffer.getChannelData(0);
          for (let i = 0; i < samples.length; i++) {
            const u = bytes[queued++] ^ 255, value = (((u & 15) * 8 + 132) << ((u >> 4) & 7)) - 132;
            samples[i] = (u & 128 ? -value : value) / 32768;
          }
        } else buffer = await ctx.decodeAudioData(bytes.slice(0, offset).buffer);
        if (!current()) return;
        const node = ctx.createBufferSource();
        node.buffer = buffer;
        node.connect(ctx.destination);
        if (last) node.onended = job.end;
        const start = Math.max(end, ctx.currentTime);
        node.start(start, 0, Math.min(5, buffer.duration));
        end = start + buffer.duration;
        if (job.loading) { job.loading = false; this.redraw(); }
        if (last) return;
      }
    } catch (_) { fail(); }
  }
}
