// The editor of a touch ring item or a schedule is editor.js (shared with the Home Assistant card). What the page has
// of its own for it:
const editorPlace = () => ({ a: "data-a", i: I, colors: D.colors, css: cssColor, hue: rgbwToHue, fromHue: hueToRgbw, rainbow: D.rainbow, fx: FX, effects: fxMore(), clock: true, sound: soundName,
  ring: S.items ? S.items.ring.map((it, i) => [i, it]).filter(([, it]) => it.used).map(([i, it]) => [i, it.name]) : [], item: (i) => S.items.ring[i], events: !!(S.items && S.items.step_events) });
const editor = () => EDITOR.draw(S.edit, editorPlace());
async function readPreview(body) {
  const r = await fetch("/api/do", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) });
  return r.json();
}
function picker() {
  const s = S.edit.step;
  return `<button class="nonebtn ${s.uri ? "" : "sel"}" data-a="picknone">${I.mute}No sound</button>${S.preview.controls("data-a")}${soundList("pick", s.uri || "")}`;
}
