// Universal channel editor. Slot numbers are relative to the patched fixture.
V2_EFFECTS.push('Custom Channels');
V2_EFFECT_HELP.push('Nilai DMX langsung per channel. Atur pada tab Channels; mapping mengikuti profil lampu.');
function v2ChannelDefault(){return {mode:0,format:0,from:0,to:0};}
function v2ChannelWire(s,c,read,hex){
  if(read && hex.length===608*2){s.layers.forEach(l=>l.channels=Array.from({length:32},v2ChannelDefault));return s;}
  for(let i=0;i<4;i++){
    const l=s.layers[i];if(read&&l)l.channels=[];
    for(let j=0;j<32;j++){
      const ch=read?{mode:c.byte(),format:c.byte(),from:c.word(),to:c.word()}:(l?.channels?.[j]||v2ChannelDefault());
      if(read){if(l)l.channels.push(ch);}else{c.byte(ch.mode);c.byte(ch.format);c.word(ch.from);c.word(ch.to);}
    }
  }
  return read?s:c.hex();
}
function v2ChannelProfiles(l){
  if(!uni)return [];
  let items=uni.patch.filter(p=>p.enabled);
  if(l.target===1)items=items.filter(p=>p.outputIndex===l.output);
  if(l.target===3)return uni.fixtures.filter(f=>f.id===l.reference);
  if(l.target===4)items=items.filter(p=>p.id===l.reference&&p.outputIndex===l.output);
  if(l.target===2){const g=v2Data?.groups.find(g=>String(g.id)===l.reference);items=items.filter(p=>g?.members.some(m=>m.patchId===p.id&&m.output===p.outputIndex));}
  return [...new Set(items.map(p=>uFixture(p.fixtureProfileId)).filter(Boolean))];
}
function v2RenderChannels(root,l){
  if(l.effect!==13){
    root.append(el('p','muted','Pilih Custom Channels untuk mengontrol nilai DMX langsung.'));
    const use=el('button','btn primary','Gunakan Custom Channels');use.onclick=()=>{l.effect=13;v2Mark();v2RenderEditor();};root.append(use);return;
  }
  const profiles=v2ChannelProfiles(l),count=profiles.length?Math.max(...profiles.map(f=>f.channelsPerSegment)):32;
  l.channels ||= Array.from({length:32},v2ChannelDefault);
  root.append(el('p','muted','CH1 adalah channel pertama setiap fixture/segmen pada target. Off mempertahankan layer sebelumnya; tanpa layer sebelumnya nilainya 0. Nilai baru dikirim setelah Preview atau Run.'));
  const timing=el('div','fields');v2Field(timing,'Period (ms)','speedMs',100,60000);v2Field(timing,'Phase (degrees)','phase',0,359);root.append(timing);
  for(let i=0;i<count;i++){
    const ch=l.channels[i] ||= v2ChannelDefault(),format=ch.format&127,max=format?65535:255;
    const names=[...new Set(profiles.map(f=>f.channelOrder[i]).filter(Boolean))];
    const row=el('div','fixture-card'),grid=el('div','fields');
    row.append(el('h3','','CH'+(i+1)+(names.length===1?' · '+names[0]:'')),grid);
    const modes=['Off / untouched','Fixed','Triangle / back and forth','Ramp / repeat'];
    const modeBox=el('div','field'),mode=el('select');mode.setAttribute('aria-label','CH'+(i+1)+' mode');modes.forEach((n,k)=>{const o=el('option','',n);o.value=k;mode.append(o);});mode.value=ch.mode;
    mode.onchange=()=>{ch.mode=Number(mode.value);v2Mark();v2RenderFields();};modeBox.append(el('label','','Mode'),mode);grid.append(modeBox);
    const fmtBox=el('div','field'),fmt=el('select');fmt.setAttribute('aria-label','CH'+(i+1)+' format');['8-bit','16-bit coarse / MSB','16-bit fine / LSB'].forEach((n,k)=>{const o=el('option','',n);o.value=k;fmt.append(o);});fmt.value=format;
    fmt.onchange=()=>{ch.format=Number(fmt.value);if(!ch.format){ch.from=Math.min(255,ch.from);ch.to=Math.min(255,ch.to);}v2Mark();v2RenderFields();};fmtBox.append(el('label','','Format'),fmt);grid.append(fmtBox);
    v2Field(grid,'CH'+(i+1)+' value / from','from',0,max,ch);
    if(ch.mode>1)v2Field(grid,'CH'+(i+1)+' to','to',0,max,ch);
    if(ch.mode===1){const slider=el('input');slider.type='range';slider.min=0;slider.max=max;slider.value=ch.from;slider.setAttribute('aria-label','CH'+(i+1)+' slider');slider.oninput=()=>{ch.from=Number(slider.value);grid.querySelector('input[type=number]').value=ch.from;v2Mark();};row.append(slider);}
    if(!format){const label=el('label','check-label spaced','Scale with scene/layer brightness (dimmer)'),check=el('input');check.type='checkbox';check.checked=!!(ch.format&128);check.onchange=()=>{ch.format=check.checked?128:0;v2Mark();};label.append(check);row.append(label);}
    if(format)row.append(el('p','tiny muted','Untuk pasangan coarse/fine, pakai mode, nilai from/to, dan timing yang sama pada kedua channel.'));
    root.append(row);
  }
}
$('uGenericFixture').onclick=()=>{
  uNewFixture();$('uFixtureName').value='Custom DMX Fixture';$('uFixtureIc').value='GENERIC_DMX';$('uLightType').value='Moving Head';$('uColor').value='CUSTOM';$('uChannels').value=16;$('uSegments').value=1;$('uLength').value=0;
  $('uOrder').value=Array.from({length:16},(_,i)=>'CH'+(i+1)).join(',');uColorFields(false);
};
$('uChannels').addEventListener('input',()=>{
  if($('uColor').value==='CUSTOM'&&/^CH1(?:,CH\d+)*$/.test($('uOrder').value)){
    const count=Number($('uChannels').value);if(Number.isInteger(count)&&count>=1&&count<=32)$('uOrder').value=Array.from({length:count},(_,i)=>'CH'+(i+1)).join(',');
  }
});
