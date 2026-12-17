import json
import subprocess
from pathlib import Path

PAGE = Path(__file__).resolve().parents[1] / "tools" / "listening_page.html"

HARNESS = """
let playing = null;
const audio = () => ({ currentTime: 0, paused: true, play() { this.paused = false; }, pause() { this.paused = true; } });
const button = () => { const on = new Set(); return { classList: { add: c => on.add(c), remove: c => on.delete(c), contains: c => on.has(c) } }; };
const clip = () => ({ labels: ["X", "Y"], audios: [audio(), audio()], buttons: [button(), button()] });
%s
const first = clip(), second = clip();
const shot = c => c.audios.map((a, i) => [a.currentTime, a.paused, c.buttons[i].classList.contains("on")]);
const out = [];
select(first, "X"); first.audios[0].currentTime = 7;
select(first, "Y"); out.push(shot(first));
first.audios[1].currentTime = 5;
select(first, "X"); out.push(shot(first));
select(second, "Y"); out.push(shot(first), shot(second));
console.log(JSON.stringify(out));
"""


def test_switching_version_restarts_from_the_beginning():
    page = PAGE.read_text()
    functions = page[page.index("function stopAll()") : page.index("function render()")]
    result = subprocess.run(["node", "-e", HARNESS % functions], capture_output=True, text=True, check=True)
    to_y, back_to_x, left, other = json.loads(result.stdout)
    assert to_y[0][1:] == [True, False]
    assert to_y[1] == [0, False, True]
    assert back_to_x[0] == [0, False, True]
    assert back_to_x[1][1:] == [True, False]
    assert all(paused and not on for _, paused, on in left)
    assert other[1] == [0, False, True]
