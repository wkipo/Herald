#pragma once

// Served separately so the preview never needs to share the settings HTML buffer.
static const char SETUP_PREVIEW[] PROGMEM = R"preview(
(() => {
  const id = key => document.getElementById(key);
  const form = id('room_cnt').form;
  const field = name => form.elements.namedItem(name);
  const rooms = Array.from(form.querySelectorAll('.room-section'));
  const preview = document.createElement('section');
  preview.id = 'preview';
  preview.innerHTML = `
<style>
#preview {margin:18px auto 0;max-width:480px}
#preview button {font:inherit;color:inherit;cursor:pointer;border:none;padding:0;background:#394852;border-radius:8px}
#preview button:focus-visible,#preview button:hover {outline:2px solid #fff;outline-offset:-3px}
#preview .strip {display:flex;gap:6px;margin:10px 0}
#preview .strip button {flex:1;min-width:0;padding:10px 5px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-size:.86rem}
#preview button[aria-pressed=true] {background:#ffdb91;color:#242b31}
#preview .screen {container-type:inline-size;background:#101519;color:#f6f7f8;border-radius:14px;overflow:hidden}
#preview .glass {aspect-ratio:3/2;padding:1.35%;display:grid;grid-template-rows:15% 1fr;gap:2%;font-size:4cqw}
#preview .bar {display:flex;align-items:center;justify-content:space-between;gap:5%;padding:0 2.5%;font-size:1.32em;background:#242b31}
#preview .bar strong,#preview .tile span {overflow:hidden;white-space:nowrap;text-overflow:ellipsis}
#preview .bar strong {font-size:1.25em}
#preview .grid {display:grid;grid-template-columns:repeat(4,1fr);grid-template-rows:repeat(2,1fr);gap:2.5% 1.6%;min-height:0}
#preview .tile {min-width:0;display:grid;grid-template-rows:64% 1fr;justify-items:center;align-items:center;background:#242b31}
#preview .tile span {width:94%;align-self:start;font-size:.88em}
#preview svg {height:60%;max-width:75%;color:#b5bbc4}
#preview button[aria-pressed=true] svg {color:inherit}
#preview .climate {grid-area:1/3/3/5;background:#242b31;display:grid;grid-template-columns:repeat(2,1fr);gap:4%;padding:4%;border-radius:8px}
#preview .reading {background:transparent}
#preview small {display:block;font-size:.78em;color:#becbd5}
#preview .adjust {display:grid;grid-template-columns:25% 1fr 25%;grid-column:span 2;border-top:1px solid #c1ccd3;padding-top:7%}
#preview .adjust button {font-size:1.65em}
#preview .adjust .target {font-size:1.85em;background:transparent}
#preview .target small {font-size:.43em}
#preview .eco[aria-pressed=true] {background:#90d2a9}
#preview .selected {outline:2px solid #ffbd74;outline-offset:-2px}
#preview p {font-size:.86em;color:#cacadc;margin:10px 0}
#preview [hidden],form .room-section[data-inactive],.room-section [data-concealed] {display:none!important}
.room-section .entity-row {align-items:stretch}
.room-section .entity-row>div {min-width:0;flex:1 1 43%}
.room-section .entity-row>div:nth-child(3),.room-section .entity-row>div:nth-child(4) {flex:1 1 42%;min-width:0}
.room-section h3 {margin:0}
</style>
<div class="strip" id="roomsNav" aria-label="Preview room"></div>
<div class="strip"><button type="button" id="editMode">Configure</button><button type="button" id="testMode">Test controls</button></div>
<p id="guide"></p>
<div class="screen"><div class="glass" id="glass"></div></div>
<div class="strip" id="sensors"><button type="button" id="tempEdit">Temperature sensor</button><button type="button" id="humidEdit">Humidity sensor</button></div>
<div id="dimmer" hidden><label>Preview brightness <output></output>
<input type="range" min="1" max="100" value="70"></label></div>
<p role="status" id="feedback"></p>`;
  rooms[0].before(preview);
  const nav = id('roomsNav'), glass = id('glass'), dimmer = id('dimmer');
  const states = rooms.map(() => ({target:20, lights:[], levels:[]}));
  let room = +id('local_room').value, editing = 'name', testing = false;
  const roomKey = () => 'r'+room+'_';
  const config = key => field(roomKey()+key);
  const entity = (i,key) => field('r'+room+'e'+i+'_'+key);
  const setting = (key, fallback) => Number(field(key)?.value) || fallback;
  // Restore label associations for the server-generated controls.
  rooms.forEach(section=>section.querySelectorAll('input,select').forEach(input=>{
    if(!input.id) input.id=input.name;
    const label=input.type==='checkbox'?input.nextElementSibling:input.previousElementSibling;
    if(label?.tagName==='LABEL') label.htmlFor=input.id;
  }));
  const paths = [
    '', 'M5 10 8 3h8l3 7zM12 10v11M8 21h8',
    'M12 2v15M4 10v3q0 4 4 4h8q4 0 4-4v-3M2 10h4M18 10h4M9 10h6',
    'M2 5Q12 11 22 5M5 7v5m7-4v6m7-7v5M3 12h4v4H3zM10 14h4v4h-4zM17 12h4v4h-4z',
    'M2 6h20v12H2zM6 10v4m4-4v4m5-2a2 2 0 1 0 4 0 2 2 0 1 0-4 0',
    'M2 4h20v14H2zM12 18v3m-5 0h10',
    'M3 12a9 9 0 1 0 18 0 9 9 0 1 0-18 0M9 11v2m6-2v2',
    'M4 21V3h11v18M2 21h15M8 7h3l-2 4h3l-4 5M15 13h2v3a2 2 0 0 0 4 0V7l-3-3',
    'M5 9h14l3 5H2zM12 3v6m-2 8q2 4 4 0',
    'M3 3h18v18H3zM9 7h6M8 14a4 4 0 1 0 8 0 4 4 0 1 0-8 0',
    'M12 2 6 9h3l-5 6h4l-5 5h18l-5-5h4l-5-6h3zM12 20v2'
  ];
  function button(parent, action, label, cls, click) {
    const b = document.createElement('button');
    b.type = 'button';
    b.className = cls;
    b.dataset.action = action;
    b.textContent = label;
    b.onclick = click;
    parent.append(b);
    return b;
  }
  function mark(b, on) { b.setAttribute('aria-pressed',String(on)); }
  function roomName(i) { return field('r'+i+'_name').value.trim() || 'Room '+(i+1); }
  function selectRoom(i) {
    room = i;
    editing = 'name';
    render();
  }
  function edit(key) {
    editing = key;
    render();
    const first = rooms[room].querySelector('input:not([data-concealed]),select:not([data-concealed])');
    if(first) first.focus({preventScroll:true});
  }
  // Keep the original inputs in their form so saving includes every configured room.
  function showEditor() {
    const section = rooms[room];
    const thermostat = config('thermo').checked;
    const count = +config('ecnt').value;
    if((editing==='th' && !thermostat) || Number(editing)>=count) editing='name';
    rooms.forEach((section,i) => section.toggleAttribute('data-inactive',i!==room || testing));
    section.querySelector('h3').textContent = ({
      name:'Room layout', th:'Thermostat', temp:'Temperature sensor', humid:'Humidity sensor'
    })[editing] || 'Entity '+(Number(editing)+1);
    function show(node, key) { node.toggleAttribute('data-concealed',editing!==key); }
    for(const key of ['name','ecnt','temp','humid']) {
      const input = config(key);
      show(input,key==='ecnt'?'name':key);
      show(input.previousElementSibling,key==='ecnt'?'name':key);
    }
    show(config('thermo').parentNode, 'name');
    show(id(roomKey()+'th_row'),'th');
    for(let i=0;i<8;i++) show(id(roomKey()+'e'+i),String(i));
  }
  function render() {
    const n = +id('room_cnt').value;
    room = Math.min(room,n-1);
    showEditor();
    nav.replaceChildren();
    for(let i=0;i<n;i++) mark(button(nav,i,roomName(i),'',()=>selectRoom(i)),room===i);
    mark(id('editMode'),!testing);
    mark(id('testMode'),testing);
    id('guide').textContent = testing ? 'Sample readings only. Controls run locally and send no commands to Home Assistant.' :
      'Tap the header to edit the layout or a tile to configure it. Readings are examples.';
    id('sensors').hidden = testing || config('thermo').checked;
    dimmer.hidden = true;
    id('feedback').textContent = testing ? '' : 'Editing '+rooms[room].querySelector('h3').textContent.toLowerCase();
    glass.replaceChildren();
    const header = button(glass,'name','','bar',()=> testing ? selectRoom((room+1)%n) : edit('name'));
    header.append(document.createElement('strong'),document.createElement('span'));
    header.firstChild.textContent = roomName(room);
    header.lastChild.textContent = '18:21';
    const grid = document.createElement('div');
    grid.className = 'grid';
    glass.append(grid);
    const state = states[room];
    for(let i=0;i<+config('ecnt').value;i++) {
      const name = entity(i,'nm').value || 'Entity '+(i+1);
      const icon = paths[entity(i,'ic').value];
      const tile = button(grid,i,'','tile',()=>{
        if(!testing) return edit(String(i));
        const type = entity(i,'tp').value;
        const momentary = type==='2';
        state.lights[i] = !momentary && !state.lights[i];
        mark(tile,state.lights[i]);
        id('feedback').textContent = name+(momentary?' pressed':state.lights[i]?' on':' off');
        dimmer.hidden = !(state.lights[i] && type==='0' && entity(i,'dm').checked);
        if(!dimmer.hidden) {
          const slider = dimmer.querySelector('input');
          slider.value = state.levels[i] || 70;
          slider.oninput = () => {
            state.levels[i] = slider.value;
            dimmer.querySelector('output').textContent = slider.value+'%';
          };
          slider.oninput();
        }
      });
      // Only constant SVG paths enter HTML. All user-provided strings go through textContent.
      tile.innerHTML = '<svg aria-hidden="true" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linejoin="round" stroke-linecap="round"><path d="'+icon+'"/></svg><span></span>';
      tile.lastChild.textContent = name;
      if(testing) mark(tile,!!state.lights[i]);
    }
    if(config('thermo').checked) {
      const panel = document.createElement('div');
      panel.className='climate';
      grid.append(panel);
      function control(key,label,cls,action,parent=panel) {
        const b = button(parent,key,label,cls,()=> {
          if(!testing) return edit(key);
          if(action) action();
          sync();
        });
        return b;
      }
      const t = control('temp','20.5 °C','reading');
      t.prepend(Object.assign(document.createElement('small'),{textContent:'Room'}));
      const h = control('humid','47%','reading');
      h.prepend(Object.assign(document.createElement('small'),{textContent:'Humidity'}));
      const row = document.createElement('div');
      row.className='adjust';
      panel.append(row);
      const step = setting('temp_step',.5);
      control('th','−','',()=>state.target=Math.max(5,state.target-step),row);
      const target = control('th','','target',null,row);
      control('th','+','',()=>state.target=Math.min(30,state.target+step),row);
      const eco = setting('eco_temp',18), comfort = setting('comfort_temp',22);
      const low = control('th','Eco','eco',()=>state.target=eco);
      const high = control('th','Comfort','comfort',()=>state.target=comfort);
      function sync() {
        target.textContent = state.target.toFixed(1)+'°';
        target.prepend(Object.assign(document.createElement('small'),{textContent:'Set to'}));
        mark(low,state.target===eco);
        mark(high,state.target===comfort);
      }
      sync();
    }
    if(!testing) {
      glass.querySelectorAll('button').forEach(b=>b.classList.toggle('selected',b.dataset.action===editing));
    }
  }
  id('tempEdit').onclick=()=>edit('temp');
  id('humidEdit').onclick=()=>edit('humid');
  id('editMode').onclick=()=>{ testing=false; render(); };
  id('testMode').onclick=()=>{ testing=true; render(); };
  form.addEventListener('input',e=>{
    if(e.target.type==='checkbox' || e.target.tagName==='SELECT') return;
    if(/^(r\d|temp_step|eco_temp|comfort_temp|room_cnt|local_room)/.test(e.target.name)) render();
  });
  form.addEventListener('change',e=>{
    if(e.target.id==='local_room') return selectRoom(+e.target.value);
    if(/^(r\d|temp_step|eco_temp|comfort_temp|room_cnt|local_room)/.test(e.target.name)) render();
  });
  form.addEventListener('invalid',e=>{
    const match = /^r(\d)/.exec(e.target.name);
    if(match) { testing=false; selectRoom(+match[1]); }
  },true);
  render();
})();
)preview";
