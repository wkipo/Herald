"""Run the embedded setup preview against generated room controls in headless Chrome."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CHROME = (shutil.which("google-chrome") or shutil.which("chromium") or
          "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome")


@unittest.skipUnless(os.environ.get("HERALD_TEST_BROWSER") == "1", "Set HERALD_TEST_BROWSER=1 to run Chrome")
@unittest.skipUnless(Path(CHROME).is_file(), "Requires a local Chromium browser")
class PreviewTest(unittest.TestCase):
    def test_edit_and_test_modes(self):
        script = (ROOT / 'setup_preview.h').read_text().split('R"preview(')[1].split(')preview"')[0]
        html = """<!doctype html><meta charset="utf-8"><form>
<select id="room_cnt" name="room_cnt"><option>1</option><option selected>2</option></select>
<select id="local_room" name="local_room"><option>0</option><option>1</option></select>
<input name="temp_step" value="1"><input name="eco_temp" value="15"><input name="comfort_temp" value="24">"""
        for r in range(2):
            html += f"""
<div id="room_{r}" class="room-section"><h3></h3>
<label>Name</label><input name="r{r}_name" value="Office">
<div><input type="checkbox" name="r{r}_thermo" {'checked' if r == 0 else ''}></div>
<div id="r{r}_th_row"><input name="r{r}_th_id"></div>
<label>Temperature</label><input name="r{r}_temp">
<label>Humidity</label><input name="r{r}_humid">
<label>Count</label><select name="r{r}_ecnt"><option>{4 if r == 0 else 8}</option></select>"""
            for i in range(8):
                prefix = f"r{r}e{i}_"
                html += f"""
<div class="entity-row" id="r{r}_e{i}">
<input name="{prefix}nm"><input name="{prefix}id">
<input name="{prefix}ic" value="1"><input name="{prefix}tp" value="0">
<input name="{prefix}dm" type="checkbox" checked></div>"""
            html += "</div>"
        html += "<script>" + script + r"""
const get = s => document.querySelector(s);
function expect(value, message) { if(!value) throw Error(message); }
const count = () => document.querySelectorAll('#glass .tile').length;
expect(count()===4,'thermostat room');
get('#glass .tile').click();
const nameField=get('[name=r0e0_nm]');
expect(nameField.offsetWidth && !get('[name=r0e1_nm]').offsetWidth,'single tile editor');
nameField.value='<b>Kitchen</b>';
nameField.dispatchEvent(new Event('input',{bubbles:true}));
expect(get('.tile span').textContent===nameField.value && !get('.tile b'),'escaped preview');
get('.reading').click();
expect(get('[name=r0_temp]').offsetWidth,'temperature editor');
get('#testMode').click();
get('.tile').click();
expect(!get('#dimmer').hidden,'dimmer');
get('.eco').click();
get('.adjust button:last-child').click();
expect(get('.target').textContent.endsWith('16.0°'),'custom step');
get('.comfort').click();
expect(get('.target').textContent.endsWith('24.0°'),'custom preset');
get('.bar').click();
expect(count()===8,'room change');
get('#room_cnt').value='1';
get('#room_cnt').dispatchEvent(new Event('change',{bubbles:true}));
expect(count()===4,'room count');
get('#editMode').click();
expect(new FormData(document.querySelector('form')).get('r0e0_nm')===nameField.value,'form data');
document.body.dataset.passed='yes';
</script></form>"""
        with tempfile.TemporaryDirectory() as directory:
            page = Path(directory) / "preview.html"
            page.write_text(html)
            result = subprocess.run([CHROME, "--headless", "--disable-gpu",
                                     "--user-data-dir=" + directory, "--dump-dom", page.as_uri()],
                                    capture_output=True, text=True, timeout=30)
            self.assertIn('data-passed="yes"', result.stdout, result.stderr[-500:])
