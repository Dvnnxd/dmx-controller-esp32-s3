from pathlib import Path
root=Path(__file__).resolve().parents[1]
p=root/'web_ui.h'
s=p.read_text(encoding='utf-8')
start='// BEGIN CUSTOM CHANNELS UI'
end='// END CUSTOM CHANNELS UI'
block=start+'\n'+(root/'assets/custom_channels_ui.js').read_text(encoding='utf-8')+'\n'+end
if start in s:
    a=s.index(start);b=s.index(end,a)+len(end);s=s[:a]+s[b:]
# The SPA helpers and state are lexical variables inside its IIFE.
pos=s.index('controls();treeStart();refresh();nmTick(true);')
s=s[:pos]+block+'\n'+s[pos:]
p.write_text(s,encoding='utf-8')
