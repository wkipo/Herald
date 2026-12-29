#pragma once

static const char SETUP_CONTROLS[] PROGMEM = R"herald(
<section id="updates">
<h2>Firmware updates</h2>
<p>Installed <strong id="installed"></strong> · <a href="https://github.com/wkipo/Herald/releases" target="_blank" rel="noreferrer">Release history ↗</a></p>
<label for="version">Release to check</label>
<input id="version" type="text" placeholder="Latest stable or enter v0.2.0" maxlength="24" autocomplete="off">
<select id="versions" aria-label="Published versions" hidden></select>
<button type="button" class="scan-btn" id="releases">List published versions</button>
<div class="hint">Leave blank for the latest release. Save any edits before installing.</div>
<button type="button" class="scan-btn" id="check">Check for updates</button>
<button type="button" class="scan-btn" hidden id="install">Install</button>
<p id="updateStatus" role="status"></p>
<progress id="progress" max="100" hidden></progress>
</section>
<script>
const byId = id => document.getElementById(id);
async function api(url, options = {}) {
  const response = await fetch(url, {cache:'no-store', ...options, headers:{'X-Herald':'setup', ...options.headers}});
  if (!response.ok) throw Error(await response.text() || 'Request failed');
  return response;
}
async function updateStatus(action) {
  const status = byId('updateStatus');
  const check = byId('check'), install = byId('install'), version = byId('version');
  const progress = byId('progress');
  const selected = version.value.trim();
  check.disabled = version.disabled = true;
  install.hidden = true;
  try {
    let response;
    if (action) {
      status.textContent = action === 'check' ? 'Checking release…' : 'Starting installation…';
      response = await api('/ota/'+action, {method:'POST',body:new URLSearchParams({version:selected})});
    } else response = await api('/ota/status');
    const data = await response.json();
    byId('installed').textContent = data.installed;
    const busy = ['checking','installing','restarting'].includes(data.stage);
    progress.hidden = data.stage !== 'installing';
    progress.value = data.progress;
    status.textContent = data.message || data.stage;
    byId('releases').hidden = busy;
    if (data.stage === 'available') {
      version.value = data.version;
      install.textContent = 'Install '+data.version;
      install.hidden = false;
      status.textContent = 'Verified release '+data.version;
    }
    if (data.stage === 'restarting') {
      status.textContent = 'Installed. Reconnecting after restart…';
      setTimeout(()=>location.reload(),15000);
    } else if (busy) setTimeout(()=>updateStatus(),1500);
    check.disabled = version.disabled = byId('versions').disabled = busy;
  } catch (error) {
    status.textContent = error.message+'. Refresh to check device status.';
    check.disabled = version.disabled = byId('versions').disabled = false;
  }
}
byId('version').oninput = ()=>{
  byId('install').hidden=true;
  byId('versions').selectedIndex = -1;
  byId('updateStatus').textContent = 'Check this version before installing.';
};
byId('check').onclick = ()=>updateStatus('check');
byId('install').onclick = ()=>{
  if (confirm('Install '+byId('version').value+' and restart? Unsaved edits will be lost. Older versions may need credential setup again. Keep power connected.')) updateStatus('install');
};
updateStatus();
byId('releases').onclick = async () => {
  const button = byId('releases');
  button.disabled = true;
  try {
    const response = await fetch('https://api.github.com/repos/wkipo/Herald/releases?per_page=30',
      {credentials:'omit',referrerPolicy:'no-referrer'});
    if (!response.ok) throw Error();
    const versions = byId('versions');
    versions.replaceChildren(new Option('Latest stable', ''));
    for(const release of await response.json()) {
      if(release.draft || release.prerelease || !/^v\d+\.\d+\.\d+$/.test(release.tag_name)) continue;
      versions.append(new Option(release.tag_name, release.tag_name.slice(1)));
    }
    button.textContent = 'Refresh list';
    if (versions.options.length === 1) throw Error();
    versions.hidden = false;
    versions.selectedIndex = -1;
    versions.onchange = () => {
      byId('version').value = versions.value;
      byId('version').dispatchEvent(new Event('input'));
      byId('install').hidden = true;
    };
    versions.focus();
  } catch {
    button.textContent = 'Retry list';
    byId('updateStatus').textContent = 'Enter a version manually or leave blank for latest.';
  } finally { button.disabled = false; }
};
</script>
)herald";

static const char BACKUP_CONTROLS[] PROGMEM = R"herald(
<section id="backup" style="max-width:560px;margin:24px auto">
<h2>Backup &amp; restore</h2>
<p class="hint">Back up the last saved settings, including credentials. Use a trusted network. Setup uses HTTP.</p>
<label class="cb-row"><input type="checkbox" checked id="protect"> Encrypt backup with a password</label>
<label for="backupPassword">Backup password · 12 characters minimum for encryption</label>
<input type="password" id="backupPassword" autocomplete="new-password" maxlength="128">
<button type="button" class="scan-btn" id="download">Download backup</button>
<label for="restoreFile">Restore a JSON backup using its original password</label>
<input type="file" id="restoreFile" accept=".json,application/json">
<button type="button" class="scan-btn" id="restore">Restore backup</button>
<p id="transferStatus" role="status"></p>
</section>
<script>
async function transfer(restore) {
  const message = byId('transferStatus');
  const password = byId('backupPassword');
  const file = byId('restoreFile').files[0];
  const protect = byId('protect').checked;
  if (restore && (!file || file.size>28000)) return message.textContent='Select a backup up to 28 KB.';
  if (new TextEncoder().encode(password.value).length>128) return message.textContent="Password exceeds 128 UTF-8 bytes.";
  if (!restore && protect && password.value.length<12) return message.textContent='Use at least 12 characters.';
  if (!restore && !protect && !confirm('This file will contain your passwords and access token in plain text. Continue?')) return;
  if (restore && !confirm('Replace settings and restart the display?')) return;
  byId('download').disabled = byId('restore').disabled = true;
  message.textContent = 'Processing backup…';
  try {
    const data = restore ? await file.text() : '';
    if (restore && !JSON.parse(data).encrypted) password.value='';
    const body = JSON.stringify({password:restore || protect ? password.value : '',protect,data});
    const result = await api(restore?'/restore':'/backup',{method:'POST',headers:{'Content-Type':'application/json'},body});
    password.value='';
    const job=await result.text();
    for (let attempt=0;attempt<120;attempt++) {
      await new Promise(done=>setTimeout(done,750));
      const response=await api('/transfer?id='+job);
      if(response.status===202) continue;
      if(restore) {
        message.textContent='Restored. Restarting Herald…';
      } else {
        const link=document.createElement('a');
        link.href=URL.createObjectURL(await response.blob());
        link.download=protect?'Herald.encrypted.json':'Herald.json';
        link.click();
        setTimeout(()=>URL.revokeObjectURL(link.href),30000);
        message.textContent='Backup created.';
      }
      return;
    }
    throw Error('Transfer timed out. Reload setup and try again.');
  } catch(error) { message.textContent=error.message; }
  finally { byId('download').disabled = byId('restore').disabled = false; }
}
byId('download').onclick=()=>transfer(false);
byId('restore').onclick=()=>transfer(true);
</script>
)herald";
